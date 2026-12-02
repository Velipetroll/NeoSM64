#ifdef RAPI_D3D11

#ifndef WIN32_LEAN_AND_MEAN
# define WIN32_LEAN_AND_MEAN
#endif
#ifndef COBJMACROS
# define COBJMACROS
#endif
#ifndef CINTERFACE
# define CINTERFACE
#endif

#include <windows.h>
#include <d3d11.h>
#include <dxgi1_5.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

#ifndef _LANGUAGE_C
# define _LANGUAGE_C
#endif
#include <PR/gbi.h>

#include <SDL2/SDL.h>
#include <SDL2/SDL_syswm.h>

#include "gfx.h"
#include "../platform.h"
#include "../perf_profiler.h"

#ifdef EXTERNAL_DATA
#include <pthread.h>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb/stb_image.h"
#include "../fs/fs.h"
#endif

/* ============================================================================
 * 1. Dynamic D3D11 / D3DCompiler Entry Points & Local COM IIDs
 * ============================================================================ */

static const GUID kIID_IDXGIDevice     = {0x54ec77fa, 0x1377, 0x44e6, {0x8c, 0x32, 0x88, 0xfd, 0x5f, 0x44, 0xc8, 0x4c}};
static const GUID kIID_IDXGIDevice1    = {0x77db970f, 0x6276, 0x48ba, {0xba, 0x28, 0x07, 0x01, 0x43, 0xb4, 0x39, 0x2c}};
static const GUID kIID_IDXGIFactory2   = {0x50c83a1c, 0xe072, 0x4c48, {0x87, 0xb0, 0x36, 0x30, 0xfa, 0x36, 0xa6, 0xd0}};
static const GUID kIID_IDXGIFactory5   = {0x7632e1f5, 0xee65, 0x4dca, {0x87, 0xfd, 0x84, 0xcd, 0x75, 0xf8, 0x83, 0x8d}};
static const GUID kIID_ID3D11Texture2D = {0x6f15aaf2, 0xd208, 0x4e89, {0x9a, 0xb4, 0x48, 0x95, 0x35, 0xd3, 0x4f, 0x9c}};

typedef HRESULT (WINAPI *PFN_D3D11_CREATE_DEVICE)(
    IDXGIAdapter *, D3D_DRIVER_TYPE, HMODULE, UINT,
    const D3D_FEATURE_LEVEL *, UINT, UINT,
    ID3D11Device **, D3D_FEATURE_LEVEL *, ID3D11DeviceContext **);

typedef HRESULT (WINAPI *PFN_D3DCOMPILE)(
    LPCVOID pSrcData, SIZE_T SrcDataSize, LPCSTR pSourceName,
    const D3D_SHADER_MACRO *pDefines, ID3DInclude *pInclude,
    LPCSTR pEntrypoint, LPCSTR pTarget, UINT Flags1, UINT Flags2,
    ID3DBlob **ppCode, ID3DBlob **ppErrorMsgs);

#define D3D11_COMPILE_OPT_LEVEL3 (1u << 15)

#define D3D11_MAX_LIGHTS     2
#define D3D11_DYN_VBO_VERTS  65536u
#define D3D11_BATCH_MAX_VERTS 8192u

#define D3D11_OPT_ALPHA        (1u << 24)
#define D3D11_OPT_FOG          (1u << 25)
#define D3D11_OPT_TEXTURE_EDGE (1u << 26)
#define D3D11_OPT_NOISE        (1u << 27)
#define D3D11_OPT_LIGHTING     (1u << 28)
#define D3D11_OPT_TEXGEN       (1u << 29)
#define D3D11_OPT_THREE_POINT  (1u << 30)

enum {
    D3D11_CC_0 = 0,
    D3D11_CC_TEXEL0,
    D3D11_CC_TEXEL1,
    D3D11_CC_PRIM,
    D3D11_CC_SHADE,
    D3D11_CC_ENV,
    D3D11_CC_TEXEL0A,
    D3D11_CC_LOD
};

typedef struct {
    float mvp[4][4];
    float modelview[4][4];
    float light_dirs[D3D11_MAX_LIGHTS][4];
    float light_cols[D3D11_MAX_LIGHTS][4];
    float ambient_col[4];
    float env_col[4];
    float prim_col[4];
    float fog_col[4];
    float fog_params[2];
    float tex_scale[2];
    float tex_size[2][2];
    float tex_offset[4];
} D3D11UniformState;

/* ============================================================================
 * 2. Renderer State, Texture Cache, Shader Pool & Dynamic Batcher
 * ============================================================================ */

#define SCALE_5_8(VAL_) (((VAL_) * 0xFF) / 0x1F)
#define SCALE_4_8(VAL_) ((VAL_) * 0x11)
#define SCALE_3_8(VAL_) ((VAL_) * 0x24)

#define MAX_SHADERS      256
#define SHADER_HASH_LEN  512
#define SHADER_HASH_MASK (SHADER_HASH_LEN - 1u)

typedef struct {
    uint32_t shader_id;
    ID3D11VertexShader *vs;
    ID3D11PixelShader *ps;
} D3D11ShaderEntry;

struct GPUTexture {
    ID3D11Texture2D *d3d_tex;
    ID3D11ShaderResourceView *srv;
    uint32_t width;
    uint32_t height;
    uint8_t cms;
    uint8_t cmt;
    bool linear_filter;
    bool is_hd;
    uint32_t ref_count;
    const void *key_data;
    const void *key_pal;
    uint8_t key_fmt;
    uint8_t key_siz;
    uint32_t cache_bucket;
    struct GPUTexture *cache_next;
};

#define D3D11_TEX_CACHE_BUCKETS 4096u
static GPUTexture *s_tex_cache[D3D11_TEX_CACHE_BUCKETS];

typedef struct {
    uint32_t index_offset;
    uint32_t index_count;
    uint32_t shader_id;
    StaticMaterial mat;
    GPUTexture *tex;
    GPUTexture *tex1;
    bool has_mat_lights;
    float light_dirs[D3D11_MAX_LIGHTS][4];
    float light_cols[D3D11_MAX_LIGHTS][4];
    float ambient_col[4];
    float env_col[4];
    float prim_col[4];
    float fog_col[4];
    float tex_scale[2];
    float tex_size[2][2];
} GPUSubMesh;

struct GPUMesh {
    ID3D11Buffer *vb;
    ID3D11Buffer *ib;
    GPUSubMesh *submeshes;
    uint32_t submesh_count;
};

static SDL_Window *s_attached_wnd = NULL;

static struct {
    HMODULE d3d11_mod;
    HMODULE d3dcompiler_mod;
    PFN_D3DCOMPILE pfn_D3DCompile;

    ID3D11Device *device;
    ID3D11DeviceContext *ctx;
    IDXGISwapChain1 *swapchain;
    bool allow_tearing;
    UINT swap_flags;
    UINT swap_buf_count;
    bool sm5_supported;

    ID3D11Texture2D *backbuf_tex;
    ID3D11RenderTargetView *backbuf_rtv;
    ID3D11Texture2D *depth_tex;
    ID3D11DepthStencilView *depth_dsv;

    ID3D11Texture2D *msaa_color_tex;
    ID3D11RenderTargetView *msaa_rtv;
    ID3D11Texture2D *msaa_depth_tex;
    ID3D11DepthStencilView *msaa_dsv;
    uint32_t msaa_width;
    uint32_t msaa_height;
    int msaa_samples;
    bool msaa_active_this_frame;

    ID3D11InputLayout *input_layout;
    ID3D11Buffer *state_cb;
    ID3D11Buffer *dyn_vb;
    size_t dyn_vb_cap_bytes;
    size_t dyn_vb_cursor;

    /* Pre-created pipeline state objects */
    ID3D11RasterizerState *rs_states[3][2]; /* [cull: 0=none,1=front,2=back][z_decal: 0,1] */
    ID3D11DepthStencilState *ds_states[2][2]; /* [z_test: 0,1][z_upd: 0,1] */
    ID3D11BlendState *blend_states[2]; /* [use_alpha: 0,1] */
    ID3D11SamplerState *samplers[3][3][2]; /* [wrap_s: 0..2][wrap_t: 0..2][linear: 0,1] */

    /* Shader cache */
    D3D11ShaderEntry shader_pool[MAX_SHADERS];
    size_t shader_pool_count;
    uint16_t shader_hash[SHADER_HASH_LEN];
    D3D11ShaderEntry *last_shader;
    ID3D11VertexShader *bound_vs;
    ID3D11PixelShader *bound_ps;
    D3D11UniformState last_ubo;
    bool has_last_ubo;

    /* Frame & cached bindings */
    uint32_t width;
    uint32_t height;
    float view[4][4];
    float proj[4][4];
    float vp[4][4];
    RenderLights lights;
    float lights_dirs_4[D3D11_MAX_LIGHTS][4];
    float lights_cols_4[D3D11_MAX_LIGHTS][4];
    float lights_amb_4[4];

    bool has_inherited_cc;
    uint32_t inherited_cc_w0;
    uint32_t inherited_cc_w1;
    bool has_inherited_lights;
    uint8_t inherited_num_lights;
    int8_t inherited_light_dirs[2][3];
    uint8_t inherited_light_cols[2][3];
    uint8_t inherited_ambient_col[3];

    uint32_t filter_mode;
    uint32_t msaa_requested;

    bool state_valid;
    bool cur_depth_test;
    bool cur_depth_mask;
    bool cur_poly_offset;
    bool cur_blend;
    uint32_t cur_cull_mode;
    bool cur_scissor_on;
    int cur_scissor_rect[4];

    ID3D11Buffer *bound_vb;
    ID3D11Buffer *bound_ib;
    ID3D11ShaderResourceView *bound_srv;
    ID3D11SamplerState *bound_sampler;
    ID3D11ShaderResourceView *bound_srv1;
    ID3D11SamplerState *bound_sampler1;
} d3d;

static struct {
    RenderVertex verts[D3D11_BATCH_MAX_VERTS];
    uint32_t count;
    uint32_t shader_id;
    GPUTexture *tex;
    D3D11UniformState ubo;
    bool z_test;
    bool z_upd;
    bool z_decal;
    bool use_alpha;
    uint32_t cull_mode;
    bool is_2d;
    bool is_quad2d;
} s_dyn_batch;

void r_d3d11_attach_window(void *sdl_window) {
    s_attached_wnd = (SDL_Window *)sdl_window;
}

static void r_mat4_identity(float m[4][4]) {
    memset(m, 0, 16 * sizeof(float));
    m[0][0] = m[1][1] = m[2][2] = m[3][3] = 1.0f;
}

static void r_mat4_mul(float res[4][4], const float a[4][4], const float b[4][4]) {
    float tmp[4][4];
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            tmp[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j] + a[i][3] * b[3][j];
        }
    }
    memcpy(res, tmp, sizeof(tmp));
}

/* ============================================================================
 * 3. HLSL 5.0 Shader Generator & Constant Buffer Manager
 * ============================================================================ */

static inline uint32_t shader_id_hash(uint32_t shader_id) {
    return ((shader_id * 0x9E3779B1u) >> 23) & SHADER_HASH_MASK;
}

static const char *cc_rgb_expr(uint8_t code) {
    switch (code) {
        case D3D11_CC_TEXEL0:  return "tex0.rgb";
        case D3D11_CC_TEXEL1:  return "tex1.rgb";
        case D3D11_CC_PRIM:    return "u_PrimCol.rgb";
        case D3D11_CC_SHADE:   return "input.color.rgb";
        case D3D11_CC_ENV:     return "u_EnvCol.rgb";
        case D3D11_CC_TEXEL0A: return "tex0.aaa";
        case D3D11_CC_LOD:     return "float3(lod_frac, lod_frac, lod_frac)";
        case D3D11_CC_0:
        default:               return "float3(0.0, 0.0, 0.0)";
    }
}

static const char *cc_alpha_expr(uint8_t code) {
    switch (code) {
        case D3D11_CC_TEXEL0:  return "tex0.a";
        case D3D11_CC_TEXEL1:  return "tex1.a";
        case D3D11_CC_PRIM:    return "u_PrimCol.a";
        case D3D11_CC_SHADE:   return "input.color.a";
        case D3D11_CC_ENV:     return "u_EnvCol.a";
        case D3D11_CC_TEXEL0A: return "tex0.a";
        case D3D11_CC_LOD:     return "lod_frac";
        case D3D11_CC_0:
        default:               return "0.0";
    }
}

static bool cc_uses_tex(uint32_t shader_id, int tex_idx) {
    uint8_t target = (tex_idx == 0) ? D3D11_CC_TEXEL0 : D3D11_CC_TEXEL1;
    for (int i = 0; i < 8; i++) {
        uint8_t c = (shader_id >> (i * 3)) & 7;
        if (c == target) return true;
        if (tex_idx == 0 && c == D3D11_CC_TEXEL0A) return true;
    }
    return false;
}

static bool cc_uses_lod(uint32_t shader_id) {
    for (int i = 0; i < 8; i++) {
        if (((shader_id >> (i * 3)) & 7) == D3D11_CC_LOD) return true;
    }
    return false;
}

static D3D11ShaderEntry *create_shader(uint32_t shader_id) {
    if (d3d.shader_pool_count >= MAX_SHADERS) {
        sys_fatal("D3D11 shader pool exhausted (%d)", MAX_SHADERS);
    }

    bool opt_alpha     = (shader_id & D3D11_OPT_ALPHA) != 0;
    bool opt_fog       = (shader_id & D3D11_OPT_FOG) != 0;
    bool opt_tex_edge  = (shader_id & D3D11_OPT_TEXTURE_EDGE) != 0;
    bool opt_noise     = (shader_id & D3D11_OPT_NOISE) != 0;
    bool opt_lighting  = (shader_id & D3D11_OPT_LIGHTING) != 0;
    bool opt_texgen    = (shader_id & D3D11_OPT_TEXGEN) != 0;
    bool opt_three_pt  = (shader_id & D3D11_OPT_THREE_POINT) != 0;
    bool use_tex0      = cc_uses_tex(shader_id, 0);
    bool use_tex1      = cc_uses_tex(shader_id, 1);
    bool use_lod       = cc_uses_lod(shader_id);
    bool use_any_tex   = use_tex0 || use_tex1;
    bool uv_norm_in_vs = (!opt_three_pt && use_tex0 && !use_tex1 && !use_lod);

    char hlsl[8192];
    int len = 0;
    len += snprintf(hlsl + len, sizeof(hlsl) - len,
        "cbuffer StateBlock : register(b0) {\n"
        "    row_major float4x4 u_MVP;\n"
        "    row_major float4x4 u_ModelView;\n"
        "    float4 u_LightDirs[2];\n"
        "    float4 u_LightCols[2];\n"
        "    float4 u_AmbientCol;\n"
        "    float4 u_EnvCol;\n"
        "    float4 u_PrimCol;\n"
        "    float4 u_FogCol;\n"
        "    float2 u_FogParams;\n"
        "    float2 u_TexScale;\n"
        "    float4 u_TexSize;\n"
        "    float4 u_TexOffset;\n"
        "};\n"
        "struct VSIn {\n"
        "    float3 pos : POSITION;\n"
        "    float4 colorOrNormal : COLOR;\n"
        "    float2 uv : TEXCOORD0;\n"
        "};\n"
        "struct PSIn {\n"
        "    float4 pos : SV_Position;\n"
        "    float4 color : COLOR0;\n");
    if (use_any_tex) {
        len += snprintf(hlsl + len, sizeof(hlsl) - len, "    float2 uv : TEXCOORD0;\n");
    }
    if (opt_fog) {
        len += snprintf(hlsl + len, sizeof(hlsl) - len, "    float fog : TEXCOORD1;\n");
    }
    len += snprintf(hlsl + len, sizeof(hlsl) - len,
        "};\n"
        "PSIn VSMain(VSIn input) {\n"
        "    PSIn output;\n"
        "    float4 clip = mul(float4(input.pos, 1.0), u_MVP);\n"
        "    output.pos = float4(clip.x, clip.y, (clip.z + clip.w) * 0.5, clip.w);\n");

    if (opt_lighting) {
        len += snprintf(hlsl + len, sizeof(hlsl) - len,
            "    float3 nrm = normalize(mul(input.colorOrNormal.xyz, (float3x3)u_ModelView));\n"
            "    float3 lit = u_AmbientCol.rgb;\n"
            "    [unroll]\n"
            "    for (int i = 0; i < 2; i++) {\n"
            "        float d = max(dot(nrm, u_LightDirs[i].xyz), 0.0);\n"
            "        lit += d * u_LightCols[i].rgb;\n"
            "    }\n"
            "    output.color = float4(saturate(lit), input.colorOrNormal.a);\n");
        if (use_any_tex) {
            if (opt_texgen) {
                len += snprintf(hlsl + len, sizeof(hlsl) - len,
                    uv_norm_in_vs
                        ? "    output.uv = (((nrm.xy + 1.0) * 0.25) * u_TexScale - u_TexOffset.xy + float2(0.5, 0.5)) / max(u_TexSize.xy, float2(1.0, 1.0));\n"
                        : "    output.uv = ((nrm.xy + 1.0) * 0.25) * u_TexScale - u_TexOffset.xy + float2(0.5, 0.5);\n");
            } else {
                len += snprintf(hlsl + len, sizeof(hlsl) - len,
                    uv_norm_in_vs
                        ? "    output.uv = input.uv / max(u_TexSize.xy, float2(1.0, 1.0));\n"
                        : "    output.uv = input.uv;\n");
            }
        }
    } else {
        len += snprintf(hlsl + len, sizeof(hlsl) - len,
            "    output.color = input.colorOrNormal;\n");
        if (use_any_tex) {
            len += snprintf(hlsl + len, sizeof(hlsl) - len,
                uv_norm_in_vs
                    ? "    output.uv = input.uv / max(u_TexSize.xy, float2(1.0, 1.0));\n"
                    : "    output.uv = input.uv;\n");
        }
    }
    if (opt_fog) {
        len += snprintf(hlsl + len, sizeof(hlsl) - len,
            "    float w = max(clip.w, 0.0001);\n"
            "    float fz = (clip.z / w) * u_FogParams.x + u_FogParams.y;\n"
            "    output.fog = saturate(fz / 255.0);\n");
    }
    len += snprintf(hlsl + len, sizeof(hlsl) - len,
        "    return output;\n"
        "}\n");

    if (use_any_tex) {
        len += snprintf(hlsl + len, sizeof(hlsl) - len,
            "Texture2D u_Tex0 : register(t0);\n"
            "SamplerState u_Samp0 : register(s0);\n");
    }
    if (use_tex1) {
        len += snprintf(hlsl + len, sizeof(hlsl) - len,
            "Texture2D u_Tex1 : register(t1);\n"
            "SamplerState u_Samp1 : register(s1);\n");
    }
    if (opt_three_pt && use_any_tex) {
        len += snprintf(hlsl + len, sizeof(hlsl) - len,
            "float4 tex2D3PointFilter(Texture2D tex, SamplerState samp, float2 uvTexels, float2 texSize) {\n"
            "    float2 ts = max(texSize, float2(1.0, 1.0));\n"
            "    float2 offset = frac(uvTexels - float2(0.5, 0.5));\n"
            "    offset -= step(1.0, offset.x + offset.y);\n"
            "    float4 c0 = tex.SampleLevel(samp, (uvTexels - offset) / ts, 0.0);\n"
            "    float4 c1 = tex.SampleLevel(samp, (uvTexels - float2(offset.x - sign(offset.x), offset.y)) / ts, 0.0);\n"
            "    float4 c2 = tex.SampleLevel(samp, (uvTexels - float2(offset.x, offset.y - sign(offset.y))) / ts, 0.0);\n"
            "    return c0 + abs(offset.x) * (c1 - c0) + abs(offset.y) * (c2 - c0);\n"
            "}\n");
    }

    uint8_t c_rgb[4], c_a[4];
    for (int i = 0; i < 4; i++) {
        c_rgb[i] = (shader_id >> (i * 3)) & 7;
        c_a[i]   = (shader_id >> (12 + i * 3)) & 7;
    }

    if (d3d.sm5_supported && !opt_tex_edge) {
        len += snprintf(hlsl + len, sizeof(hlsl) - len,
            "[earlydepthstencil]\n"
            "float4 PSMain(PSIn input) : SV_Target {\n");
    } else {
        len += snprintf(hlsl + len, sizeof(hlsl) - len,
            "float4 PSMain(PSIn input) : SV_Target {\n");
    }
    if (use_tex0) {
        len += snprintf(hlsl + len, sizeof(hlsl) - len,
            opt_three_pt
                ? "    float4 tex0 = tex2D3PointFilter(u_Tex0, u_Samp0, input.uv, u_TexSize.xy);\n"
                : (uv_norm_in_vs
                    ? "    float4 tex0 = u_Tex0.SampleLevel(u_Samp0, input.uv, 0.0);\n"
                    : "    float4 tex0 = u_Tex0.SampleLevel(u_Samp0, input.uv / max(u_TexSize.xy, float2(1.0, 1.0)), 0.0);\n"));
    }
    if (use_tex1) {
        len += snprintf(hlsl + len, sizeof(hlsl) - len,
            opt_three_pt
                ? "    float4 tex1 = tex2D3PointFilter(u_Tex1, u_Samp1, input.uv, u_TexSize.zw);\n"
                : "    float4 tex1 = u_Tex1.SampleLevel(u_Samp1, input.uv / max(u_TexSize.zw, float2(1.0, 1.0)), 0.0);\n");
    }
    if (use_lod) {
        len += snprintf(hlsl + len, sizeof(hlsl) - len,
            "    float2 lod_duv_dx = ddx(input.uv) * u_TexOffset.z;\n"
            "    float2 lod_duv_dy = ddy(input.uv) * u_TexOffset.z;\n"
            "    float lod_dd = max(length(lod_duv_dx), length(lod_duv_dy));\n"
            "    float lod_frac = saturate(log2(max(lod_dd, 1.0)));\n");
    }
    len += snprintf(hlsl + len, sizeof(hlsl) - len,
        "    float3 rgb = (%s - %s) * %s + %s;\n",
        cc_rgb_expr(c_rgb[0]), cc_rgb_expr(c_rgb[1]), cc_rgb_expr(c_rgb[2]), cc_rgb_expr(c_rgb[3]));

    if (opt_alpha) {
        len += snprintf(hlsl + len, sizeof(hlsl) - len,
            "    float alpha = (%s - %s) * %s + %s;\n",
            cc_alpha_expr(c_a[0]), cc_alpha_expr(c_a[1]), cc_alpha_expr(c_a[2]), cc_alpha_expr(c_a[3]));
        if (opt_tex_edge) {
            len += snprintf(hlsl + len, sizeof(hlsl) - len,
                "    if (alpha < 0.3) discard;\n");
        }
        if (opt_noise) {
            len += snprintf(hlsl + len, sizeof(hlsl) - len,
                "    float rnd = frac(sin(dot(input.pos.xy, float2(12.9898, 78.233))) * 43758.5453);\n"
                "    alpha *= step(0.5, rnd + alpha - 0.5);\n");
        }
    } else {
        len += snprintf(hlsl + len, sizeof(hlsl) - len,
            "    float alpha = 1.0;\n");
    }
    if (opt_fog) {
        len += snprintf(hlsl + len, sizeof(hlsl) - len,
            "    rgb = lerp(rgb, u_FogCol.rgb, input.fog);\n");
    }
    snprintf(hlsl + len, sizeof(hlsl) - len,
        "    return float4(rgb, alpha);\n"
        "}\n");

    const char *vs_target = d3d.sm5_supported ? "vs_5_0" : "vs_4_0";
    const char *ps_target = d3d.sm5_supported ? "ps_5_0" : "ps_4_0";
    ID3DBlob *vs_blob = NULL, *ps_blob = NULL, *err_blob = NULL;
    HRESULT hr = d3d.pfn_D3DCompile(hlsl, strlen(hlsl), "sm64_d3d11.hlsl", NULL, NULL,
                                    "VSMain", vs_target, D3D11_COMPILE_OPT_LEVEL3, 0,
                                    &vs_blob, &err_blob);
    if (FAILED(hr) || !vs_blob) {
        const char *msg = err_blob ? (const char *)ID3D10Blob_GetBufferPointer(err_blob) : "unknown";
        sys_fatal("D3D11 VS compile error:\n%s\nSource:\n%s", msg, hlsl);
    }
    if (err_blob) { ID3D10Blob_Release(err_blob); err_blob = NULL; }

    hr = d3d.pfn_D3DCompile(hlsl, strlen(hlsl), "sm64_d3d11.hlsl", NULL, NULL,
                            "PSMain", ps_target, D3D11_COMPILE_OPT_LEVEL3, 0,
                            &ps_blob, &err_blob);
    if (FAILED(hr) || !ps_blob) {
        const char *msg = err_blob ? (const char *)ID3D10Blob_GetBufferPointer(err_blob) : "unknown";
        sys_fatal("D3D11 PS compile error:\n%s\nSource:\n%s", msg, hlsl);
    }
    if (err_blob) { ID3D10Blob_Release(err_blob); err_blob = NULL; }

    if (!d3d.input_layout) {
        D3D11_INPUT_ELEMENT_DESC layout_desc[3] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0, (UINT)offsetof(RenderVertex, pos),             D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, (UINT)offsetof(RenderVertex, color_or_normal), D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, (UINT)offsetof(RenderVertex, uv),              D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };
        hr = ID3D11Device_CreateInputLayout(d3d.device, layout_desc, 3,
                                            ID3D10Blob_GetBufferPointer(vs_blob),
                                            ID3D10Blob_GetBufferSize(vs_blob),
                                            &d3d.input_layout);
        if (FAILED(hr)) {
            sys_fatal("D3D11 CreateInputLayout failed (0x%08lx)", (unsigned long)hr);
        }
        ID3D11DeviceContext_IASetInputLayout(d3d.ctx, d3d.input_layout);
    }

    ID3D11VertexShader *vs = NULL;
    ID3D11PixelShader *ps = NULL;
    hr = ID3D11Device_CreateVertexShader(d3d.device, ID3D10Blob_GetBufferPointer(vs_blob),
                                         ID3D10Blob_GetBufferSize(vs_blob), NULL, &vs);
    if (FAILED(hr)) sys_fatal("D3D11 CreateVertexShader failed");
    hr = ID3D11Device_CreatePixelShader(d3d.device, ID3D10Blob_GetBufferPointer(ps_blob),
                                        ID3D10Blob_GetBufferSize(ps_blob), NULL, &ps);
    if (FAILED(hr)) sys_fatal("D3D11 CreatePixelShader failed");

    ID3D10Blob_Release(vs_blob);
    ID3D10Blob_Release(ps_blob);

    uint16_t idx = (uint16_t)(d3d.shader_pool_count++);
    D3D11ShaderEntry *entry = &d3d.shader_pool[idx];
    entry->shader_id = shader_id;
    entry->vs = vs;
    entry->ps = ps;

    uint32_t slot = shader_id_hash(shader_id);
    while (d3d.shader_hash[slot] != 0xFFFFu) {
        slot = (slot + 1u) & SHADER_HASH_MASK;
    }
    d3d.shader_hash[slot] = idx;
    d3d.last_shader = entry;

    ID3D11DeviceContext_VSSetShader(d3d.ctx, vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(d3d.ctx, ps, NULL, 0);
    d3d.bound_vs = vs;
    d3d.bound_ps = ps;
    return entry;
}

static void d3d11_shaders_use(uint32_t shader_id, const D3D11UniformState *state) {
    D3D11ShaderEntry *found = NULL;
    if (d3d.last_shader && d3d.last_shader->shader_id == shader_id) {
        found = d3d.last_shader;
    } else {
        uint32_t slot = shader_id_hash(shader_id);
        while (d3d.shader_hash[slot] != 0xFFFFu) {
            D3D11ShaderEntry *cand = &d3d.shader_pool[d3d.shader_hash[slot]];
            if (cand->shader_id == shader_id) {
                found = cand;
                break;
            }
            slot = (slot + 1u) & SHADER_HASH_MASK;
        }
    }
    if (!found) {
        found = create_shader(shader_id);
        g_perf_cur.shader_switches++;
    } else {
        d3d.last_shader = found;
        if (d3d.bound_vs != found->vs || d3d.bound_ps != found->ps) {
            ID3D11DeviceContext_VSSetShader(d3d.ctx, found->vs, NULL, 0);
            ID3D11DeviceContext_PSSetShader(d3d.ctx, found->ps, NULL, 0);
            d3d.bound_vs = found->vs;
            d3d.bound_ps = found->ps;
            g_perf_cur.shader_switches++;
        }
    }

    if (!d3d.has_last_ubo || memcmp(&d3d.last_ubo, state, sizeof(D3D11UniformState)) != 0) {
        D3D11_MAPPED_SUBRESOURCE mapped;
        if (SUCCEEDED(ID3D11DeviceContext_Map(d3d.ctx, (ID3D11Resource *)d3d.state_cb, 0,
                                              D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            memcpy(mapped.pData, state, sizeof(D3D11UniformState));
            ID3D11DeviceContext_Unmap(d3d.ctx, (ID3D11Resource *)d3d.state_cb, 0);
            g_perf_cur.ubo_uploads++;
        }
        d3d.last_ubo = *state;
        d3d.has_last_ubo = true;
    }
}

/* ============================================================================
 * 4. Material / Combiner Helpers & Pipeline State Objects
 * ============================================================================ */

static uint32_t tex_cache_hash(const void *data, const void *pal,
                               uint8_t fmt, uint8_t siz,
                               uint32_t w, uint32_t h,
                               uint8_t cms, uint8_t cmt, bool linear) {
    uint64_t k = (uint64_t)(uintptr_t)data ^ ((uint64_t)(uintptr_t)pal * 0x9e3779b97f4a7c15ULL);
    k ^= ((uint64_t)w << 32) | (uint64_t)h;
    k ^= ((uint64_t)fmt << 24) | ((uint64_t)siz << 16) | ((uint64_t)cms << 8) | (uint64_t)cmt | ((uint64_t)linear << 31);
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    return (uint32_t)(k & (D3D11_TEX_CACHE_BUCKETS - 1u));
}

static uint8_t decode_cc_rgb(uint8_t val) {
    switch (val) {
        case G_CCMUX_COMBINED:
        case G_CCMUX_TEXEL0:       return D3D11_CC_TEXEL0;
        case G_CCMUX_TEXEL1:       return D3D11_CC_TEXEL1;
        case G_CCMUX_PRIMITIVE:    return D3D11_CC_PRIM;
        case G_CCMUX_SHADE:        return D3D11_CC_SHADE;
        case G_CCMUX_ENVIRONMENT:  return D3D11_CC_ENV;
        case G_CCMUX_TEXEL0_ALPHA: return D3D11_CC_TEXEL0A;
        case G_CCMUX_LOD_FRACTION: return D3D11_CC_LOD;
        default:                   return D3D11_CC_0;
    }
}

static uint8_t decode_cc_alpha(uint8_t val) {
    switch (val) {
        case G_ACMUX_COMBINED:
        case G_ACMUX_TEXEL0:       return D3D11_CC_TEXEL0;
        case G_ACMUX_TEXEL1:       return D3D11_CC_TEXEL1;
        case G_ACMUX_PRIMITIVE:    return D3D11_CC_PRIM;
        case G_ACMUX_SHADE:        return D3D11_CC_SHADE;
        case G_ACMUX_ENVIRONMENT:  return D3D11_CC_ENV;
        default:                   return D3D11_CC_0;
    }
}

static uint32_t material_to_shader_id(const StaticMaterial *m, bool is_2d) {
    uint32_t w0 = m->cc_w0;
    uint32_t w1 = m->cc_w1;
    uint8_t a  = (w0 >> 20) & 0xf;
    uint8_t b  = (w1 >> 28) & 0xf;
    uint8_t c  = (w0 >> 15) & 0x1f;
    uint8_t d  = (w1 >> 15) & 0x7;
    uint8_t aa = (w0 >> 12) & 0x7;
    uint8_t ab = (w1 >> 12) & 0x7;
    uint8_t ac = (w0 >> 9)  & 0x7;
    uint8_t ad = (w1 >> 9)  & 0x7;

    uint32_t id = 0;
    id |= (uint32_t)decode_cc_rgb(a)    << 0;
    id |= (uint32_t)decode_cc_rgb(b)    << 3;
    id |= (uint32_t)decode_cc_rgb(c)    << 6;
    id |= (uint32_t)decode_cc_rgb(d)    << 9;
    id |= (uint32_t)decode_cc_alpha(aa) << 12;
    id |= (uint32_t)decode_cc_alpha(ab) << 15;
    id |= (uint32_t)decode_cc_alpha(ac) << 18;
    id |= (uint32_t)decode_cc_alpha(ad) << 21;

    bool opt_tex_edge = (m->other_mode_l & CVG_X_ALPHA) ||
                        ((m->other_mode_l & G_AC_THRESHOLD) == G_AC_THRESHOLD);
    bool use_alpha = (m->other_mode_l & (G_BL_A_MEM << 18)) == 0 &&
                     ((m->other_mode_l & FORCE_BL) != 0 || !(m->other_mode_l & ALPHA_CVG_SEL));
    if (use_alpha || opt_tex_edge) {
        id |= D3D11_OPT_ALPHA;
    }
    if (!is_2d && (m->geometry_mode & G_FOG)) {
        id |= D3D11_OPT_FOG;
    }
    if (opt_tex_edge) {
        id |= D3D11_OPT_TEXTURE_EDGE;
    }
    if (!is_2d && (m->geometry_mode & G_LIGHTING)) {
        id |= D3D11_OPT_LIGHTING;
        if (m->geometry_mode & G_TEXTURE_GEN) {
            id |= D3D11_OPT_TEXGEN;
        }
    }
    return id;
}

static uint32_t apply_filter_shader_opt(uint32_t sid, const GPUTexture *tex) {
    if (d3d.filter_mode == 2 && tex && tex->linear_filter && !tex->is_hd) {
        sid |= D3D11_OPT_THREE_POINT;
    }
    return sid;
}

static int wrap_mode_idx(uint8_t cm) {
    if (cm & G_TX_CLAMP) return 0;
    if (cm & G_TX_MIRROR) return 1;
    return 2;
}

static D3D11_TEXTURE_ADDRESS_MODE wrap_idx_to_d3d(int idx) {
    if (idx == 0) return D3D11_TEXTURE_ADDRESS_CLAMP;
    if (idx == 1) return D3D11_TEXTURE_ADDRESS_MIRROR;
    return D3D11_TEXTURE_ADDRESS_WRAP;
}

static int desired_linear_idx(const GPUTexture *tex) {
    if (!tex || !tex->linear_filter) return 0;
    if (d3d.filter_mode == 1) return 1;
    if (d3d.filter_mode == 2 && tex->is_hd) return 1;
    return 0;
}

static void bind_texture_with_sampler(GPUTexture *tex) {
    ID3D11ShaderResourceView *want_srv = tex ? tex->srv : NULL;
    if (d3d.bound_srv != want_srv) {
        ID3D11DeviceContext_PSSetShaderResources(d3d.ctx, 0, 1, &want_srv);
        d3d.bound_srv = want_srv;
        g_perf_cur.tex_binds++;
    }
    if (!tex) return;
    int ws = wrap_mode_idx(tex->cms);
    int wt = wrap_mode_idx(tex->cmt);
    int lin = desired_linear_idx(tex);
    ID3D11SamplerState *samp = d3d.samplers[ws][wt][lin];
    if (d3d.bound_sampler != samp) {
        ID3D11DeviceContext_PSSetSamplers(d3d.ctx, 0, 1, &samp);
        d3d.bound_sampler = samp;
    }
}

static void bind_texture1_with_sampler(GPUTexture *tex) {
    ID3D11ShaderResourceView *want_srv = tex ? tex->srv : NULL;
    if (d3d.bound_srv1 != want_srv) {
        ID3D11DeviceContext_PSSetShaderResources(d3d.ctx, 1, 1, &want_srv);
        d3d.bound_srv1 = want_srv;
        g_perf_cur.tex_binds++;
    }
    if (!tex) return;
    int ws = wrap_mode_idx(tex->cms);
    int wt = wrap_mode_idx(tex->cmt);
    int lin = desired_linear_idx(tex);
    ID3D11SamplerState *samp = d3d.samplers[ws][wt][lin];
    if (d3d.bound_sampler1 != samp) {
        ID3D11DeviceContext_PSSetSamplers(d3d.ctx, 1, 1, &samp);
        d3d.bound_sampler1 = samp;
    }
}

static int cull_mode_to_idx(uint32_t cull_mode) {
    if (cull_mode == G_CULL_FRONT) return 1;
    if (cull_mode == G_CULL_BACK)  return 2;
    return 0;
}

static void apply_d3d_state_flags(bool z_test, bool z_upd, bool z_decal,
                                  bool use_alpha, uint32_t cull_mode) {
    if (!d3d.state_valid) {
        ID3D11DeviceContext_OMSetDepthStencilState(d3d.ctx, d3d.ds_states[z_test ? 1 : 0][z_upd ? 1 : 0], 0);
        ID3D11DeviceContext_RSSetState(d3d.ctx, d3d.rs_states[cull_mode_to_idx(cull_mode)][z_decal ? 1 : 0]);
        static const float k_bf[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        ID3D11DeviceContext_OMSetBlendState(d3d.ctx, d3d.blend_states[use_alpha ? 1 : 0], k_bf, 0xFFFFFFFFu);
        d3d.cur_depth_test = z_test;
        d3d.cur_depth_mask = z_upd;
        d3d.cur_poly_offset = z_decal;
        d3d.cur_blend = use_alpha;
        d3d.cur_cull_mode = cull_mode;
        d3d.state_valid = true;
        g_perf_cur.state_changes += 3;
        return;
    }
    if (d3d.cur_depth_test != z_test || d3d.cur_depth_mask != z_upd) {
        ID3D11DeviceContext_OMSetDepthStencilState(d3d.ctx, d3d.ds_states[z_test ? 1 : 0][z_upd ? 1 : 0], 0);
        d3d.cur_depth_test = z_test;
        d3d.cur_depth_mask = z_upd;
        g_perf_cur.state_changes++;
    }
    if (d3d.cur_poly_offset != z_decal || d3d.cur_cull_mode != cull_mode) {
        ID3D11DeviceContext_RSSetState(d3d.ctx, d3d.rs_states[cull_mode_to_idx(cull_mode)][z_decal ? 1 : 0]);
        d3d.cur_poly_offset = z_decal;
        d3d.cur_cull_mode = cull_mode;
        g_perf_cur.state_changes++;
    }
    if (d3d.cur_blend != use_alpha) {
        static const float k_bf[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        ID3D11DeviceContext_OMSetBlendState(d3d.ctx, d3d.blend_states[use_alpha ? 1 : 0], k_bf, 0xFFFFFFFFu);
        d3d.cur_blend = use_alpha;
        g_perf_cur.state_changes++;
    }
}

static void apply_material_d3d_state(const StaticMaterial *m, bool is_2d) {
    bool z_test  = !is_2d && (m->geometry_mode & G_ZBUFFER) != 0;
    bool z_upd   = !is_2d && (m->other_mode_l & Z_UPD) != 0;
    bool z_decal = (m->other_mode_l & ZMODE_DEC) == ZMODE_DEC;
    bool use_alpha = (m->other_mode_l & (G_BL_A_MEM << 18)) == 0 &&
                     ((m->other_mode_l & FORCE_BL) != 0 || !(m->other_mode_l & ALPHA_CVG_SEL));
    uint32_t cull_mode = is_2d ? 0u : (m->geometry_mode & G_CULL_BOTH);
    apply_d3d_state_flags(z_test, z_upd, z_decal, use_alpha, cull_mode);
}

static void precompute_mat_lights(const StaticMaterial *m, bool *out_has,
                                  float out_dirs[D3D11_MAX_LIGHTS][4],
                                  float out_cols[D3D11_MAX_LIGHTS][4],
                                  float out_amb[4]) {
    bool has = (m->num_lights > 0 &&
        (m->light_cols[0][0] || m->light_cols[0][1] || m->light_cols[0][2] ||
         m->light_cols[1][0] || m->light_cols[1][1] || m->light_cols[1][2] ||
         m->ambient_col[0]   || m->ambient_col[1]   || m->ambient_col[2]));
    *out_has = has;
    if (!has) return;
    for (int i = 0; i < 2; i++) {
        float dx = (float)m->light_dirs[i][0];
        float dy = (float)m->light_dirs[i][1];
        float dz = (float)m->light_dirs[i][2];
        float len2 = dx * dx + dy * dy + dz * dz;
        if (len2 > 1e-8f) {
            float inv = 1.0f / sqrtf(len2);
            dx *= inv; dy *= inv; dz *= inv;
        }
        out_dirs[i][0] = dx; out_dirs[i][1] = dy; out_dirs[i][2] = dz; out_dirs[i][3] = 0.0f;
        out_cols[i][0] = m->light_cols[i][0] * (1.0f / 255.0f);
        out_cols[i][1] = m->light_cols[i][1] * (1.0f / 255.0f);
        out_cols[i][2] = m->light_cols[i][2] * (1.0f / 255.0f);
        out_cols[i][3] = 1.0f;
    }
    out_amb[0] = m->ambient_col[0] * (1.0f / 255.0f);
    out_amb[1] = m->ambient_col[1] * (1.0f / 255.0f);
    out_amb[2] = m->ambient_col[2] * (1.0f / 255.0f);
    out_amb[3] = 1.0f;
}

static void fill_uniform_state_mats(D3D11UniformState *ubo, const StaticMaterial *m,
                                    const float mvp[4][4], const float modelview[4][4],
                                    GPUTexture *tex) {
    memcpy(ubo->mvp, mvp, sizeof(ubo->mvp));
    memcpy(ubo->modelview, modelview, sizeof(ubo->modelview));

    bool has_mat_lights = false;
    precompute_mat_lights(m, &has_mat_lights, ubo->light_dirs, ubo->light_cols, ubo->ambient_col);
    if (!has_mat_lights) {
        memcpy(ubo->light_dirs, d3d.lights_dirs_4, sizeof(ubo->light_dirs));
        memcpy(ubo->light_cols, d3d.lights_cols_4, sizeof(ubo->light_cols));
        memcpy(ubo->ambient_col, d3d.lights_amb_4, sizeof(ubo->ambient_col));
    }

    for (int i = 0; i < 4; i++) {
        ubo->env_col[i]  = m->env_color[i]  * (1.0f / 255.0f);
        ubo->prim_col[i] = m->prim_color[i] * (1.0f / 255.0f);
        ubo->fog_col[i]  = m->fog_color[i]  * (1.0f / 255.0f);
    }
    ubo->fog_params[0] = 0.0f;
    ubo->fog_params[1] = 0.0f;

    float tw = tex ? (float)tex->width  : (m->tex_width  ? (float)m->tex_width  : 1.0f);
    float th = tex ? (float)tex->height : (m->tex_height ? (float)m->tex_height : 1.0f);
    if (m->geometry_mode & G_TEXTURE_GEN) {
        ubo->tex_scale[0] = m->tex_scale_s * (1.0f / 32.0f);
        ubo->tex_scale[1] = m->tex_scale_t * (1.0f / 32.0f);
    } else {
        ubo->tex_scale[0] = (m->tex_scale_s * (1.0f / 65536.0f)) * tw;
        ubo->tex_scale[1] = (m->tex_scale_t * (1.0f / 65536.0f)) * th;
    }
    ubo->tex_size[0][0] = tw; ubo->tex_size[0][1] = th;
    ubo->tex_size[1][0] = tw; ubo->tex_size[1][1] = th;
    ubo->tex_offset[0] = m->tex_ofs_s;
    ubo->tex_offset[1] = m->tex_ofs_t;
    ubo->tex_offset[2] = 0.0f;
    ubo->tex_offset[3] = 0.0f;
}

static void fill_uniform_state(D3D11UniformState *ubo, const StaticMaterial *m,
                               const float model[4][4], GPUTexture *tex, bool is_2d) {
    float mvp[4][4], mv[4][4];
    if (is_2d || !model) {
        r_mat4_identity(mvp);
        r_mat4_identity(mv);
    } else {
        r_mat4_mul(mvp, model, d3d.vp);
        r_mat4_mul(mv, model, d3d.view);
    }
    fill_uniform_state_mats(ubo, m, mvp, mv, tex);
}

/* ============================================================================
 * 5. SwapChain, Backbuffer, Depth & MSAA Target Management
 * ============================================================================ */

static void destroy_msaa_targets(void) {
    if (d3d.msaa_rtv)       { ID3D11RenderTargetView_Release(d3d.msaa_rtv); d3d.msaa_rtv = NULL; }
    if (d3d.msaa_color_tex) { ID3D11Texture2D_Release(d3d.msaa_color_tex); d3d.msaa_color_tex = NULL; }
    if (d3d.msaa_dsv)       { ID3D11DepthStencilView_Release(d3d.msaa_dsv); d3d.msaa_dsv = NULL; }
    if (d3d.msaa_depth_tex) { ID3D11Texture2D_Release(d3d.msaa_depth_tex); d3d.msaa_depth_tex = NULL; }
    d3d.msaa_width = 0;
    d3d.msaa_height = 0;
    d3d.msaa_samples = 0;
}

static void destroy_swap_targets(void) {
    destroy_msaa_targets();
    if (d3d.ctx) {
        ID3D11DeviceContext_OMSetRenderTargets(d3d.ctx, 0, NULL, NULL);
    }
    if (d3d.backbuf_rtv) { ID3D11RenderTargetView_Release(d3d.backbuf_rtv); d3d.backbuf_rtv = NULL; }
    if (d3d.backbuf_tex) { ID3D11Texture2D_Release(d3d.backbuf_tex); d3d.backbuf_tex = NULL; }
    if (d3d.depth_dsv)   { ID3D11DepthStencilView_Release(d3d.depth_dsv); d3d.depth_dsv = NULL; }
    if (d3d.depth_tex)   { ID3D11Texture2D_Release(d3d.depth_tex); d3d.depth_tex = NULL; }
}

static void create_swap_targets(uint32_t width, uint32_t height) {
    if (width == 0) width = 1;
    if (height == 0) height = 1;

    HRESULT hr = IDXGISwapChain1_GetBuffer(d3d.swapchain, 0, &kIID_ID3D11Texture2D, (void **)&d3d.backbuf_tex);
    if (FAILED(hr) || !d3d.backbuf_tex) sys_fatal("D3D11 GetBuffer(0) failed");

    hr = ID3D11Device_CreateRenderTargetView(d3d.device, (ID3D11Resource *)d3d.backbuf_tex, NULL, &d3d.backbuf_rtv);
    if (FAILED(hr)) sys_fatal("D3D11 CreateRenderTargetView failed");

    D3D11_TEXTURE2D_DESC ddesc;
    memset(&ddesc, 0, sizeof(ddesc));
    ddesc.Width = width;
    ddesc.Height = height;
    ddesc.MipLevels = 1;
    ddesc.ArraySize = 1;
    ddesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    ddesc.SampleDesc.Count = 1;
    ddesc.SampleDesc.Quality = 0;
    ddesc.Usage = D3D11_USAGE_DEFAULT;
    ddesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;

    hr = ID3D11Device_CreateTexture2D(d3d.device, &ddesc, NULL, &d3d.depth_tex);
    if (FAILED(hr)) sys_fatal("D3D11 CreateTexture2D(depth) failed");

    hr = ID3D11Device_CreateDepthStencilView(d3d.device, (ID3D11Resource *)d3d.depth_tex, NULL, &d3d.depth_dsv);
    if (FAILED(hr)) sys_fatal("D3D11 CreateDepthStencilView failed");

    d3d.width = width;
    d3d.height = height;

    D3D11_VIEWPORT vp;
    vp.TopLeftX = 0.0f;
    vp.TopLeftY = 0.0f;
    vp.Width = (float)width;
    vp.Height = (float)height;
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;
    ID3D11DeviceContext_RSSetViewports(d3d.ctx, 1, &vp);

    D3D11_RECT sc = { 0, 0, (LONG)width, (LONG)height };
    ID3D11DeviceContext_RSSetScissorRects(d3d.ctx, 1, &sc);
    d3d.cur_scissor_on = false;
    d3d.cur_scissor_rect[0] = 0;
    d3d.cur_scissor_rect[1] = 0;
    d3d.cur_scissor_rect[2] = (int)width;
    d3d.cur_scissor_rect[3] = (int)height;
}

static bool ensure_msaa_targets(uint32_t width, uint32_t height) {
    int want = (int)d3d.msaa_requested;
    if (want <= 1) {
        if (d3d.msaa_color_tex) destroy_msaa_targets();
        return false;
    }
    if (want >= 8) want = 8;
    else if (want >= 4) want = 4;
    else want = 2;

    while (want > 1) {
        UINT q = 0;
        if (SUCCEEDED(ID3D11Device_CheckMultisampleQualityLevels(d3d.device, DXGI_FORMAT_R8G8B8A8_UNORM, (UINT)want, &q)) && q > 0) {
            break;
        }
        want /= 2;
    }
    if (want <= 1) {
        if (d3d.msaa_color_tex) destroy_msaa_targets();
        return false;
    }
    if (d3d.msaa_color_tex && d3d.msaa_width == width && d3d.msaa_height == height && d3d.msaa_samples == want) {
        return true;
    }

    destroy_msaa_targets();

    D3D11_TEXTURE2D_DESC cdesc;
    memset(&cdesc, 0, sizeof(cdesc));
    cdesc.Width = width;
    cdesc.Height = height;
    cdesc.MipLevels = 1;
    cdesc.ArraySize = 1;
    cdesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    cdesc.SampleDesc.Count = (UINT)want;
    cdesc.SampleDesc.Quality = 0;
    cdesc.Usage = D3D11_USAGE_DEFAULT;
    cdesc.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (FAILED(ID3D11Device_CreateTexture2D(d3d.device, &cdesc, NULL, &d3d.msaa_color_tex)) ||
        FAILED(ID3D11Device_CreateRenderTargetView(d3d.device, (ID3D11Resource *)d3d.msaa_color_tex, NULL, &d3d.msaa_rtv))) {
        destroy_msaa_targets();
        return false;
    }

    D3D11_TEXTURE2D_DESC ddesc = cdesc;
    ddesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    ddesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    if (FAILED(ID3D11Device_CreateTexture2D(d3d.device, &ddesc, NULL, &d3d.msaa_depth_tex)) ||
        FAILED(ID3D11Device_CreateDepthStencilView(d3d.device, (ID3D11Resource *)d3d.msaa_depth_tex, NULL, &d3d.msaa_dsv))) {
        destroy_msaa_targets();
        return false;
    }

    d3d.msaa_width = width;
    d3d.msaa_height = height;
    d3d.msaa_samples = want;
    return true;
}

static void resize_swapchain(uint32_t width, uint32_t height) {
    if (width == 0 || height == 0) return;
    if (width == d3d.width && height == d3d.height && d3d.backbuf_rtv) return;
    destroy_swap_targets();
    HRESULT hr = IDXGISwapChain1_ResizeBuffers(d3d.swapchain, d3d.swap_buf_count, width, height,
                                               DXGI_FORMAT_R8G8B8A8_UNORM, d3d.swap_flags);
    if (FAILED(hr)) {
        sys_fatal("D3D11 ResizeBuffers(%u, %u) failed (0x%08lx)", width, height, (unsigned long)hr);
    }
    create_swap_targets(width, height);
}

/* ============================================================================
 * 6. r_init / r_shutdown / Frame Lifecycle / Present
 * ============================================================================ */

#ifdef EXTERNAL_DATA
static void bg_precache_shutdown(void);
static void bg_precache_pump_uploads(void);
#endif

static void tex_cache_clear_all(void) {
    for (uint32_t b = 0; b < D3D11_TEX_CACHE_BUCKETS; b++) {
        GPUTexture *cur = s_tex_cache[b];
        while (cur) {
            GPUTexture *next = cur->cache_next;
            if (cur->srv)     ID3D11ShaderResourceView_Release(cur->srv);
            if (cur->d3d_tex) ID3D11Texture2D_Release(cur->d3d_tex);
            free(cur);
            cur = next;
        }
        s_tex_cache[b] = NULL;
    }
}

void r_init(uint32_t width, uint32_t height) {
    memset(&d3d, 0, sizeof(d3d));
    memset(&s_dyn_batch, 0, sizeof(s_dyn_batch));
    memset(d3d.shader_hash, 0xFF, sizeof(d3d.shader_hash));

    if (!s_attached_wnd) sys_fatal("D3D11: no SDL window attached");
    SDL_SysWMinfo wmi;
    SDL_VERSION(&wmi.version);
    if (!SDL_GetWindowWMInfo(s_attached_wnd, &wmi)) sys_fatal("D3D11: SDL_GetWindowWMInfo failed");
    HWND hwnd = wmi.info.win.window;
    if (!hwnd) sys_fatal("D3D11: invalid HWND");

    d3d.d3d11_mod = LoadLibraryA("d3d11.dll");
    if (!d3d.d3d11_mod) sys_fatal("Failed to load d3d11.dll");
    PFN_D3D11_CREATE_DEVICE pfnCreateDev =
        (PFN_D3D11_CREATE_DEVICE)(void *)GetProcAddress(d3d.d3d11_mod, "D3D11CreateDevice");
    if (!pfnCreateDev) sys_fatal("Missing D3D11CreateDevice in d3d11.dll");

    d3d.d3dcompiler_mod = LoadLibraryA("d3dcompiler_47.dll");
    if (!d3d.d3dcompiler_mod) d3d.d3dcompiler_mod = LoadLibraryA("d3dcompiler_43.dll");
    if (!d3d.d3dcompiler_mod) sys_fatal("Failed to load d3dcompiler_47.dll");
    d3d.pfn_D3DCompile = (PFN_D3DCOMPILE)(void *)GetProcAddress(d3d.d3dcompiler_mod, "D3DCompile");
    if (!d3d.pfn_D3DCompile) sys_fatal("Missing D3DCompile");

    D3D_FEATURE_LEVEL fl_req[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    D3D_FEATURE_LEVEL fl_got = D3D_FEATURE_LEVEL_11_0;
    UINT dev_flags = D3D11_CREATE_DEVICE_SINGLETHREADED;
    HRESULT hr = pfnCreateDev(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, dev_flags,
                              fl_req, 2, D3D11_SDK_VERSION,
                              &d3d.device, &fl_got, &d3d.ctx);
    if (FAILED(hr)) {
        hr = pfnCreateDev(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, dev_flags,
                          &fl_req[1], 1, D3D11_SDK_VERSION,
                          &d3d.device, &fl_got, &d3d.ctx);
    }
    if (FAILED(hr) || !d3d.device || !d3d.ctx) {
        sys_fatal("D3D11CreateDevice failed (0x%08lx)", (unsigned long)hr);
    }
    d3d.sm5_supported = (fl_got >= D3D_FEATURE_LEVEL_11_0);

    IDXGIDevice *dxgi_dev = NULL;
    IDXGIDevice1 *dxgi_dev1 = NULL;
    IDXGIAdapter *adapter = NULL;
    IDXGIFactory2 *factory2 = NULL;
    IDXGIFactory5 *factory5 = NULL;
    char adapter_name[128] = "Direct3D 11 GPU";

    hr = ID3D11Device_QueryInterface(d3d.device, &kIID_IDXGIDevice, (void **)&dxgi_dev);
    if (FAILED(hr)) sys_fatal("QueryInterface(IDXGIDevice) failed");
    if (SUCCEEDED(ID3D11Device_QueryInterface(d3d.device, &kIID_IDXGIDevice1, (void **)&dxgi_dev1)) && dxgi_dev1) {
        IDXGIDevice1_SetMaximumFrameLatency(dxgi_dev1, 4);
        IDXGIDevice1_Release(dxgi_dev1);
    }
    hr = IDXGIDevice_GetAdapter(dxgi_dev, &adapter);
    IDXGIDevice_Release(dxgi_dev);
    if (FAILED(hr)) sys_fatal("IDXGIDevice::GetAdapter failed");

    DXGI_ADAPTER_DESC adesc;
    if (SUCCEEDED(IDXGIAdapter_GetDesc(adapter, &adesc))) {
        WideCharToMultiByte(CP_UTF8, 0, adesc.Description, -1, adapter_name, (int)sizeof(adapter_name), NULL, NULL);
    }

    hr = IDXGIAdapter_GetParent(adapter, &kIID_IDXGIFactory2, (void **)&factory2);
    IDXGIAdapter_Release(adapter);
    if (FAILED(hr)) sys_fatal("IDXGIAdapter::GetParent(IDXGIFactory2) failed");

    BOOL tearing = FALSE;
    if (SUCCEEDED(IDXGIFactory2_QueryInterface(factory2, &kIID_IDXGIFactory5, (void **)&factory5)) && factory5) {
        if (FAILED(IDXGIFactory5_CheckFeatureSupport(factory5, DXGI_FEATURE_PRESENT_ALLOW_TEARING,
                                                     &tearing, sizeof(tearing)))) {
            tearing = FALSE;
        }
        IDXGIFactory5_Release(factory5);
    }
    d3d.allow_tearing = (tearing == TRUE);
    d3d.swap_flags = d3d.allow_tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0u;
    d3d.swap_buf_count = 4;

    DXGI_SWAP_CHAIN_DESC1 scd;
    memset(&scd, 0, sizeof(scd));
    scd.Width = width ? width : 1;
    scd.Height = height ? height : 1;
    scd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    scd.Stereo = FALSE;
    scd.SampleDesc.Count = 1;
    scd.SampleDesc.Quality = 0;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.BufferCount = d3d.swap_buf_count;
    scd.Scaling = DXGI_SCALING_STRETCH;
    scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    scd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    scd.Flags = d3d.swap_flags;

    hr = IDXGIFactory2_CreateSwapChainForHwnd(factory2, (IUnknown *)d3d.device, hwnd,
                                              &scd, NULL, NULL, &d3d.swapchain);
    if (FAILED(hr)) {
        /* Fallback without tearing / flip-discard on older Windows 7/8 */
        d3d.allow_tearing = false;
        d3d.swap_flags = 0;
        d3d.swap_buf_count = 2;
        scd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        scd.BufferCount = d3d.swap_buf_count;
        scd.Flags = 0;
        hr = IDXGIFactory2_CreateSwapChainForHwnd(factory2, (IUnknown *)d3d.device, hwnd,
                                                  &scd, NULL, NULL, &d3d.swapchain);
    }
    IDXGIFactory2_MakeWindowAssociation(factory2, hwnd, DXGI_MWA_NO_ALT_ENTER);
    IDXGIFactory2_Release(factory2);
    if (FAILED(hr) || !d3d.swapchain) {
        sys_fatal("D3D11 CreateSwapChainForHwnd failed (0x%08lx)", (unsigned long)hr);
    }

    /* Pre-create Rasterizer states */
    static const D3D11_CULL_MODE k_culls[3] = { D3D11_CULL_NONE, D3D11_CULL_FRONT, D3D11_CULL_BACK };
    for (int c = 0; c < 3; c++) {
        for (int dec = 0; dec < 2; dec++) {
            D3D11_RASTERIZER_DESC rd;
            memset(&rd, 0, sizeof(rd));
            rd.FillMode = D3D11_FILL_SOLID;
            rd.CullMode = k_culls[c];
            rd.FrontCounterClockwise = TRUE;
            rd.DepthBias = dec ? -2 : 0;
            rd.SlopeScaledDepthBias = dec ? -2.0f : 0.0f;
            rd.DepthBiasClamp = 0.0f;
            rd.DepthClipEnable = TRUE;
            rd.ScissorEnable = TRUE;
            rd.MultisampleEnable = TRUE;
            rd.AntialiasedLineEnable = FALSE;
            ID3D11Device_CreateRasterizerState(d3d.device, &rd, &d3d.rs_states[c][dec]);
        }
    }

    /* Pre-create DepthStencil states */
    for (int zt = 0; zt < 2; zt++) {
        for (int zu = 0; zu < 2; zu++) {
            D3D11_DEPTH_STENCIL_DESC dsd;
            memset(&dsd, 0, sizeof(dsd));
            dsd.DepthEnable = zt ? TRUE : FALSE;
            dsd.DepthWriteMask = zu ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
            dsd.DepthFunc = D3D11_COMPARISON_LESS;
            dsd.StencilEnable = FALSE;
            ID3D11Device_CreateDepthStencilState(d3d.device, &dsd, &d3d.ds_states[zt][zu]);
        }
    }

    /* Pre-create Blend states */
    for (int bl = 0; bl < 2; bl++) {
        D3D11_BLEND_DESC bd;
        memset(&bd, 0, sizeof(bd));
        bd.RenderTarget[0].BlendEnable = bl ? TRUE : FALSE;
        bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        ID3D11Device_CreateBlendState(d3d.device, &bd, &d3d.blend_states[bl]);
    }

    /* Pre-create all 18 Sampler states */
    for (int ws = 0; ws < 3; ws++) {
        for (int wt = 0; wt < 3; wt++) {
            for (int lin = 0; lin < 2; lin++) {
                D3D11_SAMPLER_DESC sd;
                memset(&sd, 0, sizeof(sd));
                sd.Filter = lin ? D3D11_FILTER_MIN_MAG_MIP_LINEAR : D3D11_FILTER_MIN_MAG_MIP_POINT;
                sd.AddressU = wrap_idx_to_d3d(ws);
                sd.AddressV = wrap_idx_to_d3d(wt);
                sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
                sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
                sd.MinLOD = 0.0f;
                sd.MaxLOD = 0.0f;
                ID3D11Device_CreateSamplerState(d3d.device, &sd, &d3d.samplers[ws][wt][lin]);
            }
        }
    }

    /* Constant Buffer */
    D3D11_BUFFER_DESC cbd;
    memset(&cbd, 0, sizeof(cbd));
    cbd.ByteWidth = (UINT)((sizeof(D3D11UniformState) + 15u) & ~15u);
    cbd.Usage = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(ID3D11Device_CreateBuffer(d3d.device, &cbd, NULL, &d3d.state_cb))) {
        sys_fatal("D3D11 CreateBuffer(CB) failed");
    }
    ID3D11DeviceContext_VSSetConstantBuffers(d3d.ctx, 0, 1, &d3d.state_cb);
    ID3D11DeviceContext_PSSetConstantBuffers(d3d.ctx, 0, 1, &d3d.state_cb);

    /* Dynamic Vertex Buffer */
    d3d.dyn_vb_cap_bytes = (size_t)D3D11_DYN_VBO_VERTS * sizeof(RenderVertex);
    d3d.dyn_vb_cursor = 0;
    D3D11_BUFFER_DESC vbd;
    memset(&vbd, 0, sizeof(vbd));
    vbd.ByteWidth = (UINT)d3d.dyn_vb_cap_bytes;
    vbd.Usage = D3D11_USAGE_DYNAMIC;
    vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(ID3D11Device_CreateBuffer(d3d.device, &vbd, NULL, &d3d.dyn_vb))) {
        sys_fatal("D3D11 CreateBuffer(DynVB) failed");
    }

    ID3D11DeviceContext_IASetPrimitiveTopology(d3d.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    d3d.filter_mode = 2;
    d3d.msaa_requested = 4;
    d3d.lights_cols_4[0][3] = 1.0f;
    d3d.lights_cols_4[1][3] = 1.0f;
    d3d.lights_amb_4[3] = 1.0f;
    r_mat4_identity(d3d.view);
    r_mat4_identity(d3d.proj);
    r_mat4_identity(d3d.vp);

    create_swap_targets(scd.Width, scd.Height);

    char ver_buf[128];
    snprintf(ver_buf, sizeof(ver_buf), "Direct3D 11 (FL %d.%d) [flip_discard=1 tear=%d]",
             (fl_got >> 12) & 0xf, (fl_got >> 8) & 0xf, d3d.allow_tearing ? 1 : 0);
    perf_profiler_set_gl_info(adapter_name, ver_buf);
}

void r_shutdown(void) {
#ifdef EXTERNAL_DATA
    bg_precache_shutdown();
#endif
    s_dyn_batch.count = 0;
    tex_cache_clear_all();
    destroy_swap_targets();

    for (size_t i = 0; i < d3d.shader_pool_count; i++) {
        if (d3d.shader_pool[i].vs) ID3D11VertexShader_Release(d3d.shader_pool[i].vs);
        if (d3d.shader_pool[i].ps) ID3D11PixelShader_Release(d3d.shader_pool[i].ps);
    }
    d3d.shader_pool_count = 0;

    for (int c = 0; c < 3; c++)
        for (int dec = 0; dec < 2; dec++)
            if (d3d.rs_states[c][dec]) ID3D11RasterizerState_Release(d3d.rs_states[c][dec]);
    for (int zt = 0; zt < 2; zt++)
        for (int zu = 0; zu < 2; zu++)
            if (d3d.ds_states[zt][zu]) ID3D11DepthStencilState_Release(d3d.ds_states[zt][zu]);
    for (int bl = 0; bl < 2; bl++)
        if (d3d.blend_states[bl]) ID3D11BlendState_Release(d3d.blend_states[bl]);
    for (int ws = 0; ws < 3; ws++)
        for (int wt = 0; wt < 3; wt++)
            for (int lin = 0; lin < 2; lin++)
                if (d3d.samplers[ws][wt][lin]) ID3D11SamplerState_Release(d3d.samplers[ws][wt][lin]);

    if (d3d.dyn_vb)       ID3D11Buffer_Release(d3d.dyn_vb);
    if (d3d.state_cb)     ID3D11Buffer_Release(d3d.state_cb);
    if (d3d.input_layout) ID3D11InputLayout_Release(d3d.input_layout);
    if (d3d.swapchain)    IDXGISwapChain1_Release(d3d.swapchain);
    if (d3d.ctx)          ID3D11DeviceContext_Release(d3d.ctx);
    if (d3d.device)       ID3D11Device_Release(d3d.device);
    if (d3d.d3dcompiler_mod) FreeLibrary(d3d.d3dcompiler_mod);
    if (d3d.d3d11_mod)       FreeLibrary(d3d.d3d11_mod);
    memset(&d3d, 0, sizeof(d3d));
}

void r_d3d11_present(bool vsync) {
    if (!d3d.swapchain) return;
    UINT sync_interval = vsync ? 1u : 0u;
    UINT flags = (!vsync && d3d.allow_tearing) ? DXGI_PRESENT_ALLOW_TEARING : 0u;
    IDXGISwapChain1_Present(d3d.swapchain, sync_interval, flags);
}

void r_begin_frame_clear(uint32_t width, uint32_t height, float r, float g, float b, float a) {
    s_dyn_batch.count = 0;
    if (width == 0) width = 1;
    if (height == 0) height = 1;
    if (width != d3d.width || height != d3d.height || !d3d.backbuf_rtv) {
        resize_swapchain(width, height);
    }

    d3d.has_inherited_cc = false;
    d3d.has_inherited_lights = false;

    float clear_col[4] = { r, g, b, a };
    if (ensure_msaa_targets(d3d.width, d3d.height)) {
        d3d.msaa_active_this_frame = true;
        ID3D11DeviceContext_OMSetRenderTargets(d3d.ctx, 1, &d3d.msaa_rtv, d3d.msaa_dsv);
        ID3D11DeviceContext_ClearRenderTargetView(d3d.ctx, d3d.msaa_rtv, clear_col);
        ID3D11DeviceContext_ClearDepthStencilView(d3d.ctx, d3d.msaa_dsv,
                                                  D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
    } else {
        d3d.msaa_active_this_frame = false;
        ID3D11DeviceContext_OMSetRenderTargets(d3d.ctx, 1, &d3d.backbuf_rtv, d3d.depth_dsv);
        ID3D11DeviceContext_ClearRenderTargetView(d3d.ctx, d3d.backbuf_rtv, clear_col);
        ID3D11DeviceContext_ClearDepthStencilView(d3d.ctx, d3d.depth_dsv,
                                                  D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
    }

    if (d3d.cur_scissor_on) {
        D3D11_RECT sc = { 0, 0, (LONG)d3d.width, (LONG)d3d.height };
        ID3D11DeviceContext_RSSetScissorRects(d3d.ctx, 1, &sc);
        d3d.cur_scissor_on = false;
        d3d.cur_scissor_rect[0] = 0; d3d.cur_scissor_rect[1] = 0;
        d3d.cur_scissor_rect[2] = (int)d3d.width; d3d.cur_scissor_rect[3] = (int)d3d.height;
    }
}

void r_begin_frame(uint32_t width, uint32_t height) {
    r_begin_frame_clear(width, height, 0.0f, 0.0f, 0.0f, 1.0f);
}

void r_clear_color(float r, float g, float b, float a) {
    r_flush_batch();
    float clear_col[4] = { r, g, b, a };
    ID3D11RenderTargetView *rtv = d3d.msaa_active_this_frame ? d3d.msaa_rtv : d3d.backbuf_rtv;
    if (rtv) {
        ID3D11DeviceContext_ClearRenderTargetView(d3d.ctx, rtv, clear_col);
    }
}

void r_resolve_msaa(void) {
    r_flush_batch();
    if (!d3d.msaa_active_this_frame || !d3d.msaa_color_tex) return;
    d3d.msaa_active_this_frame = false;
    ID3D11DeviceContext_ResolveSubresource(d3d.ctx,
                                           (ID3D11Resource *)d3d.backbuf_tex, 0,
                                           (ID3D11Resource *)d3d.msaa_color_tex, 0,
                                           DXGI_FORMAT_R8G8B8A8_UNORM);
    ID3D11DeviceContext_OMSetRenderTargets(d3d.ctx, 1, &d3d.backbuf_rtv, NULL);
}

void r_end_frame(void) {
    r_flush_batch();
    if (d3d.msaa_active_this_frame) {
        r_resolve_msaa();
    }
#ifdef EXTERNAL_DATA
    bg_precache_pump_uploads();
#endif
}

void r_set_camera(const float view[4][4], const float proj[4][4]) {
    memcpy(d3d.view, view, sizeof(d3d.view));
    memcpy(d3d.proj, proj, sizeof(d3d.proj));
    r_mat4_mul(d3d.vp, d3d.view, d3d.proj);
}

void r_set_lights(const RenderLights *lights) {
    if (!lights) return;
    d3d.lights = *lights;
    for (int i = 0; i < 2; i++) {
        d3d.lights_dirs_4[i][0] = lights->dirs[i][0];
        d3d.lights_dirs_4[i][1] = lights->dirs[i][1];
        d3d.lights_dirs_4[i][2] = lights->dirs[i][2];
        d3d.lights_dirs_4[i][3] = 0.0f;
        d3d.lights_cols_4[i][0] = lights->cols[i][0];
        d3d.lights_cols_4[i][1] = lights->cols[i][1];
        d3d.lights_cols_4[i][2] = lights->cols[i][2];
        d3d.lights_cols_4[i][3] = 1.0f;
    }
    d3d.lights_amb_4[0] = lights->ambient[0];
    d3d.lights_amb_4[1] = lights->ambient[1];
    d3d.lights_amb_4[2] = lights->ambient[2];
    d3d.lights_amb_4[3] = 1.0f;
}

void r_set_scissor(int x, int y, int w, int h) {
    int left = x < 0 ? 0 : x;
    int top  = y < 0 ? 0 : y;
    int right = x + (w > 0 ? w : 0);
    int bottom = y + (h > 0 ? h : 0);
    if (right < left) right = left;
    if (bottom < top) bottom = top;
    if (d3d.cur_scissor_on &&
        d3d.cur_scissor_rect[0] == left && d3d.cur_scissor_rect[1] == top &&
        d3d.cur_scissor_rect[2] == right && d3d.cur_scissor_rect[3] == bottom) {
        return;
    }
    r_flush_batch();
    D3D11_RECT sc = { (LONG)left, (LONG)top, (LONG)right, (LONG)bottom };
    ID3D11DeviceContext_RSSetScissorRects(d3d.ctx, 1, &sc);
    d3d.cur_scissor_on = true;
    d3d.cur_scissor_rect[0] = left;
    d3d.cur_scissor_rect[1] = top;
    d3d.cur_scissor_rect[2] = right;
    d3d.cur_scissor_rect[3] = bottom;
}

void r_set_scissor_2d(int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) {
        if (d3d.cur_scissor_on) {
            r_flush_batch();
            D3D11_RECT sc = { 0, 0, (LONG)d3d.width, (LONG)d3d.height };
            ID3D11DeviceContext_RSSetScissorRects(d3d.ctx, 1, &sc);
            d3d.cur_scissor_on = false;
            d3d.cur_scissor_rect[0] = 0; d3d.cur_scissor_rect[1] = 0;
            d3d.cur_scissor_rect[2] = (int)d3d.width; d3d.cur_scissor_rect[3] = (int)d3d.height;
        }
        return;
    }
    int sx = (x * (int)d3d.width) / 320;
    int sw = (((x + w) * (int)d3d.width) / 320) - sx;
    int sy_top = (y * (int)d3d.height) / 240;
    int sy_bot = (((y + h) * (int)d3d.height) / 240);
    r_set_scissor(sx, sy_top, sw, sy_bot - sy_top);
}

float r_get_aspect_ratio(void) {
    return (d3d.height > 0) ? ((float)d3d.width / (float)d3d.height) : (4.0f / 3.0f);
}

void r_set_filter_mode(uint32_t mode) {
    d3d.filter_mode = mode;
}

void r_set_msaa(uint32_t samples) {
    d3d.msaa_requested = samples;
}

/* ============================================================================
 * 7. Texture Upload, Direct PNG/HD Loader & Async Background Precache
 * ============================================================================ */

static void create_d3d_texture_rgba8(GPUTexture *tex, uint32_t pw, uint32_t ph, const uint8_t *rgba) {
    D3D11_TEXTURE2D_DESC td;
    memset(&td, 0, sizeof(td));
    td.Width = pw;
    td.Height = ph;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.SampleDesc.Quality = 0;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA init_data;
    init_data.pSysMem = rgba;
    init_data.SysMemPitch = pw * 4u;
    init_data.SysMemSlicePitch = 0;

    if (SUCCEEDED(ID3D11Device_CreateTexture2D(d3d.device, &td, &init_data, &tex->d3d_tex))) {
        ID3D11Device_CreateShaderResourceView(d3d.device, (ID3D11Resource *)tex->d3d_tex, NULL, &tex->srv);
    }
}

#ifdef EXTERNAL_DATA
static pthread_mutex_t s_fs_mutex = PTHREAD_MUTEX_INITIALIZER;

static void *fs_load_file_locked(const char *vpath, uint64_t *outsize) {
    pthread_mutex_lock(&s_fs_mutex);
    void *buf = fs_load_file(vpath, outsize);
    pthread_mutex_unlock(&s_fs_mutex);
    return buf;
}

static bool is_external_tex_name(const uint8_t *src) {
    return (memcmp(src, "actors/", 7) == 0 ||
            memcmp(src, "levels/", 7) == 0 ||
            memcmp(src, "textures/", 9) == 0);
}
#endif

GPUTexture *r_upload_texture_n64(const void *data, uint8_t fmt, uint8_t siz,
                                 uint32_t width, uint32_t height,
                                 const void *palette, uint8_t cms, uint8_t cmt,
                                 bool linear_filter) {
    if (!data || width == 0 || height == 0) return NULL;

    uint32_t bucket = tex_cache_hash(data, palette, fmt, siz, width, height, cms, cmt, linear_filter);
    for (GPUTexture *c = s_tex_cache[bucket]; c != NULL; c = c->cache_next) {
        if (c->key_data == data && c->key_pal == palette &&
            c->key_fmt == fmt && c->key_siz == siz &&
            c->width == width && c->height == height &&
            c->cms == cms && c->cmt == cmt &&
            c->linear_filter == linear_filter) {
            c->ref_count++;
            return c;
        }
    }

    const uint8_t *src = (const uint8_t *)data;
    const uint8_t *pal = (const uint8_t *)palette;

#ifdef EXTERNAL_DATA
    if (is_external_tex_name(src)) {
        char vpath[512];
        snprintf(vpath, sizeof(vpath), "gfx/%s.png", (const char *)src);
        uint64_t fsize = 0;
        void *fbuf = fs_load_file_locked(vpath, &fsize);
        if (fbuf && fsize > 0) {
            int pw = 0, ph = 0, ch = 0;
            unsigned char *img = stbi_load_from_memory((const stbi_uc *)fbuf, (int)fsize, &pw, &ph, &ch, 4);
            free(fbuf);
            if (img && pw > 0 && ph > 0) {
                GPUTexture *tex = (GPUTexture *)calloc(1, sizeof(GPUTexture));
                tex->width = width;
                tex->height = height;
                tex->cms = cms;
                tex->cmt = cmt;
                tex->linear_filter = linear_filter;
                tex->is_hd = ((uint32_t)pw > width || (uint32_t)ph > height);
                tex->ref_count = 1;
                tex->key_data = data;
                tex->key_pal = palette;
                tex->key_fmt = fmt;
                tex->key_siz = siz;
                tex->cache_bucket = bucket;
                tex->cache_next = s_tex_cache[bucket];
                s_tex_cache[bucket] = tex;
                create_d3d_texture_rgba8(tex, (uint32_t)pw, (uint32_t)ph, img);
                stbi_image_free(img);
                return tex;
            }
            if (img) stbi_image_free(img);
        } else if (fbuf) {
            free(fbuf);
        }
    }
#endif

    size_t texels = (size_t)width * (size_t)height;
    uint8_t *rgba = (uint8_t *)malloc(texels * 4);
    if (!rgba) return NULL;

    if (fmt == G_IM_FMT_RGBA && siz == G_IM_SIZ_16b) {
        for (size_t i = 0; i < texels; i++) {
            uint16_t col = (src[2 * i] << 8) | src[2 * i + 1];
            rgba[4 * i + 0] = SCALE_5_8((col >> 11) & 0x1f);
            rgba[4 * i + 1] = SCALE_5_8((col >> 6) & 0x1f);
            rgba[4 * i + 2] = SCALE_5_8((col >> 1) & 0x1f);
            rgba[4 * i + 3] = (col & 1) ? 255 : 0;
        }
    } else if (fmt == G_IM_FMT_RGBA && siz == G_IM_SIZ_32b) {
        memcpy(rgba, src, texels * 4);
    } else if (fmt == G_IM_FMT_IA && siz == G_IM_SIZ_4b) {
        for (size_t i = 0; i < texels; i++) {
            uint8_t nib = (i & 1) ? (src[i / 2] & 0xf) : (src[i / 2] >> 4);
            uint8_t v = SCALE_3_8(nib >> 1);
            rgba[4 * i + 0] = v; rgba[4 * i + 1] = v; rgba[4 * i + 2] = v;
            rgba[4 * i + 3] = (nib & 1) ? 255 : 0;
        }
    } else if (fmt == G_IM_FMT_IA && siz == G_IM_SIZ_8b) {
        for (size_t i = 0; i < texels; i++) {
            uint8_t v = SCALE_4_8(src[i] >> 4);
            rgba[4 * i + 0] = v; rgba[4 * i + 1] = v; rgba[4 * i + 2] = v;
            rgba[4 * i + 3] = SCALE_4_8(src[i] & 0xf);
        }
    } else if (fmt == G_IM_FMT_IA && siz == G_IM_SIZ_16b) {
        for (size_t i = 0; i < texels; i++) {
            uint8_t v = src[2 * i];
            rgba[4 * i + 0] = v; rgba[4 * i + 1] = v; rgba[4 * i + 2] = v;
            rgba[4 * i + 3] = src[2 * i + 1];
        }
    } else if (fmt == G_IM_FMT_I && siz == G_IM_SIZ_4b) {
        for (size_t i = 0; i < texels; i++) {
            uint8_t v = SCALE_4_8((i & 1) ? (src[i / 2] & 0xf) : (src[i / 2] >> 4));
            rgba[4 * i + 0] = v; rgba[4 * i + 1] = v; rgba[4 * i + 2] = v; rgba[4 * i + 3] = v;
        }
    } else if (fmt == G_IM_FMT_I && siz == G_IM_SIZ_8b) {
        for (size_t i = 0; i < texels; i++) {
            uint8_t v = src[i];
            rgba[4 * i + 0] = v; rgba[4 * i + 1] = v; rgba[4 * i + 2] = v; rgba[4 * i + 3] = v;
        }
    } else if (fmt == G_IM_FMT_CI && siz == G_IM_SIZ_4b) {
        for (size_t i = 0; i < texels; i++) {
            uint8_t idx = (i & 1) ? (src[i / 2] & 0xf) : (src[i / 2] >> 4);
            uint16_t col = pal ? ((pal[idx * 2] << 8) | pal[idx * 2 + 1]) : 0xffff;
            rgba[4 * i + 0] = SCALE_5_8((col >> 11) & 0x1f);
            rgba[4 * i + 1] = SCALE_5_8((col >> 6) & 0x1f);
            rgba[4 * i + 2] = SCALE_5_8((col >> 1) & 0x1f);
            rgba[4 * i + 3] = (col & 1) ? 255 : 0;
        }
    } else if (fmt == G_IM_FMT_CI && siz == G_IM_SIZ_8b) {
        for (size_t i = 0; i < texels; i++) {
            uint8_t idx = src[i];
            uint16_t col = pal ? ((pal[idx * 2] << 8) | pal[idx * 2 + 1]) : 0xffff;
            rgba[4 * i + 0] = SCALE_5_8((col >> 11) & 0x1f);
            rgba[4 * i + 1] = SCALE_5_8((col >> 6) & 0x1f);
            rgba[4 * i + 2] = SCALE_5_8((col >> 1) & 0x1f);
            rgba[4 * i + 3] = (col & 1) ? 255 : 0;
        }
    } else {
        memset(rgba, 255, texels * 4);
    }

    GPUTexture *tex = (GPUTexture *)calloc(1, sizeof(GPUTexture));
    tex->width = width;
    tex->height = height;
    tex->cms = cms;
    tex->cmt = cmt;
    tex->linear_filter = linear_filter;
    tex->ref_count = 1;
    tex->key_data = data;
    tex->key_pal = palette;
    tex->key_fmt = fmt;
    tex->key_siz = siz;
    tex->cache_bucket = bucket;
    tex->cache_next = s_tex_cache[bucket];
    s_tex_cache[bucket] = tex;
    create_d3d_texture_rgba8(tex, width, height, rgba);
    free(rgba);
    return tex;
}

void r_free_texture(GPUTexture *tex) {
    if (!tex) return;
    if (s_dyn_batch.count > 0 && s_dyn_batch.tex == tex) {
        r_flush_batch();
    }
    if (tex->ref_count > 1) {
        tex->ref_count--;
        return;
    }
    GPUTexture **pp = &s_tex_cache[tex->cache_bucket];
    while (*pp) {
        if (*pp == tex) {
            *pp = tex->cache_next;
            break;
        }
        pp = &(*pp)->cache_next;
    }
    if (tex->srv) {
        if (d3d.bound_srv == tex->srv) {
            ID3D11ShaderResourceView *null_srv = NULL;
            ID3D11DeviceContext_PSSetShaderResources(d3d.ctx, 0, 1, &null_srv);
            d3d.bound_srv = NULL;
        }
        if (d3d.bound_srv1 == tex->srv) {
            ID3D11ShaderResourceView *null_srv = NULL;
            ID3D11DeviceContext_PSSetShaderResources(d3d.ctx, 1, 1, &null_srv);
            d3d.bound_srv1 = NULL;
        }
        ID3D11ShaderResourceView_Release(tex->srv);
    }
    if (tex->d3d_tex) ID3D11Texture2D_Release(tex->d3d_tex);
    free(tex);
}

#ifdef EXTERNAL_DATA
typedef struct {
    const void *data;
    const void *pal;
    uint8_t fmt;
    uint8_t siz;
    uint8_t cms;
    uint8_t cmt;
    uint32_t width;
    uint32_t height;
    bool linear_filter;
    uint32_t bucket;
    void *file_buf;
    uint64_t file_size;
    unsigned char *rgba;
    int pw;
    int ph;
    uint8_t priority;
    volatile int state;
} PngDecodeJob;

typedef struct {
    PngDecodeJob *jobs;
    uint32_t count;
    volatile uint32_t next_idx;
} PngDecodePool;

static void *png_decode_worker(void *arg) {
    PngDecodePool *pool = (PngDecodePool *)arg;
    for (;;) {
        uint32_t idx = __sync_fetch_and_add(&pool->next_idx, 1u);
        if (idx >= pool->count) break;
        PngDecodeJob *j = &pool->jobs[idx];
        if (j->file_buf && j->file_size > 0) {
            int ch = 0;
            j->rgba = stbi_load_from_memory((const stbi_uc *)j->file_buf, (int)j->file_size,
                                            &j->pw, &j->ph, &ch, 4);
            free(j->file_buf);
            j->file_buf = NULL;
        }
    }
    return NULL;
}

static bool tex_cache_contains(uint32_t bucket, const void *data, const void *pal,
                               uint8_t fmt, uint8_t siz, uint32_t w, uint32_t h,
                               uint8_t cms, uint8_t cmt, bool linear) {
    for (GPUTexture *c = s_tex_cache[bucket]; c != NULL; c = c->cache_next) {
        if (c->key_data == data && c->key_pal == pal &&
            c->key_fmt == fmt && c->key_siz == siz &&
            c->width == w && c->height == h &&
            c->cms == cms && c->cmt == cmt &&
            c->linear_filter == linear) {
            return true;
        }
    }
    return false;
}

static void decode_and_upload_png_batch(PngDecodeJob *jobs, uint32_t count) {
    uint32_t valid_count = 0;
    for (uint32_t i = 0; i < count; i++) {
        char vpath[512];
        snprintf(vpath, sizeof(vpath), "gfx/%s.png", (const char *)jobs[i].data);
        jobs[i].file_buf = fs_load_file_locked(vpath, &jobs[i].file_size);
        if (jobs[i].file_buf && jobs[i].file_size > 0) {
            valid_count++;
        } else if (jobs[i].file_buf) {
            free(jobs[i].file_buf);
            jobs[i].file_buf = NULL;
        }
    }

    if (valid_count >= 2) {
        PngDecodePool pool = { jobs, count, 0u };
        uint32_t num_threads = valid_count < 4u ? valid_count : 4u;
        pthread_t threads[4];
        uint32_t spawned = 0;
        for (uint32_t t = 0; t < num_threads; t++) {
            if (pthread_create(&threads[t], NULL, png_decode_worker, &pool) == 0) spawned++;
            else break;
        }
        if (spawned == 0) png_decode_worker(&pool);
        else for (uint32_t t = 0; t < spawned; t++) pthread_join(threads[t], NULL);
    } else if (valid_count == 1) {
        PngDecodePool pool = { jobs, count, 0u };
        png_decode_worker(&pool);
    }

    for (uint32_t i = 0; i < count; i++) {
        PngDecodeJob *j = &jobs[i];
        if (!j->rgba || j->pw <= 0 || j->ph <= 0) {
            if (j->rgba) { stbi_image_free(j->rgba); j->rgba = NULL; }
            continue;
        }
        if (tex_cache_contains(j->bucket, j->data, j->pal, j->fmt, j->siz,
                               j->width, j->height, j->cms, j->cmt, j->linear_filter)) {
            stbi_image_free(j->rgba);
            j->rgba = NULL;
            continue;
        }
        GPUTexture *tex = (GPUTexture *)calloc(1, sizeof(GPUTexture));
        tex->width = j->width;
        tex->height = j->height;
        tex->cms = j->cms;
        tex->cmt = j->cmt;
        tex->linear_filter = j->linear_filter;
        tex->is_hd = ((uint32_t)j->pw > j->width || (uint32_t)j->ph > j->height);
        tex->ref_count = 1;
        tex->key_data = j->data;
        tex->key_pal = j->pal;
        tex->key_fmt = j->fmt;
        tex->key_siz = j->siz;
        tex->cache_bucket = j->bucket;
        tex->cache_next = s_tex_cache[j->bucket];
        s_tex_cache[j->bucket] = tex;
        create_d3d_texture_rgba8(tex, (uint32_t)j->pw, (uint32_t)j->ph, j->rgba);
        stbi_image_free(j->rgba);
        j->rgba = NULL;
    }
}

static void predecode_static_mesh_textures(const StaticMesh *mesh) {
    if (!mesh || mesh->submesh_count < 2) return;
    PngDecodeJob *jobs = (PngDecodeJob *)calloc(mesh->submesh_count, sizeof(PngDecodeJob));
    if (!jobs) return;
    uint32_t job_count = 0;

    for (uint32_t s = 0; s < mesh->submesh_count; s++) {
        const StaticMaterial *m = &mesh->submeshes[s].material;
        if (!m->tex_on || !m->tex_addr || m->tex_width == 0 || m->tex_height == 0) continue;
        if (!is_external_tex_name((const uint8_t *)m->tex_addr)) continue;
        bool linear = (m->other_mode_h & (3u << G_MDSFT_TEXTFILT)) != G_TF_POINT;
        uint32_t bucket = tex_cache_hash(m->tex_addr, m->pal_addr, m->tex_fmt, m->tex_siz,
                                         m->tex_width, m->tex_height, m->tex_cms, m->tex_cmt, linear);
        if (tex_cache_contains(bucket, m->tex_addr, m->pal_addr, m->tex_fmt, m->tex_siz,
                               m->tex_width, m->tex_height, m->tex_cms, m->tex_cmt, linear)) {
            continue;
        }
        bool dup = false;
        for (uint32_t k = 0; k < job_count; k++) {
            if (jobs[k].bucket == bucket && jobs[k].data == m->tex_addr && jobs[k].pal == m->pal_addr &&
                jobs[k].fmt == m->tex_fmt && jobs[k].siz == m->tex_siz &&
                jobs[k].width == m->tex_width && jobs[k].height == m->tex_height &&
                jobs[k].cms == m->tex_cms && jobs[k].cmt == m->tex_cmt &&
                jobs[k].linear_filter == linear) {
                dup = true; break;
            }
        }
        if (dup) continue;
        PngDecodeJob *j = &jobs[job_count++];
        j->data = m->tex_addr; j->pal = m->pal_addr;
        j->fmt = m->tex_fmt; j->siz = m->tex_siz;
        j->cms = m->tex_cms; j->cmt = m->tex_cmt;
        j->width = m->tex_width; j->height = m->tex_height;
        j->linear_filter = linear; j->bucket = bucket;
    }

    if (job_count >= 2) decode_and_upload_png_batch(jobs, job_count);
    free(jobs);
}

typedef struct {
    PngDecodeJob *jobs;
    uint32_t count;
    volatile uint32_t next_decode;
    uint32_t next_upload;
    volatile uint32_t ready_pending;
    volatile int stop;
    volatile int active;
    pthread_t threads[4];
    uint32_t thread_count;
} BgPrecacheState;

static BgPrecacheState s_bg_precache;

static uint8_t external_tex_priority(const char *name) {
    if (strncmp(name, "levels/intro/", 13) == 0 ||
        strncmp(name, "levels/menu/", 12) == 0 ||
        strncmp(name, "textures/title_screen_bg/", 25) == 0 ||
        strncmp(name, "textures/intro_raw/", 19) == 0 ||
        strncmp(name, "textures/segment2/", 18) == 0) {
        return 0;
    }
    if (strncmp(name, "actors/mario/", 13) == 0 ||
        strncmp(name, "actors/mario_cap/", 17) == 0 ||
        strncmp(name, "actors/star/", 12) == 0 ||
        strncmp(name, "actors/coin/", 12) == 0 ||
        strncmp(name, "levels/castle_grounds/", 22) == 0 ||
        strncmp(name, "textures/outside/", 17) == 0) {
        return 1;
    }
    return 2;
}

static int cmp_png_job_priority(const void *a, const void *b) {
    return (int)((const PngDecodeJob *)a)->priority - (int)((const PngDecodeJob *)b)->priority;
}

static void *bg_precache_worker(void *arg) {
    (void)arg;
    for (;;) {
        if (s_bg_precache.stop) break;
        while (!s_bg_precache.stop && __sync_fetch_and_add(&s_bg_precache.ready_pending, 0u) >= 24u) {
            SDL_Delay(2);
        }
        if (s_bg_precache.stop) break;

        uint32_t idx = __sync_fetch_and_add(&s_bg_precache.next_decode, 1u);
        if (idx >= s_bg_precache.count) break;

        PngDecodeJob *j = &s_bg_precache.jobs[idx];
        char vpath[512];
        snprintf(vpath, sizeof(vpath), "gfx/%s.png", (const char *)j->data);
        uint64_t fsize = 0;
        void *fbuf = fs_load_file_locked(vpath, &fsize);
        if (fbuf && fsize > 0) {
            int ch = 0;
            unsigned char *img = stbi_load_from_memory((const stbi_uc *)fbuf, (int)fsize,
                                                       &j->pw, &j->ph, &ch, 4);
            free(fbuf);
            if (img && j->pw > 0 && j->ph > 0) {
                j->rgba = img;
                __sync_fetch_and_add(&s_bg_precache.ready_pending, 1u);
                __sync_synchronize();
                j->state = 2;
                continue;
            }
            if (img) stbi_image_free(img);
        } else if (fbuf) {
            free(fbuf);
        }
        __sync_synchronize();
        j->state = 1;
    }
    return NULL;
}

static void bg_precache_finish(void) {
    for (uint32_t t = 0; t < s_bg_precache.thread_count; t++) {
        pthread_join(s_bg_precache.threads[t], NULL);
    }
    s_bg_precache.thread_count = 0;
    if (s_bg_precache.jobs) {
        for (uint32_t i = 0; i < s_bg_precache.count; i++) {
            if (s_bg_precache.jobs[i].rgba) {
                stbi_image_free(s_bg_precache.jobs[i].rgba);
                s_bg_precache.jobs[i].rgba = NULL;
            }
        }
        free(s_bg_precache.jobs);
        s_bg_precache.jobs = NULL;
    }
    s_bg_precache.count = 0;
    s_bg_precache.next_decode = 0;
    s_bg_precache.next_upload = 0;
    s_bg_precache.ready_pending = 0;
    s_bg_precache.active = 0;
}

static void bg_precache_shutdown(void) {
    if (!s_bg_precache.active && !s_bg_precache.jobs) return;
    s_bg_precache.stop = 1;
    __sync_synchronize();
    bg_precache_finish();
}

static void bg_precache_pump_uploads(void) {
    if (!s_bg_precache.active) return;

    Uint64 start_ticks = SDL_GetPerformanceCounter();
    double freq = (double)SDL_GetPerformanceFrequency();
    Uint64 max_ticks = (Uint64)(freq * 0.0015);
    uint32_t uploaded = 0;

    while (s_bg_precache.next_upload < s_bg_precache.count) {
        PngDecodeJob *j = &s_bg_precache.jobs[s_bg_precache.next_upload];
        int st = j->state;
        __sync_synchronize();
        if (st == 0) break;

        s_bg_precache.next_upload++;
        if (st == 2 && j->rgba && j->pw > 0 && j->ph > 0) {
            if (!tex_cache_contains(j->bucket, j->data, j->pal, j->fmt, j->siz,
                                    j->width, j->height, j->cms, j->cmt, j->linear_filter)) {
                GPUTexture *tex = (GPUTexture *)calloc(1, sizeof(GPUTexture));
                tex->width = j->width;
                tex->height = j->height;
                tex->cms = j->cms;
                tex->cmt = j->cmt;
                tex->linear_filter = j->linear_filter;
                tex->is_hd = ((uint32_t)j->pw > j->width || (uint32_t)j->ph > j->height);
                tex->ref_count = 1;
                tex->key_data = j->data;
                tex->key_pal = j->pal;
                tex->key_fmt = j->fmt;
                tex->key_siz = j->siz;
                tex->cache_bucket = j->bucket;
                tex->cache_next = s_tex_cache[j->bucket];
                s_tex_cache[j->bucket] = tex;
                create_d3d_texture_rgba8(tex, (uint32_t)j->pw, (uint32_t)j->ph, j->rgba);
                uploaded++;
            }
            stbi_image_free(j->rgba);
            j->rgba = NULL;
            j->state = 3;
            __sync_fetch_and_sub(&s_bg_precache.ready_pending, 1u);

            if (uploaded >= 4u || (SDL_GetPerformanceCounter() - start_ticks) >= max_ticks) {
                break;
            }
        }
    }

    if (s_bg_precache.next_upload >= s_bg_precache.count) {
        uint32_t total = s_bg_precache.count;
        bg_precache_finish();
        fprintf(stdout, "d3d11: background streaming precache finished (%u textures)\n", total);
        fflush(stdout);
    }
}
#endif

void r_precache_external_textures(void) {
#ifdef EXTERNAL_DATA
    if (s_bg_precache.active) return;

    uint32_t cap = 1024;
    PngDecodeJob *jobs = (PngDecodeJob *)calloc(cap, sizeof(PngDecodeJob));
    if (!jobs) return;
    uint32_t count = 0;

    for (uint32_t m_idx = 0; m_idx < gPrebakedMeshCount; m_idx++) {
        const StaticMesh *mesh = &gPrebakedMeshes[m_idx].mesh;
        for (uint32_t s = 0; s < mesh->submesh_count; s++) {
            const StaticMaterial *m = &mesh->submeshes[s].material;
            if (!m->tex_on || !m->tex_addr || m->tex_width == 0 || m->tex_height == 0) continue;
            if (!is_external_tex_name((const uint8_t *)m->tex_addr)) continue;
            bool linear = (m->other_mode_h & (3u << G_MDSFT_TEXTFILT)) != G_TF_POINT;
            uint32_t bucket = tex_cache_hash(m->tex_addr, m->pal_addr, m->tex_fmt, m->tex_siz,
                                             m->tex_width, m->tex_height, m->tex_cms, m->tex_cmt, linear);
            if (tex_cache_contains(bucket, m->tex_addr, m->pal_addr, m->tex_fmt, m->tex_siz,
                                   m->tex_width, m->tex_height, m->tex_cms, m->tex_cmt, linear)) {
                continue;
            }
            bool dup = false;
            for (uint32_t k = 0; k < count; k++) {
                if (jobs[k].bucket == bucket && jobs[k].data == m->tex_addr && jobs[k].pal == m->pal_addr &&
                    jobs[k].fmt == m->tex_fmt && jobs[k].siz == m->tex_siz &&
                    jobs[k].width == m->tex_width && jobs[k].height == m->tex_height &&
                    jobs[k].cms == m->tex_cms && jobs[k].cmt == m->tex_cmt &&
                    jobs[k].linear_filter == linear) {
                    dup = true; break;
                }
            }
            if (dup) continue;
            if (count >= cap) {
                cap *= 2;
                PngDecodeJob *grown = (PngDecodeJob *)realloc(jobs, cap * sizeof(PngDecodeJob));
                if (!grown) break;
                jobs = grown;
            }
            PngDecodeJob *j = &jobs[count++];
            memset(j, 0, sizeof(PngDecodeJob));
            j->data = m->tex_addr; j->pal = m->pal_addr;
            j->fmt = m->tex_fmt; j->siz = m->tex_siz;
            j->cms = m->tex_cms; j->cmt = m->tex_cmt;
            j->width = m->tex_width; j->height = m->tex_height;
            j->linear_filter = linear; j->bucket = bucket;
            j->priority = external_tex_priority((const char *)m->tex_addr);
        }
    }

    if (count == 0) { free(jobs); return; }
    qsort(jobs, count, sizeof(PngDecodeJob), cmp_png_job_priority);

    memset(&s_bg_precache, 0, sizeof(s_bg_precache));
    s_bg_precache.jobs = jobs;
    s_bg_precache.count = count;
    s_bg_precache.active = 1;

    uint32_t num_threads = count < 4u ? count : 4u;
    for (uint32_t t = 0; t < num_threads; t++) {
        if (pthread_create(&s_bg_precache.threads[t], NULL, bg_precache_worker, NULL) == 0) {
            s_bg_precache.thread_count++;
        } else {
            break;
        }
    }
    if (s_bg_precache.thread_count == 0) {
        bg_precache_finish();
        return;
    }
    fprintf(stdout, "d3d11: started async background precache (%u textures, %u worker threads)\n",
            count, s_bg_precache.thread_count);
    fflush(stdout);
#endif
}

/* ============================================================================
 * 8. Static Mesh Upload & Fast-Path Drawing
 * ============================================================================ */

GPUMesh *r_upload_static_mesh(const StaticMesh *mesh) {
    if (!mesh || mesh->vertex_count == 0 || mesh->index_count == 0) return NULL;

    RenderVertex *verts = (RenderVertex *)calloc(mesh->vertex_count, sizeof(RenderVertex));
    for (uint32_t s = 0; s < mesh->submesh_count; s++) {
        const StaticSubMesh *sm = &mesh->submeshes[s];
        bool lit = (sm->material.geometry_mode & G_LIGHTING) != 0;
        for (uint32_t i = 0; i < sm->index_count; i++) {
            uint32_t vi = mesh->indices[sm->index_offset + i];
            const StaticVertex *sv = &mesh->vertices[vi];
            RenderVertex *rv = &verts[vi];
            rv->pos[0] = (float)sv->pos[0];
            rv->pos[1] = (float)sv->pos[1];
            rv->pos[2] = (float)sv->pos[2];
            if (lit) {
                rv->color_or_normal[0] = (float)((int8_t)sv->cn[0]) * (1.0f / 127.0f);
                rv->color_or_normal[1] = (float)((int8_t)sv->cn[1]) * (1.0f / 127.0f);
                rv->color_or_normal[2] = (float)((int8_t)sv->cn[2]) * (1.0f / 127.0f);
                rv->color_or_normal[3] = (float)sv->cn[3] * (1.0f / 255.0f);
            } else {
                rv->color_or_normal[0] = (float)sv->cn[0] * (1.0f / 255.0f);
                rv->color_or_normal[1] = (float)sv->cn[1] * (1.0f / 255.0f);
                rv->color_or_normal[2] = (float)sv->cn[2] * (1.0f / 255.0f);
                rv->color_or_normal[3] = (float)sv->cn[3] * (1.0f / 255.0f);
            }
            rv->uv[0] = (float)((sv->tc[0] * sm->material.tex_scale_s) >> 16) * (1.0f / 32.0f) + 0.5f;
            rv->uv[1] = (float)((sv->tc[1] * sm->material.tex_scale_t) >> 16) * (1.0f / 32.0f) + 0.5f;
        }
    }

    GPUMesh *gpu = (GPUMesh *)calloc(1, sizeof(GPUMesh));

    D3D11_BUFFER_DESC vbd;
    memset(&vbd, 0, sizeof(vbd));
    vbd.ByteWidth = (UINT)(mesh->vertex_count * sizeof(RenderVertex));
    vbd.Usage = D3D11_USAGE_IMMUTABLE;
    vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA vdata = { verts, 0, 0 };
    ID3D11Device_CreateBuffer(d3d.device, &vbd, &vdata, &gpu->vb);
    free(verts);

    D3D11_BUFFER_DESC ibd;
    memset(&ibd, 0, sizeof(ibd));
    ibd.ByteWidth = (UINT)(mesh->index_count * sizeof(uint32_t));
    ibd.Usage = D3D11_USAGE_IMMUTABLE;
    ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
    D3D11_SUBRESOURCE_DATA idata = { mesh->indices, 0, 0 };
    ID3D11Device_CreateBuffer(d3d.device, &ibd, &idata, &gpu->ib);

    gpu->submesh_count = mesh->submesh_count;
    gpu->submeshes = (GPUSubMesh *)calloc(mesh->submesh_count, sizeof(GPUSubMesh));
#ifdef EXTERNAL_DATA
    predecode_static_mesh_textures(mesh);
#endif
    for (uint32_t s = 0; s < mesh->submesh_count; s++) {
        const StaticSubMesh *src = &mesh->submeshes[s];
        GPUSubMesh *dst = &gpu->submeshes[s];
        dst->index_offset = src->index_offset;
        dst->index_count  = src->index_count;
        dst->mat          = src->material;
        dst->shader_id    = material_to_shader_id(&src->material, false);
        if (src->material.tex_on && src->material.tex_addr) {
            bool linear = (src->material.other_mode_h & (3u << G_MDSFT_TEXTFILT)) != G_TF_POINT;
            dst->tex = r_upload_texture_n64(src->material.tex_addr, src->material.tex_fmt, src->material.tex_siz,
                                            src->material.tex_width, src->material.tex_height,
                                            src->material.pal_addr, src->material.tex_cms, src->material.tex_cmt, linear);
        }
        if (src->material.tex_on && src->material.tex1_addr) {
            bool linear = (src->material.other_mode_h & (3u << G_MDSFT_TEXTFILT)) != G_TF_POINT;
            dst->tex1 = r_upload_texture_n64(src->material.tex1_addr, src->material.tex1_fmt, src->material.tex1_siz,
                                             src->material.tex1_width, src->material.tex1_height,
                                             src->material.pal_addr, src->material.tex1_cms, src->material.tex1_cmt, linear);
        }
        precompute_mat_lights(&src->material, &dst->has_mat_lights,
                              dst->light_dirs, dst->light_cols, dst->ambient_col);
        for (int i = 0; i < 4; i++) {
            dst->env_col[i]  = src->material.env_color[i]  * (1.0f / 255.0f);
            dst->prim_col[i] = src->material.prim_color[i] * (1.0f / 255.0f);
            dst->fog_col[i]  = src->material.fog_color[i]  * (1.0f / 255.0f);
        }
        float tw = dst->tex ? (float)dst->tex->width  : (src->material.tex_width  ? (float)src->material.tex_width  : 1.0f);
        float th = dst->tex ? (float)dst->tex->height : (src->material.tex_height ? (float)src->material.tex_height : 1.0f);
        float tw1 = dst->tex1 ? (float)dst->tex1->width  : (src->material.tex1_width  ? (float)src->material.tex1_width  : tw);
        float th1 = dst->tex1 ? (float)dst->tex1->height : (src->material.tex1_height ? (float)src->material.tex1_height : th);
        if (src->material.geometry_mode & G_TEXTURE_GEN) {
            dst->tex_scale[0] = src->material.tex_scale_s * (1.0f / 32.0f);
            dst->tex_scale[1] = src->material.tex_scale_t * (1.0f / 32.0f);
        } else {
            dst->tex_scale[0] = (src->material.tex_scale_s * (1.0f / 65536.0f)) * tw;
            dst->tex_scale[1] = (src->material.tex_scale_t * (1.0f / 65536.0f)) * th;
        }
        dst->tex_size[0][0] = tw;  dst->tex_size[0][1] = th;
        dst->tex_size[1][0] = tw1; dst->tex_size[1][1] = th1;
    }

    return gpu;
}

void r_free_static_mesh(GPUMesh *mesh) {
    if (!mesh) return;
    for (uint32_t s = 0; s < mesh->submesh_count; s++) {
        r_free_texture(mesh->submeshes[s].tex);
        r_free_texture(mesh->submeshes[s].tex1);
    }
    free(mesh->submeshes);
    if (mesh->ib) {
        if (d3d.bound_ib == mesh->ib) d3d.bound_ib = NULL;
        ID3D11Buffer_Release(mesh->ib);
    }
    if (mesh->vb) {
        if (d3d.bound_vb == mesh->vb) d3d.bound_vb = NULL;
        ID3D11Buffer_Release(mesh->vb);
    }
    free(mesh);
}

static bool cc_uses_texel(uint32_t w0, uint32_t w1) {
    uint8_t a  = (w0 >> 20) & 0xf;
    uint8_t b  = (w1 >> 28) & 0xf;
    uint8_t c  = (w0 >> 15) & 0x1f;
    uint8_t d  = (w1 >> 15) & 0x7;
    uint8_t aa = (w0 >> 12) & 0x7;
    uint8_t ab = (w1 >> 12) & 0x7;
    uint8_t ac = (w0 >> 9)  & 0x7;
    uint8_t ad = (w1 >> 9)  & 0x7;
    return decode_cc_rgb(a) == D3D11_CC_TEXEL0 || decode_cc_rgb(a) == D3D11_CC_TEXEL0A ||
           decode_cc_rgb(b) == D3D11_CC_TEXEL0 || decode_cc_rgb(b) == D3D11_CC_TEXEL0A ||
           decode_cc_rgb(c) == D3D11_CC_TEXEL0 || decode_cc_rgb(c) == D3D11_CC_TEXEL0A ||
           decode_cc_rgb(d) == D3D11_CC_TEXEL0 || decode_cc_rgb(d) == D3D11_CC_TEXEL0A ||
           decode_cc_alpha(aa) == D3D11_CC_TEXEL0 ||
           decode_cc_alpha(ab) == D3D11_CC_TEXEL0 ||
           decode_cc_alpha(ac) == D3D11_CC_TEXEL0 ||
           decode_cc_alpha(ad) == D3D11_CC_TEXEL0;
}

void r_reset_mesh_inheritance(void) {
    d3d.has_inherited_cc = false;
    d3d.has_inherited_lights = false;
}

void r_apply_trailing_material_state(const StaticMaterial *mat) {
    if (!mat || !(mat->state_flags & SM64_MAT_HAS_STATE_FLAGS)) return;
    if (mat->state_flags & SM64_MAT_HAS_CC) {
        d3d.inherited_cc_w0 = mat->cc_w0;
        d3d.inherited_cc_w1 = mat->cc_w1;
        d3d.has_inherited_cc = true;
    }
    if (mat->state_flags & SM64_MAT_HAS_LIGHTS) {
        d3d.inherited_num_lights = mat->num_lights;
        memcpy(d3d.inherited_light_dirs, mat->light_dirs, sizeof(mat->light_dirs));
        memcpy(d3d.inherited_light_cols, mat->light_cols, sizeof(mat->light_cols));
        memcpy(d3d.inherited_ambient_col, mat->ambient_col, sizeof(mat->ambient_col));
        d3d.has_inherited_lights = true;
    }
}

static void draw_static_mesh_internal(GPUMesh *mesh, const float model[4][4],
                                      bool is_2d_state, bool z_buffer, uint8_t layer,
                                      uint8_t flags, const float env_override[4]) {
    if (!mesh) return;
    if (s_dyn_batch.count > 0) {
        r_flush_batch();
    }
    uint64_t t_mesh0 = perf_now_ticks();
    g_perf_cur.draw_static_meshes++;

    if (d3d.bound_vb != mesh->vb) {
        UINT stride = (UINT)sizeof(RenderVertex);
        UINT offset = 0;
        ID3D11DeviceContext_IASetVertexBuffers(d3d.ctx, 0, 1, &mesh->vb, &stride, &offset);
        d3d.bound_vb = mesh->vb;
        g_perf_cur.vao_binds++;
    }
    if (d3d.bound_ib != mesh->ib) {
        ID3D11DeviceContext_IASetIndexBuffer(d3d.ctx, mesh->ib, DXGI_FORMAT_R32_UINT, 0);
        d3d.bound_ib = mesh->ib;
    }

    static const uint32_t k_default_cc_w0 = (0xF6u << 24) | (0xFu << 20) | (31u << 15) | (7u << 12) | (7u << 9);
    static const uint32_t k_default_cc_w1 = (0xFu << 28) | (4u << 15) | (7u << 12) | (4u << 9);

    D3D11UniformState ubo;
    if (!model) {
        r_mat4_identity(ubo.mvp);
        r_mat4_identity(ubo.modelview);
    } else {
        r_mat4_mul(ubo.mvp, model, d3d.vp);
        r_mat4_mul(ubo.modelview, model, d3d.view);
    }
    ubo.fog_params[0] = 0.0f;
    ubo.fog_params[1] = 0.0f;
    ubo.tex_offset[2] = (float)d3d.height / 240.0f;
    ubo.tex_offset[3] = 0.0f;
    bool ubo_has_scene_lights = false;
    bool env_is_translucent = (env_override && env_override[3] < 0.999f);

    for (uint32_t s = 0; s < mesh->submesh_count; s++) {
        const GPUSubMesh *sm = &mesh->submeshes[s];
        const StaticMaterial *m = &sm->mat;
        StaticMaterial mat_tmp;
        bool mat_modified = false;

        if (!is_2d_state) {
            bool has_sf = (m->state_flags & SM64_MAT_HAS_STATE_FLAGS) != 0;
            bool need_default_mode_l = (m->other_mode_l & (Z_UPD | FORCE_BL | ALPHA_CVG_SEL | ZMODE_DEC)) == 0;
            if (has_sf || need_default_mode_l || !z_buffer || flags != 0 || env_is_translucent) {
                mat_tmp = sm->mat;
                m = &mat_tmp;
                if (has_sf) {
                    if (mat_tmp.state_flags & SM64_MAT_HAS_CC) {
                        d3d.inherited_cc_w0 = mat_tmp.cc_w0;
                        d3d.inherited_cc_w1 = mat_tmp.cc_w1;
                        d3d.has_inherited_cc = true;
                    } else if (d3d.has_inherited_cc &&
                               (sm->tex != NULL || !cc_uses_texel(d3d.inherited_cc_w0, d3d.inherited_cc_w1))) {
                        mat_tmp.cc_w0 = d3d.inherited_cc_w0;
                        mat_tmp.cc_w1 = d3d.inherited_cc_w1;
                        mat_modified = true;
                    } else {
                        mat_tmp.cc_w0 = k_default_cc_w0;
                        mat_tmp.cc_w1 = k_default_cc_w1;
                        mat_modified = true;
                    }

                    if (mat_tmp.state_flags & SM64_MAT_HAS_LIGHTS) {
                        d3d.inherited_num_lights = mat_tmp.num_lights;
                        memcpy(d3d.inherited_light_dirs, mat_tmp.light_dirs, sizeof(mat_tmp.light_dirs));
                        memcpy(d3d.inherited_light_cols, mat_tmp.light_cols, sizeof(mat_tmp.light_cols));
                        memcpy(d3d.inherited_ambient_col, mat_tmp.ambient_col, sizeof(mat_tmp.ambient_col));
                        d3d.has_inherited_lights = true;
                    } else if (d3d.has_inherited_lights) {
                        mat_tmp.num_lights = d3d.inherited_num_lights;
                        memcpy(mat_tmp.light_dirs, d3d.inherited_light_dirs, sizeof(mat_tmp.light_dirs));
                        memcpy(mat_tmp.light_cols, d3d.inherited_light_cols, sizeof(mat_tmp.light_cols));
                        memcpy(mat_tmp.ambient_col, d3d.inherited_ambient_col, sizeof(mat_tmp.ambient_col));
                    }
                }

                if (need_default_mode_l) {
                    if (layer <= 4) mat_tmp.other_mode_l |= ALPHA_CVG_SEL;
                    else            mat_tmp.other_mode_l |= FORCE_BL;
                    if (z_buffer) {
                        if (layer == 0 || layer == 1 || layer == 3 || layer == 4) mat_tmp.other_mode_l |= Z_UPD;
                        if (layer == 2 || layer == 6) mat_tmp.other_mode_l |= ZMODE_DEC;
                        if (layer == 4) mat_tmp.other_mode_l |= CVG_X_ALPHA;
                    }
                    mat_modified = true;
                }
                if (!z_buffer) {
                    mat_tmp.geometry_mode &= ~G_ZBUFFER;
                    mat_tmp.other_mode_l &= ~Z_UPD;
                    mat_modified = true;
                }
                if (flags & R_MESH_FLIP_CULL) {
                    uint32_t cull = mat_tmp.geometry_mode & G_CULL_BOTH;
                    if (cull == G_CULL_BACK) {
                        mat_tmp.geometry_mode = (mat_tmp.geometry_mode & ~G_CULL_BOTH) | G_CULL_FRONT;
                    } else if (cull == G_CULL_FRONT) {
                        mat_tmp.geometry_mode = (mat_tmp.geometry_mode & ~G_CULL_BOTH) | G_CULL_BACK;
                    }
                    mat_modified = true;
                }
                if (flags & R_MESH_NO_LIGHTING) {
                    mat_tmp.geometry_mode &= ~G_LIGHTING;
                    mat_modified = true;
                }
                if (env_is_translucent) {
                    mat_tmp.other_mode_l |= FORCE_BL;
                    mat_tmp.other_mode_l &= ~(G_BL_A_MEM << 18);
                    mat_tmp.other_mode_l &= ~Z_UPD;
                    mat_modified = true;
                }
            }
        } else if (env_is_translucent) {
            mat_tmp = sm->mat;
            m = &mat_tmp;
            mat_tmp.other_mode_l |= FORCE_BL;
            mat_tmp.other_mode_l &= ~(G_BL_A_MEM << 18);
            mat_modified = true;
        }

        if (!is_2d_state && (m->geometry_mode & G_CULL_BOTH) == G_CULL_BOTH) {
            continue;
        }

        apply_material_d3d_state(m, is_2d_state);
        bind_texture_with_sampler(sm->tex);
        if (sm->tex1) bind_texture1_with_sampler(sm->tex1);

        if (!(m->state_flags & SM64_MAT_HAS_STATE_FLAGS) || (m->state_flags & SM64_MAT_HAS_LIGHTS)) {
            if (sm->has_mat_lights) {
                memcpy(ubo.light_dirs, sm->light_dirs, sizeof(ubo.light_dirs));
                memcpy(ubo.light_cols, sm->light_cols, sizeof(ubo.light_cols));
                memcpy(ubo.ambient_col, sm->ambient_col, sizeof(ubo.ambient_col));
                ubo_has_scene_lights = false;
            } else if (!ubo_has_scene_lights) {
                memcpy(ubo.light_dirs, d3d.lights_dirs_4, sizeof(ubo.light_dirs));
                memcpy(ubo.light_cols, d3d.lights_cols_4, sizeof(ubo.light_cols));
                memcpy(ubo.ambient_col, d3d.lights_amb_4, sizeof(ubo.ambient_col));
                ubo_has_scene_lights = true;
            }
        } else {
            bool has_l = false;
            precompute_mat_lights(m, &has_l, ubo.light_dirs, ubo.light_cols, ubo.ambient_col);
            if (!has_l) {
                if (!ubo_has_scene_lights) {
                    memcpy(ubo.light_dirs, d3d.lights_dirs_4, sizeof(ubo.light_dirs));
                    memcpy(ubo.light_cols, d3d.lights_cols_4, sizeof(ubo.light_cols));
                    memcpy(ubo.ambient_col, d3d.lights_amb_4, sizeof(ubo.ambient_col));
                    ubo_has_scene_lights = true;
                }
            } else {
                ubo_has_scene_lights = false;
            }
        }

        if (env_override) memcpy(ubo.env_col, env_override, sizeof(ubo.env_col));
        else              memcpy(ubo.env_col, sm->env_col, sizeof(ubo.env_col));
        memcpy(ubo.prim_col, sm->prim_col, sizeof(ubo.prim_col));
        memcpy(ubo.fog_col, sm->fog_col, sizeof(ubo.fog_col));
        memcpy(ubo.tex_scale, sm->tex_scale, sizeof(ubo.tex_scale));
        memcpy(ubo.tex_size, sm->tex_size, sizeof(ubo.tex_size));
        ubo.tex_offset[0] = m->tex_ofs_s;
        ubo.tex_offset[1] = m->tex_ofs_t;

        uint32_t sid = (!is_2d_state && !mat_modified)
                       ? sm->shader_id
                       : ((!is_2d_state &&
                           m->cc_w0 == sm->mat.cc_w0 &&
                           m->cc_w1 == sm->mat.cc_w1 &&
                           m->geometry_mode == sm->mat.geometry_mode &&
                           m->other_mode_l == sm->mat.other_mode_l)
                          ? sm->shader_id
                          : material_to_shader_id(m, is_2d_state));
        sid = apply_filter_shader_opt(sid, sm->tex);
        d3d11_shaders_use(sid, &ubo);
        ID3D11DeviceContext_DrawIndexed(d3d.ctx, (UINT)sm->index_count, (UINT)sm->index_offset, 0);
        g_perf_cur.draw_static_submeshes++;
    }

    uint64_t dt_mesh = perf_now_ticks() - t_mesh0;
    if (is_2d_state) g_perf_ticks_gl_2d += dt_mesh;
    else             g_perf_ticks_gl_static += dt_mesh;
}

void r_draw_static_mesh(GPUMesh *mesh, const float model[4][4]) {
    draw_static_mesh_internal(mesh, model, false, true, 1, 0, NULL);
}

void r_draw_static_mesh_ex(GPUMesh *mesh, const float model[4][4],
                           bool z_buffer, uint8_t layer, uint8_t flags,
                           const float env_override[4]) {
    draw_static_mesh_internal(mesh, model, false, z_buffer, layer, flags, env_override);
}

void r_draw_static_mesh_2d(GPUMesh *mesh, const float model[4][4], const float env_override[4]) {
    draw_static_mesh_internal(mesh, model, true, false, 0, 0, env_override);
}

/* ============================================================================
 * 9. Dynamic Triangle & 2D Quad Batching (NO_OVERWRITE Ring VBO)
 * ============================================================================ */

static void draw_dyn_vertices(const RenderVertex *verts, size_t vert_count) {
    size_t need_bytes = vert_count * sizeof(RenderVertex);
    if (need_bytes > d3d.dyn_vb_cap_bytes) {
        size_t new_cap = d3d.dyn_vb_cap_bytes ? d3d.dyn_vb_cap_bytes : sizeof(RenderVertex);
        while (new_cap < need_bytes) new_cap *= 2;
        if (d3d.dyn_vb) {
            if (d3d.bound_vb == d3d.dyn_vb) d3d.bound_vb = NULL;
            ID3D11Buffer_Release(d3d.dyn_vb);
        }
        D3D11_BUFFER_DESC vbd;
        memset(&vbd, 0, sizeof(vbd));
        vbd.ByteWidth = (UINT)new_cap;
        vbd.Usage = D3D11_USAGE_DYNAMIC;
        vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        ID3D11Device_CreateBuffer(d3d.device, &vbd, NULL, &d3d.dyn_vb);
        d3d.dyn_vb_cap_bytes = new_cap;
        d3d.dyn_vb_cursor = 0;
        g_perf_cur.vbo_orphans++;
    }

    D3D11_MAP map_type = D3D11_MAP_WRITE_NO_OVERWRITE;
    if (d3d.dyn_vb_cursor + need_bytes > d3d.dyn_vb_cap_bytes) {
        map_type = D3D11_MAP_WRITE_DISCARD;
        d3d.dyn_vb_cursor = 0;
        g_perf_cur.vbo_orphans++;
    }

    D3D11_MAPPED_SUBRESOURCE mapped;
    if (SUCCEEDED(ID3D11DeviceContext_Map(d3d.ctx, (ID3D11Resource *)d3d.dyn_vb, 0, map_type, 0, &mapped))) {
        memcpy((uint8_t *)mapped.pData + d3d.dyn_vb_cursor, verts, need_bytes);
        ID3D11DeviceContext_Unmap(d3d.ctx, (ID3D11Resource *)d3d.dyn_vb, 0);
        g_perf_cur.vbo_uploads++;
    }

    if (d3d.bound_vb != d3d.dyn_vb) {
        UINT stride = (UINT)sizeof(RenderVertex);
        UINT offset = 0;
        ID3D11DeviceContext_IASetVertexBuffers(d3d.ctx, 0, 1, &d3d.dyn_vb, &stride, &offset);
        d3d.bound_vb = d3d.dyn_vb;
        g_perf_cur.vao_binds++;
    }

    UINT first_vert = (UINT)(d3d.dyn_vb_cursor / sizeof(RenderVertex));
    ID3D11DeviceContext_Draw(d3d.ctx, (UINT)vert_count, first_vert);
    d3d.dyn_vb_cursor += need_bytes;
}

void r_flush_batch(void) {
    if (s_dyn_batch.count == 0) return;
    uint64_t t0 = perf_now_ticks();
    if (!s_dyn_batch.is_2d && s_dyn_batch.cull_mode == G_CULL_BOTH) {
        s_dyn_batch.count = 0;
        return;
    }
    apply_d3d_state_flags(s_dyn_batch.z_test, s_dyn_batch.z_upd, s_dyn_batch.z_decal,
                          s_dyn_batch.use_alpha, s_dyn_batch.cull_mode);
    bind_texture_with_sampler(s_dyn_batch.tex);
    d3d11_shaders_use(s_dyn_batch.shader_id, &s_dyn_batch.ubo);
    draw_dyn_vertices(s_dyn_batch.verts, s_dyn_batch.count);
    uint64_t dt = perf_now_ticks() - t0;
    if (s_dyn_batch.is_2d) g_perf_ticks_gl_2d += dt;
    else                   g_perf_ticks_gl_dyn += dt;
    s_dyn_batch.count = 0;
}

void r_draw_dynamic_tris_tex(const RenderVertex *verts, size_t vert_count,
                             const StaticMaterial *mat, GPUTexture *tex,
                             const float model[4][4], bool is_2d) {
    if (!verts || vert_count == 0 || !mat) return;
    uint64_t t_dyn0 = perf_now_ticks();
    g_perf_cur.draw_dyn_calls++;
    g_perf_cur.draw_dyn_verts += (uint32_t)vert_count;

    bool z_test  = !is_2d && (mat->geometry_mode & G_ZBUFFER) != 0;
    bool z_upd   = !is_2d && (mat->other_mode_l & Z_UPD) != 0;
    bool z_decal = (mat->other_mode_l & ZMODE_DEC) == ZMODE_DEC;
    bool use_alpha = (mat->other_mode_l & (G_BL_A_MEM << 18)) == 0 &&
                     ((mat->other_mode_l & FORCE_BL) != 0 || !(mat->other_mode_l & ALPHA_CVG_SEL));
    uint32_t cull_mode = is_2d ? 0u : (mat->geometry_mode & G_CULL_BOTH);
    if (!is_2d && cull_mode == G_CULL_BOTH) return;

    D3D11UniformState ubo;
    float id_mat[4][4];
    if (!model) r_mat4_identity(id_mat);
    fill_uniform_state(&ubo, mat, model ? model : id_mat, tex, model == NULL);
    uint32_t shader_id = apply_filter_shader_opt(material_to_shader_id(mat, is_2d), tex);

    if (vert_count <= D3D11_BATCH_MAX_VERTS) {
        if (s_dyn_batch.count > 0 &&
            !s_dyn_batch.is_quad2d &&
            s_dyn_batch.is_2d == is_2d &&
            s_dyn_batch.shader_id == shader_id &&
            s_dyn_batch.tex == tex &&
            s_dyn_batch.z_test == z_test &&
            s_dyn_batch.z_upd == z_upd &&
            s_dyn_batch.z_decal == z_decal &&
            s_dyn_batch.use_alpha == use_alpha &&
            s_dyn_batch.cull_mode == cull_mode &&
            s_dyn_batch.count + vert_count <= D3D11_BATCH_MAX_VERTS &&
            memcmp(&s_dyn_batch.ubo, &ubo, sizeof(D3D11UniformState)) == 0) {
            memcpy(&s_dyn_batch.verts[s_dyn_batch.count], verts, vert_count * sizeof(RenderVertex));
            s_dyn_batch.count += (uint32_t)vert_count;
            uint64_t dt_dyn = perf_now_ticks() - t_dyn0;
            if (is_2d) g_perf_ticks_gl_2d += dt_dyn; else g_perf_ticks_gl_dyn += dt_dyn;
            return;
        }
        if (s_dyn_batch.count > 0) {
            uint64_t dt_pre = perf_now_ticks() - t_dyn0;
            if (is_2d) g_perf_ticks_gl_2d += dt_pre; else g_perf_ticks_gl_dyn += dt_pre;
            r_flush_batch();
            t_dyn0 = perf_now_ticks();
        }
        memcpy(s_dyn_batch.verts, verts, vert_count * sizeof(RenderVertex));
        s_dyn_batch.count = (uint32_t)vert_count;
        s_dyn_batch.shader_id = shader_id;
        s_dyn_batch.tex = tex;
        s_dyn_batch.ubo = ubo;
        s_dyn_batch.z_test = z_test;
        s_dyn_batch.z_upd = z_upd;
        s_dyn_batch.z_decal = z_decal;
        s_dyn_batch.use_alpha = use_alpha;
        s_dyn_batch.cull_mode = cull_mode;
        s_dyn_batch.is_2d = is_2d;
        s_dyn_batch.is_quad2d = false;
        uint64_t dt_dyn = perf_now_ticks() - t_dyn0;
        if (is_2d) g_perf_ticks_gl_2d += dt_dyn; else g_perf_ticks_gl_dyn += dt_dyn;
        return;
    }

    if (s_dyn_batch.count > 0) {
        uint64_t dt_pre = perf_now_ticks() - t_dyn0;
        if (is_2d) g_perf_ticks_gl_2d += dt_pre; else g_perf_ticks_gl_dyn += dt_pre;
        r_flush_batch();
        t_dyn0 = perf_now_ticks();
    }
    apply_d3d_state_flags(z_test, z_upd, z_decal, use_alpha, cull_mode);
    bind_texture_with_sampler(tex);
    d3d11_shaders_use(shader_id, &ubo);
    draw_dyn_vertices(verts, vert_count);
    uint64_t dt_dyn = perf_now_ticks() - t_dyn0;
    if (is_2d) g_perf_ticks_gl_2d += dt_dyn;
    else       g_perf_ticks_gl_dyn += dt_dyn;
}

void r_draw_dynamic_tris(const RenderVertex *verts, size_t vert_count,
                         const StaticMaterial *mat, const float model[4][4]) {
    r_draw_dynamic_tris_tex(verts, vert_count, mat, NULL, model, false);
}

void r_draw_quad_2d(float x, float y, float w, float h,
                    float u0, float v0, float u1, float v1,
                    GPUTexture *tex, const float color[4]) {
    uint64_t t_q0 = perf_now_ticks();
    g_perf_cur.draw_quad2d_calls++;
    float half_w = 120.0f * r_get_aspect_ratio();
    float x0 = (x - 160.0f) / half_w;
    float x1 = ((x + w) - 160.0f) / half_w;
    float y0 = 1.0f - (y / 120.0f);
    float y1 = 1.0f - ((y + h) / 120.0f);

    uint32_t shader_id = D3D11_OPT_ALPHA;
    float tw = 1.0f, th = 1.0f;
    if (tex) {
        shader_id |= (D3D11_CC_TEXEL0 << 0) | (D3D11_CC_0 << 3) | (D3D11_CC_SHADE << 6) | (D3D11_CC_0 << 9);
        shader_id |= (D3D11_CC_TEXEL0 << 12) | (D3D11_CC_0 << 15) | (D3D11_CC_SHADE << 18) | (D3D11_CC_0 << 21);
        shader_id = apply_filter_shader_opt(shader_id, tex);
        tw = (float)tex->width;
        th = (float)tex->height;
    } else {
        shader_id |= (D3D11_CC_SHADE << 9) | (D3D11_CC_SHADE << 21);
    }

    if (s_dyn_batch.count > 0 &&
        (!s_dyn_batch.is_quad2d ||
         s_dyn_batch.shader_id != shader_id ||
         s_dyn_batch.tex != tex ||
         s_dyn_batch.count + 6 > D3D11_BATCH_MAX_VERTS)) {
        g_perf_ticks_gl_2d += (perf_now_ticks() - t_q0);
        r_flush_batch();
        t_q0 = perf_now_ticks();
    }

    if (s_dyn_batch.count == 0) {
        static D3D11UniformState quad_ubo;
        static bool quad_init = false;
        if (!quad_init) {
            memset(&quad_ubo, 0, sizeof(quad_ubo));
            r_mat4_identity(quad_ubo.mvp);
            r_mat4_identity(quad_ubo.modelview);
            quad_ubo.light_cols[0][3] = 1.0f;
            quad_ubo.light_cols[1][3] = 1.0f;
            quad_ubo.ambient_col[3] = 1.0f;
            quad_init = true;
        }
        quad_ubo.tex_size[0][0] = tw; quad_ubo.tex_size[0][1] = th;
        quad_ubo.tex_size[1][0] = tw; quad_ubo.tex_size[1][1] = th;

        s_dyn_batch.shader_id = shader_id;
        s_dyn_batch.tex = tex;
        s_dyn_batch.ubo = quad_ubo;
        s_dyn_batch.z_test = false;
        s_dyn_batch.z_upd = false;
        s_dyn_batch.z_decal = false;
        s_dyn_batch.use_alpha = true;
        s_dyn_batch.cull_mode = 0;
        s_dyn_batch.is_2d = true;
        s_dyn_batch.is_quad2d = true;
    }

    RenderVertex *v = &s_dyn_batch.verts[s_dyn_batch.count];
    v[0] = (RenderVertex){{x0, y0, 0.0f}, {color[0], color[1], color[2], color[3]}, {u0, v0}};
    v[1] = (RenderVertex){{x0, y1, 0.0f}, {color[0], color[1], color[2], color[3]}, {u0, v1}};
    v[2] = (RenderVertex){{x1, y1, 0.0f}, {color[0], color[1], color[2], color[3]}, {u1, v1}};
    v[3] = (RenderVertex){{x0, y0, 0.0f}, {color[0], color[1], color[2], color[3]}, {u0, v0}};
    v[4] = (RenderVertex){{x1, y1, 0.0f}, {color[0], color[1], color[2], color[3]}, {u1, v1}};
    v[5] = (RenderVertex){{x1, y0, 0.0f}, {color[0], color[1], color[2], color[3]}, {u1, v0}};
    s_dyn_batch.count += 6;
    g_perf_ticks_gl_2d += (perf_now_ticks() - t_q0);
}

#endif /* RAPI_D3D11 */
