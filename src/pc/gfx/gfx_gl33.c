#ifdef RAPI_GL33

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _LANGUAGE_C
# define _LANGUAGE_C
#endif
#include <PR/gbi.h>

#include <SDL2/SDL.h>
#include <SDL2/SDL_opengl.h>
#include <SDL2/SDL_opengl_glext.h>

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
 * 1. OpenGL 3.3 Core Function Loader & Internal State Declarations
 * ============================================================================ */

#define GL33_PROC_LIST(X) \
    X(PFNGLCREATESHADERPROC, glCreateShader) \
    X(PFNGLSHADERSOURCEPROC, glShaderSource) \
    X(PFNGLCOMPILESHADERPROC, glCompileShader) \
    X(PFNGLGETSHADERIVPROC, glGetShaderiv) \
    X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog) \
    X(PFNGLDELETESHADERPROC, glDeleteShader) \
    X(PFNGLCREATEPROGRAMPROC, glCreateProgram) \
    X(PFNGLATTACHSHADERPROC, glAttachShader) \
    X(PFNGLLINKPROGRAMPROC, glLinkProgram) \
    X(PFNGLGETPROGRAMIVPROC, glGetProgramiv) \
    X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog) \
    X(PFNGLDELETEPROGRAMPROC, glDeleteProgram) \
    X(PFNGLUSEPROGRAMPROC, glUseProgram) \
    X(PFNGLGETUNIFORMBLOCKINDEXPROC, glGetUniformBlockIndex) \
    X(PFNGLUNIFORMBLOCKBINDINGPROC, glUniformBlockBinding) \
    X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation) \
    X(PFNGLUNIFORM1IPROC, glUniform1i) \
    X(PFNGLGENBUFFERSPROC, glGenBuffers) \
    X(PFNGLDELETEBUFFERSPROC, glDeleteBuffers) \
    X(PFNGLBINDBUFFERPROC, glBindBuffer) \
    X(PFNGLBUFFERDATAPROC, glBufferData) \
    X(PFNGLBUFFERSUBDATAPROC, glBufferSubData) \
    X(PFNGLBINDBUFFERBASEPROC, glBindBufferBase) \
    X(PFNGLBINDBUFFERRANGEPROC, glBindBufferRange) \
    X(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays) \
    X(PFNGLDELETEVERTEXARRAYSPROC, glDeleteVertexArrays) \
    X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray) \
    X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray) \
    X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer) \
    X(PFNGLACTIVETEXTUREPROC, glActiveTexture) \
    X(PFNGLGENERATEMIPMAPPROC, glGenerateMipmap) \
    X(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers) \
    X(PFNGLDELETEFRAMEBUFFERSPROC, glDeleteFramebuffers) \
    X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer) \
    X(PFNGLGENRENDERBUFFERSPROC, glGenRenderbuffers) \
    X(PFNGLDELETERENDERBUFFERSPROC, glDeleteRenderbuffers) \
    X(PFNGLBINDRENDERBUFFERPROC, glBindRenderbuffer) \
    X(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC, glRenderbufferStorageMultisample) \
    X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, glFramebufferRenderbuffer) \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, glCheckFramebufferStatus) \
    X(PFNGLBLITFRAMEBUFFERPROC, glBlitFramebuffer)

#define GL33_DEFINE(type, name) type pfn_##name = NULL;
GL33_PROC_LIST(GL33_DEFINE)
#undef GL33_DEFINE

/* Optional GL 3.2+ / 4.3+ / 4.4+ entry points for zero-stall streaming & FBO invalidation */
static PFNGLINVALIDATEFRAMEBUFFERPROC pfn_glInvalidateFramebuffer = NULL;
static PFNGLBUFFERSTORAGEPROC         pfn_glBufferStorage = NULL;
static PFNGLMAPBUFFERRANGEPROC        pfn_glMapBufferRange = NULL;
static PFNGLUNMAPBUFFERPROC           pfn_glUnmapBuffer = NULL;
static PFNGLFENCESYNCPROC             pfn_glFenceSync = NULL;
static PFNGLCLIENTWAITSYNCPROC        pfn_glClientWaitSync = NULL;
static PFNGLDELETESYNCPROC            pfn_glDeleteSync = NULL;

#ifndef GL_MAP_WRITE_BIT
# define GL_MAP_WRITE_BIT 0x0002
#endif
#ifndef GL_MAP_PERSISTENT_BIT
# define GL_MAP_PERSISTENT_BIT 0x0040
#endif
#ifndef GL_MAP_COHERENT_BIT
# define GL_MAP_COHERENT_BIT 0x0080
#endif
#ifndef GL_SYNC_GPU_COMMANDS_COMPLETE
# define GL_SYNC_GPU_COMMANDS_COMPLETE 0x9117
#endif
#ifndef GL_SYNC_FLUSH_COMMANDS_BIT
# define GL_SYNC_FLUSH_COMMANDS_BIT 0x00000001
#endif
#ifndef GL_TIMEOUT_EXPIRED
# define GL_TIMEOUT_EXPIRED 0x911B
#endif
#ifndef GL_ALREADY_SIGNALED
# define GL_ALREADY_SIGNALED 0x911A
#endif
#ifndef GL_BUFFER_STORAGE_FLAGS
# define GL_BUFFER_STORAGE_FLAGS 0x8220
#endif

#define glCreateShader            pfn_glCreateShader
#define glShaderSource            pfn_glShaderSource
#define glCompileShader           pfn_glCompileShader
#define glGetShaderiv             pfn_glGetShaderiv
#define glGetShaderInfoLog        pfn_glGetShaderInfoLog
#define glDeleteShader            pfn_glDeleteShader
#define glCreateProgram           pfn_glCreateProgram
#define glAttachShader            pfn_glAttachShader
#define glLinkProgram             pfn_glLinkProgram
#define glGetProgramiv            pfn_glGetProgramiv
#define glGetProgramInfoLog       pfn_glGetProgramInfoLog
#define glDeleteProgram           pfn_glDeleteProgram
#define glUseProgram              pfn_glUseProgram
#define glGetUniformBlockIndex    pfn_glGetUniformBlockIndex
#define glUniformBlockBinding     pfn_glUniformBlockBinding
#define glGetUniformLocation      pfn_glGetUniformLocation
#define glUniform1i               pfn_glUniform1i
#define glGenBuffers              pfn_glGenBuffers
#define glDeleteBuffers           pfn_glDeleteBuffers
#define glBindBuffer              pfn_glBindBuffer
#define glBufferData              pfn_glBufferData
#define glBufferSubData           pfn_glBufferSubData
#define glBindBufferBase          pfn_glBindBufferBase
#define glBindBufferRange         pfn_glBindBufferRange
#define glGenVertexArrays         pfn_glGenVertexArrays
#define glDeleteVertexArrays      pfn_glDeleteVertexArrays
#define glBindVertexArray         pfn_glBindVertexArray
#define glEnableVertexAttribArray pfn_glEnableVertexAttribArray
#define glVertexAttribPointer     pfn_glVertexAttribPointer
#ifdef glActiveTexture
# undef glActiveTexture
#endif
#define glActiveTexture           pfn_glActiveTexture
#define glGenerateMipmap          pfn_glGenerateMipmap
#define glGenFramebuffers         pfn_glGenFramebuffers
#define glDeleteFramebuffers      pfn_glDeleteFramebuffers
#define glBindFramebuffer         pfn_glBindFramebuffer
#define glGenRenderbuffers        pfn_glGenRenderbuffers
#define glDeleteRenderbuffers     pfn_glDeleteRenderbuffers
#define glBindRenderbuffer        pfn_glBindRenderbuffer
#define glRenderbufferStorageMultisample pfn_glRenderbufferStorageMultisample
#define glFramebufferRenderbuffer pfn_glFramebufferRenderbuffer
#define glCheckFramebufferStatus  pfn_glCheckFramebufferStatus
#define glBlitFramebuffer         pfn_glBlitFramebuffer

#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
# define GL_TEXTURE_MAX_ANISOTROPY_EXT     0x84FE
#endif
#ifndef GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT
# define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#endif

#define GL33_MAX_LIGHTS 2
#define GL33_MAX_VERTICES 68
#define GL33_INIT_VBO_VERTS 16384

#define GL33_OPT_ALPHA        (1u << 24)
#define GL33_OPT_FOG          (1u << 25)
#define GL33_OPT_TEXTURE_EDGE (1u << 26)
#define GL33_OPT_NOISE        (1u << 27)
#define GL33_OPT_LIGHTING     (1u << 28)
#define GL33_OPT_TEXGEN       (1u << 29)
#define GL33_OPT_THREE_POINT  (1u << 30)

enum {
    GL33_CC_0 = 0,
    GL33_CC_TEXEL0,
    GL33_CC_TEXEL1,
    GL33_CC_PRIM,
    GL33_CC_SHADE,
    GL33_CC_ENV,
    GL33_CC_TEXEL0A,
    GL33_CC_LOD
};

typedef struct {
    float mvp[4][4];
    float modelview[4][4];
    float light_dirs[GL33_MAX_LIGHTS][4];
    float light_cols[GL33_MAX_LIGHTS][4];
    float ambient_col[4];
    float env_col[4];
    float prim_col[4];
    float fog_col[4];
    float fog_params[2];
    float tex_scale[2];
    float tex_size[2][2];
    float tex_offset[4];
} GL33UniformState;

bool gl33_load_functions(void) {
#define GL33_LOAD(type, name) \
    pfn_##name = (type)SDL_GL_GetProcAddress(#name); \
    if (!pfn_##name) return false;
    GL33_PROC_LIST(GL33_LOAD)
#undef GL33_LOAD

    pfn_glInvalidateFramebuffer = (PFNGLINVALIDATEFRAMEBUFFERPROC)SDL_GL_GetProcAddress("glInvalidateFramebuffer");
    pfn_glBufferStorage         = (PFNGLBUFFERSTORAGEPROC)SDL_GL_GetProcAddress("glBufferStorage");
    pfn_glMapBufferRange        = (PFNGLMAPBUFFERRANGEPROC)SDL_GL_GetProcAddress("glMapBufferRange");
    pfn_glUnmapBuffer           = (PFNGLUNMAPBUFFERPROC)SDL_GL_GetProcAddress("glUnmapBuffer");
    pfn_glFenceSync             = (PFNGLFENCESYNCPROC)SDL_GL_GetProcAddress("glFenceSync");
    pfn_glClientWaitSync        = (PFNGLCLIENTWAITSYNCPROC)SDL_GL_GetProcAddress("glClientWaitSync");
    pfn_glDeleteSync            = (PFNGLDELETESYNCPROC)SDL_GL_GetProcAddress("glDeleteSync");
    return true;
}

/* ============================================================================
 * 2. GLSL 330 Core Shader Generator & UBO Manager
 * ============================================================================ */

#define MAX_SHADERS      256
#define SHADER_HASH_LEN  512
#define SHADER_HASH_MASK (SHADER_HASH_LEN - 1u)
#define UBO_RING_SLOTS   1024
#define GL33_RING_FRAMES 16u
#define GL33_RING_HALVES 2u

typedef struct {
    uint32_t shader_id;
    GLuint program;
    GLint loc_tex0;
    GLint loc_tex1;
} GL33ShaderEntry;

static GL33ShaderEntry shader_pool[MAX_SHADERS];
static size_t shader_pool_count = 0;
static uint16_t shader_hash[SHADER_HASH_LEN];
static GL33ShaderEntry *last_shader = NULL;
static GLuint current_program = 0;
static GLuint state_ubo = 0;
static size_t ubo_stride = 0;
static size_t ubo_cap_bytes = 0;
static size_t ubo_slice_bytes = 0;
static size_t ubo_slice_end = 0;
static size_t ubo_cursor = 0;
static uint8_t *ubo_mapped = NULL;
static GL33UniformState last_ubo;
static bool has_last_ubo = false;

static inline uint32_t shader_id_hash(uint32_t shader_id) {
    return ((shader_id * 0x9E3779B1u) >> 23) & SHADER_HASH_MASK;
}

static const char *cc_rgb_expr(uint8_t code) {
    switch (code) {
        case GL33_CC_TEXEL0:  return "tex0.rgb";
        case GL33_CC_TEXEL1:  return "tex1.rgb";
        case GL33_CC_PRIM:    return "u_PrimCol.rgb";
        case GL33_CC_SHADE:   return "v_Color.rgb";
        case GL33_CC_ENV:     return "u_EnvCol.rgb";
        case GL33_CC_TEXEL0A: return "vec3(tex0.a)";
        case GL33_CC_LOD:     return "vec3(lod_frac)";
        case GL33_CC_0:
        default:              return "vec3(0.0)";
    }
}

static const char *cc_alpha_expr(uint8_t code) {
    switch (code) {
        case GL33_CC_TEXEL0:  return "tex0.a";
        case GL33_CC_TEXEL1:  return "tex1.a";
        case GL33_CC_PRIM:    return "u_PrimCol.a";
        case GL33_CC_SHADE:   return "v_Color.a";
        case GL33_CC_ENV:     return "u_EnvCol.a";
        case GL33_CC_TEXEL0A: return "tex0.a";
        case GL33_CC_LOD:     return "lod_frac";
        case GL33_CC_0:
        default:              return "0.0";
    }
}

static bool cc_uses_tex(uint32_t shader_id, int tex_idx) {
    uint8_t target = (tex_idx == 0) ? GL33_CC_TEXEL0 : GL33_CC_TEXEL1;
    for (int i = 0; i < 8; i++) {
        uint8_t c = (shader_id >> (i * 3)) & 7;
        if (c == target) return true;
        if (tex_idx == 0 && c == GL33_CC_TEXEL0A) return true;
    }
    return false;
}

static GLuint compile_stage(GLenum type, const char *src) {
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(sh, sizeof(log), NULL, log);
        sys_fatal("GL33 shader compile error (%s):\n%s\nSource:\n%s",
                  type == GL_VERTEX_SHADER ? "VS" : "FS", log, src);
    }
    return sh;
}

static GL33ShaderEntry *create_shader(uint32_t shader_id) {
    if (shader_pool_count >= MAX_SHADERS) {
        sys_fatal("GL33 shader pool exhausted (%d)", MAX_SHADERS);
    }

    bool opt_alpha    = (shader_id & GL33_OPT_ALPHA) != 0;
    bool opt_fog      = (shader_id & GL33_OPT_FOG) != 0;
    bool opt_tex_edge = (shader_id & GL33_OPT_TEXTURE_EDGE) != 0;
    bool opt_noise    = (shader_id & GL33_OPT_NOISE) != 0;
    bool opt_lighting = (shader_id & GL33_OPT_LIGHTING) != 0;
    bool opt_texgen   = (shader_id & GL33_OPT_TEXGEN) != 0;
    bool opt_three_pt = (shader_id & GL33_OPT_THREE_POINT) != 0;
    bool use_tex0     = cc_uses_tex(shader_id, 0);
    bool use_tex1     = cc_uses_tex(shader_id, 1);
    bool use_lod      = false;
    for (int i = 0; i < 8; i++) {
        if (((shader_id >> (i * 3)) & 7) == GL33_CC_LOD) { use_lod = true; break; }
    }

    bool use_any_tex  = use_tex0 || use_tex1;
    bool uv_norm_in_vs = (!opt_three_pt && use_tex0 && !use_tex1 && !use_lod);

    char vs[4096];
    int vlen = 0;
    vlen += snprintf(vs + vlen, sizeof(vs) - vlen,
        "#version 330 core\n"
        "layout(location = 0) in vec3 a_Pos;\n"
        "layout(location = 1) in vec4 a_ColorOrNormal;\n"
        "layout(location = 2) in vec2 a_UV;\n"
        "layout(std140) uniform StateBlock {\n"
        "    mat4 u_MVP;\n"
        "    mat4 u_ModelView;\n"
        "    vec4 u_LightDirs[2];\n"
        "    vec4 u_LightCols[2];\n"
        "    vec4 u_AmbientCol;\n"
        "    vec4 u_EnvCol;\n"
        "    vec4 u_PrimCol;\n"
        "    vec4 u_FogCol;\n"
        "    vec2 u_FogParams;\n"
        "    vec2 u_TexScale;\n"
        "    vec4 u_TexSize;\n"
        "    vec4 u_TexOffset;\n"
        "};\n"
        "out vec4 v_Color;\n");
    if (use_any_tex) {
        vlen += snprintf(vs + vlen, sizeof(vs) - vlen, "out vec2 v_UV;\n");
    }
    if (opt_fog) {
        vlen += snprintf(vs + vlen, sizeof(vs) - vlen, "out float v_Fog;\n");
    }
    vlen += snprintf(vs + vlen, sizeof(vs) - vlen,
        "void main() {\n"
        "    vec4 clip = u_MVP * vec4(a_Pos, 1.0);\n"
        "    gl_Position = clip;\n");

    if (opt_lighting) {
        vlen += snprintf(vs + vlen, sizeof(vs) - vlen,
            "    vec3 nrm = normalize(mat3(u_ModelView) * a_ColorOrNormal.xyz);\n"
            "    vec3 lit = u_AmbientCol.rgb;\n"
            "    for (int i = 0; i < 2; i++) {\n"
            "        float d = max(dot(nrm, u_LightDirs[i].xyz), 0.0);\n"
            "        lit += d * u_LightCols[i].rgb;\n"
            "    }\n"
            "    v_Color = vec4(clamp(lit, 0.0, 1.0), a_ColorOrNormal.a);\n");
        if (use_any_tex) {
            if (opt_texgen) {
                vlen += snprintf(vs + vlen, sizeof(vs) - vlen,
                    uv_norm_in_vs
                        ? "    v_UV = (((nrm.xy + 1.0) * 0.25) * u_TexScale - u_TexOffset.xy + vec2(0.5)) / max(u_TexSize.xy, vec2(1.0));\n"
                        : "    v_UV = ((nrm.xy + 1.0) * 0.25) * u_TexScale - u_TexOffset.xy + vec2(0.5);\n");
            } else {
                vlen += snprintf(vs + vlen, sizeof(vs) - vlen,
                    uv_norm_in_vs
                        ? "    v_UV = a_UV / max(u_TexSize.xy, vec2(1.0));\n"
                        : "    v_UV = a_UV;\n");
            }
        }
    } else {
        vlen += snprintf(vs + vlen, sizeof(vs) - vlen,
            "    v_Color = a_ColorOrNormal;\n");
        if (use_any_tex) {
            vlen += snprintf(vs + vlen, sizeof(vs) - vlen,
                uv_norm_in_vs
                    ? "    v_UV = a_UV / max(u_TexSize.xy, vec2(1.0));\n"
                    : "    v_UV = a_UV;\n");
        }
    }

    if (opt_fog) {
        vlen += snprintf(vs + vlen, sizeof(vs) - vlen,
            "    float w = max(clip.w, 0.0001);\n"
            "    float fz = (clip.z / w) * u_FogParams.x + u_FogParams.y;\n"
            "    v_Fog = clamp(fz / 255.0, 0.0, 1.0);\n");
    }
    snprintf(vs + vlen, sizeof(vs) - vlen, "}\n");

    uint8_t c_rgb[4], c_a[4];
    for (int i = 0; i < 4; i++) {
        c_rgb[i] = (shader_id >> (i * 3)) & 7;
        c_a[i]   = (shader_id >> (12 + i * 3)) & 7;
    }

    char fs[4096];
    int flen = 0;
    flen += snprintf(fs + flen, sizeof(fs) - flen,
        "#version 330 core\n"
        "in vec4 v_Color;\n");
    if (use_any_tex) {
        flen += snprintf(fs + flen, sizeof(fs) - flen, "in vec2 v_UV;\n");
    }
    if (opt_fog) {
        flen += snprintf(fs + flen, sizeof(fs) - flen, "in float v_Fog;\n");
    }
    flen += snprintf(fs + flen, sizeof(fs) - flen,
        "layout(std140) uniform StateBlock {\n"
        "    mat4 u_MVP;\n"
        "    mat4 u_ModelView;\n"
        "    vec4 u_LightDirs[2];\n"
        "    vec4 u_LightCols[2];\n"
        "    vec4 u_AmbientCol;\n"
        "    vec4 u_EnvCol;\n"
        "    vec4 u_PrimCol;\n"
        "    vec4 u_FogCol;\n"
        "    vec2 u_FogParams;\n"
        "    vec2 u_TexScale;\n"
        "    vec4 u_TexSize;\n"
        "    vec4 u_TexOffset;\n"
        "};\n"
        "uniform sampler2D u_Tex0;\n"
        "uniform sampler2D u_Tex1;\n"
        "out vec4 FragColor;\n");

    if (opt_three_pt && use_any_tex) {
        flen += snprintf(fs + flen, sizeof(fs) - flen,
            "vec4 tex2D3PointFilter(sampler2D tex, vec2 uvTexels, vec2 texSize) {\n"
            "    vec2 ts = max(texSize, vec2(1.0));\n"
            "    vec2 offset = fract(uvTexels - vec2(0.5));\n"
            "    offset -= step(1.0, offset.x + offset.y);\n"
            "    vec4 c0 = textureLod(tex, (uvTexels - offset) / ts, 0.0);\n"
            "    vec4 c1 = textureLod(tex, (uvTexels - vec2(offset.x - sign(offset.x), offset.y)) / ts, 0.0);\n"
            "    vec4 c2 = textureLod(tex, (uvTexels - vec2(offset.x, offset.y - sign(offset.y))) / ts, 0.0);\n"
            "    return c0 + abs(offset.x) * (c1 - c0) + abs(offset.y) * (c2 - c0);\n"
            "}\n");
    }

    flen += snprintf(fs + flen, sizeof(fs) - flen,
        "void main() {\n");

    if (use_tex0) {
        flen += snprintf(fs + flen, sizeof(fs) - flen,
            opt_three_pt
                ? "    vec4 tex0 = tex2D3PointFilter(u_Tex0, v_UV, u_TexSize.xy);\n"
                : (uv_norm_in_vs
                    ? "    vec4 tex0 = textureLod(u_Tex0, v_UV, 0.0);\n"
                    : "    vec4 tex0 = textureLod(u_Tex0, v_UV / max(u_TexSize.xy, vec2(1.0)), 0.0);\n"));
    }
    if (use_tex1) {
        flen += snprintf(fs + flen, sizeof(fs) - flen,
            opt_three_pt
                ? "    vec4 tex1 = tex2D3PointFilter(u_Tex1, v_UV, u_TexSize.zw);\n"
                : "    vec4 tex1 = textureLod(u_Tex1, v_UV / max(u_TexSize.zw, vec2(1.0)), 0.0);\n");
    }
    if (use_lod) {
        flen += snprintf(fs + flen, sizeof(fs) - flen,
            "    vec2 lod_duv_dx = dFdx(v_UV) * u_TexOffset.z;\n"
            "    vec2 lod_duv_dy = dFdy(v_UV) * u_TexOffset.z;\n"
            "    float lod_dd = max(length(lod_duv_dx), length(lod_duv_dy));\n"
            "    float lod_frac = clamp(log2(max(lod_dd, 1.0)), 0.0, 1.0);\n");
    }

    flen += snprintf(fs + flen, sizeof(fs) - flen,
        "    vec3 rgb = (%s - %s) * %s + %s;\n",
        cc_rgb_expr(c_rgb[0]), cc_rgb_expr(c_rgb[1]), cc_rgb_expr(c_rgb[2]), cc_rgb_expr(c_rgb[3]));

    if (opt_alpha) {
        flen += snprintf(fs + flen, sizeof(fs) - flen,
            "    float alpha = (%s - %s) * %s + %s;\n",
            cc_alpha_expr(c_a[0]), cc_alpha_expr(c_a[1]), cc_alpha_expr(c_a[2]), cc_alpha_expr(c_a[3]));
        if (opt_tex_edge) {
            flen += snprintf(fs + flen, sizeof(fs) - flen,
                "    if (alpha < 0.3) discard;\n");
        }
        if (opt_noise) {
            flen += snprintf(fs + flen, sizeof(fs) - flen,
                "    float rnd = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453);\n"
                "    alpha *= step(0.5, rnd + alpha - 0.5);\n");
        }
    } else {
        flen += snprintf(fs + flen, sizeof(fs) - flen,
            "    float alpha = 1.0;\n");
    }

    if (opt_fog) {
        flen += snprintf(fs + flen, sizeof(fs) - flen,
            "    rgb = mix(rgb, u_FogCol.rgb, v_Fog);\n");
    }

    snprintf(fs + flen, sizeof(fs) - flen,
        "    FragColor = vec4(rgb, alpha);\n"
        "}\n");

    GLuint vsh = compile_stage(GL_VERTEX_SHADER, vs);
    GLuint fsh = compile_stage(GL_FRAGMENT_SHADER, fs);
    GLuint prg = glCreateProgram();
    glAttachShader(prg, vsh);
    glAttachShader(prg, fsh);
    glLinkProgram(prg);
    glDeleteShader(vsh);
    glDeleteShader(fsh);

    GLint linked = 0;
    glGetProgramiv(prg, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[1024];
        glGetProgramInfoLog(prg, sizeof(log), NULL, log);
        sys_fatal("GL33 program link error:\n%s", log);
    }

    GLuint block_idx = glGetUniformBlockIndex(prg, "StateBlock");
    if (block_idx != GL_INVALID_INDEX) {
        glUniformBlockBinding(prg, block_idx, 0);
    }

    uint16_t idx = (uint16_t)(shader_pool_count++);
    GL33ShaderEntry *entry = &shader_pool[idx];
    entry->shader_id = shader_id;
    entry->program = prg;
    entry->loc_tex0 = glGetUniformLocation(prg, "u_Tex0");
    entry->loc_tex1 = glGetUniformLocation(prg, "u_Tex1");

    uint32_t slot = shader_id_hash(shader_id);
    while (shader_hash[slot] != 0xFFFFu) {
        slot = (slot + 1u) & SHADER_HASH_MASK;
    }
    shader_hash[slot] = idx;

    glUseProgram(prg);
    if (entry->loc_tex0 >= 0) glUniform1i(entry->loc_tex0, 0);
    if (entry->loc_tex1 >= 0) glUniform1i(entry->loc_tex1, 1);
    current_program = prg;
    last_shader = entry;

    return entry;
}

void gl33_shaders_init_ex(bool use_persistent) {
    if (state_ubo) return;
    GLint align = 256;
    glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &align);
    if (align < 1) align = 1;
    ubo_stride = ((sizeof(GL33UniformState) + (size_t)align - 1) / (size_t)align) * (size_t)align;
    ubo_slice_bytes = UBO_RING_SLOTS * ubo_stride;
    ubo_cursor = 0;
    ubo_mapped = NULL;
    has_last_ubo = false;

    glGenBuffers(1, &state_ubo);
    glBindBuffer(GL_UNIFORM_BUFFER, state_ubo);
    if (use_persistent && pfn_glBufferStorage && pfn_glMapBufferRange) {
        ubo_cap_bytes = ubo_slice_bytes * GL33_RING_FRAMES;
        GLbitfield flags = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
        pfn_glBufferStorage(GL_UNIFORM_BUFFER, (GLsizeiptr)ubo_cap_bytes, NULL, flags);
        ubo_mapped = (uint8_t *)pfn_glMapBufferRange(GL_UNIFORM_BUFFER, 0, (GLsizeiptr)ubo_cap_bytes, flags);
        ubo_slice_end = ubo_slice_bytes;
    }
    if (!ubo_mapped) {
        ubo_cap_bytes = ubo_slice_bytes;
        ubo_slice_end = ubo_cap_bytes;
        glBufferData(GL_UNIFORM_BUFFER, (GLsizeiptr)ubo_cap_bytes, NULL, GL_STREAM_DRAW);
    }
    glBindBufferRange(GL_UNIFORM_BUFFER, 0, state_ubo, 0, (GLsizeiptr)sizeof(GL33UniformState));

    memset(shader_hash, 0xFF, sizeof(shader_hash));
    last_shader = NULL;
    current_program = 0;
    shader_pool_count = 0;
}

void gl33_shaders_init(void) {
    gl33_shaders_init_ex(false);
}

static void gl33_shaders_begin_slice(uint32_t ring_idx) {
    if (ubo_mapped) {
        ubo_cursor = (size_t)ring_idx * ubo_slice_bytes;
        ubo_slice_end = ubo_cursor + ubo_slice_bytes;
    }
}

void gl33_shaders_shutdown(void) {
    for (size_t i = 0; i < shader_pool_count; i++) {
        glDeleteProgram(shader_pool[i].program);
    }
    shader_pool_count = 0;
    memset(shader_hash, 0xFF, sizeof(shader_hash));
    last_shader = NULL;
    if (state_ubo) {
        if (ubo_mapped && pfn_glUnmapBuffer) {
            glBindBuffer(GL_UNIFORM_BUFFER, state_ubo);
            pfn_glUnmapBuffer(GL_UNIFORM_BUFFER);
            ubo_mapped = NULL;
        }
        glDeleteBuffers(1, &state_ubo);
        state_ubo = 0;
    }
    current_program = 0;
    ubo_cursor = 0;
    has_last_ubo = false;
}

void gl33_shaders_use(uint32_t shader_id, const GL33UniformState *state, bool linear_filter) {
    (void)linear_filter;
    GL33ShaderEntry *found = NULL;
    if (last_shader && last_shader->shader_id == shader_id) {
        found = last_shader;
    } else {
        uint32_t slot = shader_id_hash(shader_id);
        while (shader_hash[slot] != 0xFFFFu) {
            GL33ShaderEntry *cand = &shader_pool[shader_hash[slot]];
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
        last_shader = found;
        if (current_program != found->program) {
            glUseProgram(found->program);
            current_program = found->program;
            g_perf_cur.shader_switches++;
        }
    }

    if (!has_last_ubo || memcmp(&last_ubo, state, sizeof(GL33UniformState)) != 0) {
        if (ubo_mapped) {
            if (ubo_cursor + ubo_stride > ubo_slice_end) {
                ubo_cursor = ubo_slice_end - ubo_slice_bytes;
                g_perf_cur.ubo_orphans++;
            }
            memcpy(ubo_mapped + ubo_cursor, state, sizeof(GL33UniformState));
            glBindBufferRange(GL_UNIFORM_BUFFER, 0, state_ubo, (GLintptr)ubo_cursor, (GLsizeiptr)sizeof(GL33UniformState));
            g_perf_cur.ubo_uploads++;
            ubo_cursor += ubo_stride;
        } else {
            if (ubo_cursor + ubo_stride > ubo_cap_bytes) {
                glBufferData(GL_UNIFORM_BUFFER, (GLsizeiptr)ubo_cap_bytes, NULL, GL_STREAM_DRAW);
                ubo_cursor = 0;
                g_perf_cur.ubo_orphans++;
            }
            glBufferSubData(GL_UNIFORM_BUFFER, (GLintptr)ubo_cursor, (GLsizeiptr)sizeof(GL33UniformState), state);
            glBindBufferRange(GL_UNIFORM_BUFFER, 0, state_ubo, (GLintptr)ubo_cursor, (GLsizeiptr)sizeof(GL33UniformState));
            g_perf_cur.ubo_uploads++;
            ubo_cursor += ubo_stride;
        }
        last_ubo = *state;
        has_last_ubo = true;
    }
}

/* ============================================================================
 * 3. OpenGL 3.3 Core Renderer Implementation (renderer_api)
 * ============================================================================ */

#define SCALE_5_8(VAL_) (((VAL_) * 0xFF) / 0x1F)
#define SCALE_4_8(VAL_) ((VAL_) * 0x11)
#define SCALE_3_8(VAL_) ((VAL_) * 0x24)

struct GPUTexture {
    GLuint gl_tex;
    uint32_t width;
    uint32_t height;
    uint8_t cms;
    uint8_t cmt;
    bool linear_filter;
    bool is_hd;
    GLenum cur_gl_min_filter;
    GLenum cur_gl_mag_filter;
    uint32_t applied_filter_gen;
    uint32_t ref_count;
    const void *key_data;
    const void *key_pal;
    uint8_t key_fmt;
    uint8_t key_siz;
    uint32_t cache_bucket;
    struct GPUTexture *cache_next;
};

#define GL33_TEX_CACHE_BUCKETS 4096u
static GPUTexture *s_tex_cache[GL33_TEX_CACHE_BUCKETS];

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
    return (uint32_t)(k & (GL33_TEX_CACHE_BUCKETS - 1u));
}

typedef struct {
    uint32_t index_offset;
    uint32_t index_count;
    uint32_t shader_id;
    StaticMaterial mat;
    GPUTexture *tex;
    GPUTexture *tex1;
    bool has_mat_lights;
    float light_dirs[GL33_MAX_LIGHTS][4];
    float light_cols[GL33_MAX_LIGHTS][4];
    float ambient_col[4];
    float env_col[4];
    float prim_col[4];
    float fog_col[4];
    float tex_scale[2];
    float tex_size[2][2];
} GPUSubMesh;

struct GPUMesh {
    GLuint vao;
    GLuint vbo;
    GLuint ebo;
    GPUSubMesh *submeshes;
    uint32_t submesh_count;
};

static struct {
    uint32_t width;
    uint32_t height;
    float view[4][4];
    float proj[4][4];
    float vp[4][4];
    RenderLights lights;
    float lights_dirs_4[GL33_MAX_LIGHTS][4];
    float lights_cols_4[GL33_MAX_LIGHTS][4];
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
    uint32_t filter_gen;
    uint32_t msaa_requested;
    int msaa_samples;
    int max_samples;
    GLuint msaa_fbo;
    GLuint msaa_color_rbo;
    GLuint msaa_depth_rbo;
    uint32_t msaa_width;
    uint32_t msaa_height;
    bool msaa_active_this_frame;
    GLint target_fbo;
    GLuint bound_fbo;
    bool multisample_on;
    bool state_valid;
    GLuint bound_vao;
    GLuint bound_array_buf;
    GLuint bound_tex0;
    bool cur_depth_test;
    bool cur_depth_mask;
    bool cur_poly_offset;
    bool cur_blend;
    uint32_t cur_cull_mode;
    bool cur_scissor_on;
    int cur_scissor_rect[4];
    uint32_t cur_viewport_w;
    uint32_t cur_viewport_h;
    bool has_clear_col;
    float cur_clear_col[4];
    bool has_anisotropy;
    float max_anisotropy;
    bool use_persistent_buffers;
    GLsync ring_fences[GL33_RING_HALVES];
    uint32_t ring_idx;
    GLuint dyn_vao;
    GLuint dyn_vbo;
    uint8_t *dyn_vbo_mapped;
    size_t dyn_vbo_cap_bytes;
    size_t dyn_vbo_slice_bytes;
    size_t dyn_vbo_slice_end;
    size_t dyn_vbo_cursor;
} r_state;

#define GL33_BATCH_MAX_VERTS 8192u
#define GL33_DYN_VERTS_PER_SLICE 16384u

static struct {
    RenderVertex verts[GL33_BATCH_MAX_VERTS];
    uint32_t count;
    uint32_t shader_id;
    GPUTexture *tex;
    GL33UniformState ubo;
    bool linear;
    bool z_test;
    bool z_upd;
    bool z_decal;
    bool use_alpha;
    uint32_t cull_mode;
    bool is_2d;
    bool is_quad2d;
} s_dyn_batch;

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

static GLenum wrap_mode_to_gl(uint8_t cm) {
    if (cm & G_TX_CLAMP) return GL_CLAMP_TO_EDGE;
    if (cm & G_TX_MIRROR) return GL_MIRRORED_REPEAT;
    return GL_REPEAT;
}

static uint8_t decode_cc_rgb(uint8_t val) {
    switch (val) {
        case G_CCMUX_COMBINED:
        case G_CCMUX_TEXEL0:       return GL33_CC_TEXEL0;
        case G_CCMUX_TEXEL1:       return GL33_CC_TEXEL1;
        case G_CCMUX_PRIMITIVE:    return GL33_CC_PRIM;
        case G_CCMUX_SHADE:        return GL33_CC_SHADE;
        case G_CCMUX_ENVIRONMENT:  return GL33_CC_ENV;
        case G_CCMUX_TEXEL0_ALPHA: return GL33_CC_TEXEL0A;
        case G_CCMUX_LOD_FRACTION: return GL33_CC_LOD;
        default:                   return GL33_CC_0;
    }
}

static uint8_t decode_cc_alpha(uint8_t val) {
    switch (val) {
        case G_ACMUX_COMBINED:
        case G_ACMUX_TEXEL0:       return GL33_CC_TEXEL0;
        case G_ACMUX_TEXEL1:       return GL33_CC_TEXEL1;
        case G_ACMUX_PRIMITIVE:    return GL33_CC_PRIM;
        case G_ACMUX_SHADE:        return GL33_CC_SHADE;
        case G_ACMUX_ENVIRONMENT:  return GL33_CC_ENV;
        default:                   return GL33_CC_0;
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
        id |= GL33_OPT_ALPHA;
    }
    if (!is_2d && (m->geometry_mode & G_FOG)) {
        id |= GL33_OPT_FOG;
    }
    if (opt_tex_edge) {
        id |= GL33_OPT_TEXTURE_EDGE;
    }
    if (!is_2d && (m->geometry_mode & G_LIGHTING)) {
        id |= GL33_OPT_LIGHTING;
        if (m->geometry_mode & G_TEXTURE_GEN) {
            id |= GL33_OPT_TEXGEN;
        }
    }
    return id;
}

static void apply_gl_state_flags(bool z_test, bool z_upd, bool z_decal,
                                 bool use_alpha, uint32_t cull_mode) {
    if (!r_state.state_valid) {
        if (z_test) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
        glDepthMask(z_upd ? GL_TRUE : GL_FALSE);
        if (z_decal) glEnable(GL_POLYGON_OFFSET_FILL); else glDisable(GL_POLYGON_OFFSET_FILL);
        if (use_alpha) glEnable(GL_BLEND); else glDisable(GL_BLEND);
        if (cull_mode) {
            glEnable(GL_CULL_FACE);
            glCullFace((cull_mode == G_CULL_FRONT) ? GL_FRONT :
                       (cull_mode == G_CULL_BACK) ? GL_BACK : GL_FRONT_AND_BACK);
        } else {
            glDisable(GL_CULL_FACE);
        }
        r_state.cur_depth_test = z_test;
        r_state.cur_depth_mask = z_upd;
        r_state.cur_poly_offset = z_decal;
        r_state.cur_blend = use_alpha;
        r_state.cur_cull_mode = cull_mode;
        r_state.state_valid = true;
        g_perf_cur.state_changes += 5;
        return;
    }

    if (r_state.cur_depth_test != z_test) {
        if (z_test) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
        r_state.cur_depth_test = z_test;
        g_perf_cur.state_changes++;
    }
    if (r_state.cur_depth_mask != z_upd) {
        glDepthMask(z_upd ? GL_TRUE : GL_FALSE);
        r_state.cur_depth_mask = z_upd;
        g_perf_cur.state_changes++;
    }
    if (r_state.cur_poly_offset != z_decal) {
        if (z_decal) glEnable(GL_POLYGON_OFFSET_FILL); else glDisable(GL_POLYGON_OFFSET_FILL);
        r_state.cur_poly_offset = z_decal;
        g_perf_cur.state_changes++;
    }
    if (r_state.cur_blend != use_alpha) {
        if (use_alpha) glEnable(GL_BLEND); else glDisable(GL_BLEND);
        r_state.cur_blend = use_alpha;
        g_perf_cur.state_changes++;
    }
    if (r_state.cur_cull_mode != cull_mode) {
        if (cull_mode) {
            if (r_state.cur_cull_mode == 0) glEnable(GL_CULL_FACE);
            glCullFace((cull_mode == G_CULL_FRONT) ? GL_FRONT :
                       (cull_mode == G_CULL_BACK) ? GL_BACK : GL_FRONT_AND_BACK);
        } else {
            glDisable(GL_CULL_FACE);
        }
        r_state.cur_cull_mode = cull_mode;
        g_perf_cur.state_changes++;
    }
}

static void apply_material_gl_state(const StaticMaterial *m, bool is_2d) {
    bool z_test  = !is_2d && (m->geometry_mode & G_ZBUFFER) != 0;
    bool z_upd   = !is_2d && (m->other_mode_l & Z_UPD) != 0;
    bool z_decal = (m->other_mode_l & ZMODE_DEC) == ZMODE_DEC;
    bool use_alpha = (m->other_mode_l & (G_BL_A_MEM << 18)) == 0 &&
                     ((m->other_mode_l & FORCE_BL) != 0 || !(m->other_mode_l & ALPHA_CVG_SEL));
    uint32_t cull_mode = is_2d ? 0u : (m->geometry_mode & G_CULL_BOTH);
    apply_gl_state_flags(z_test, z_upd, z_decal, use_alpha, cull_mode);
}

static void precompute_mat_lights(const StaticMaterial *m, bool *out_has,
                                  float out_dirs[GL33_MAX_LIGHTS][4],
                                  float out_cols[GL33_MAX_LIGHTS][4],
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
        out_dirs[i][0] = dx;
        out_dirs[i][1] = dy;
        out_dirs[i][2] = dz;
        out_dirs[i][3] = 0.0f;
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

static void fill_uniform_state_mats(GL33UniformState *ubo, const StaticMaterial *m,
                                    const float mvp[4][4], const float modelview[4][4],
                                    GPUTexture *tex) {
    memcpy(ubo->mvp, mvp, sizeof(ubo->mvp));
    memcpy(ubo->modelview, modelview, sizeof(ubo->modelview));

    bool has_mat_lights = false;
    precompute_mat_lights(m, &has_mat_lights, ubo->light_dirs, ubo->light_cols, ubo->ambient_col);

    if (!has_mat_lights) {
        memcpy(ubo->light_dirs, r_state.lights_dirs_4, sizeof(ubo->light_dirs));
        memcpy(ubo->light_cols, r_state.lights_cols_4, sizeof(ubo->light_cols));
        memcpy(ubo->ambient_col, r_state.lights_amb_4, sizeof(ubo->ambient_col));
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
    ubo->tex_size[0][0] = tw;
    ubo->tex_size[0][1] = th;
    ubo->tex_size[1][0] = tw;
    ubo->tex_size[1][1] = th;
    ubo->tex_offset[0] = m->tex_ofs_s;
    ubo->tex_offset[1] = m->tex_ofs_t;
    ubo->tex_offset[2] = 0.0f;
    ubo->tex_offset[3] = 0.0f;
}

static void fill_uniform_state(GL33UniformState *ubo, const StaticMaterial *m,
                               const float model[4][4], GPUTexture *tex, bool is_2d) {
    float mvp[4][4], mv[4][4];
    if (is_2d || !model) {
        r_mat4_identity(mvp);
        r_mat4_identity(mv);
    } else {
        r_mat4_mul(mvp, model, r_state.vp);
        r_mat4_mul(mv, model, r_state.view);
    }
    fill_uniform_state_mats(ubo, m, mvp, mv, tex);
}

static void destroy_msaa_fbo(void) {
    if (r_state.msaa_color_rbo) { glDeleteRenderbuffers(1, &r_state.msaa_color_rbo); r_state.msaa_color_rbo = 0; }
    if (r_state.msaa_depth_rbo) { glDeleteRenderbuffers(1, &r_state.msaa_depth_rbo); r_state.msaa_depth_rbo = 0; }
    if (r_state.msaa_fbo) { glDeleteFramebuffers(1, &r_state.msaa_fbo); r_state.msaa_fbo = 0; }
    r_state.msaa_width = 0;
    r_state.msaa_height = 0;
    r_state.msaa_samples = 0;
}

static bool ensure_msaa_fbo(uint32_t width, uint32_t height) {
    int want_samples = (int)r_state.msaa_requested;
    if (want_samples > r_state.max_samples) want_samples = r_state.max_samples;
    if (want_samples <= 1) {
        if (r_state.msaa_fbo) destroy_msaa_fbo();
        return false;
    }
    if (r_state.msaa_fbo && r_state.msaa_width == width && r_state.msaa_height == height &&
        r_state.msaa_samples == want_samples) {
        return true;
    }

    destroy_msaa_fbo();
    glGenFramebuffers(1, &r_state.msaa_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, r_state.msaa_fbo);
    r_state.bound_fbo = r_state.msaa_fbo;

    glGenRenderbuffers(1, &r_state.msaa_color_rbo);
    glBindRenderbuffer(GL_RENDERBUFFER, r_state.msaa_color_rbo);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, want_samples, GL_RGBA8, (GLsizei)width, (GLsizei)height);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, r_state.msaa_color_rbo);

    glGenRenderbuffers(1, &r_state.msaa_depth_rbo);
    glBindRenderbuffer(GL_RENDERBUFFER, r_state.msaa_depth_rbo);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, want_samples, GL_DEPTH_COMPONENT24, (GLsizei)width, (GLsizei)height);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, r_state.msaa_depth_rbo);

    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)r_state.target_fbo);
        r_state.bound_fbo = (GLuint)r_state.target_fbo;
        destroy_msaa_fbo();
        r_state.msaa_requested = 0;
        return false;
    }
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    r_state.msaa_width = width;
    r_state.msaa_height = height;
    r_state.msaa_samples = want_samples;
    return true;
}

void r_init(uint32_t width, uint32_t height) {
    if (!pfn_glCreateShader) {
        if (!gl33_load_functions()) {
            sys_fatal("Failed to load OpenGL 3.3 Core functions");
        }
    }

    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (major < 3 || (major == 3 && minor < 3)) {
        sys_fatal("OpenGL 3.3 Core is required. Reported: %d.%d", major, minor);
    }

    memset(&r_state, 0, sizeof(r_state));
    memset(&s_dyn_batch, 0, sizeof(s_dyn_batch));
    r_state.width = width;
    r_state.height = height ? height : 1;
    r_state.filter_mode = 2; // Original N64 3-point filtering by default
    r_state.filter_gen = 1;
    r_state.msaa_requested = 4;
    r_state.lights_cols_4[0][3] = 1.0f;
    r_state.lights_cols_4[1][3] = 1.0f;
    r_state.lights_amb_4[3] = 1.0f;
    glGetIntegerv(GL_MAX_SAMPLES, &r_state.max_samples);
    if (SDL_GL_ExtensionSupported("GL_EXT_texture_filter_anisotropic")) {
        r_state.has_anisotropy = true;
        glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &r_state.max_anisotropy);
        if (r_state.max_anisotropy > 8.0f) r_state.max_anisotropy = 8.0f;
    }
    if (pfn_glBufferStorage && pfn_glMapBufferRange && pfn_glUnmapBuffer &&
        pfn_glFenceSync && pfn_glClientWaitSync && pfn_glDeleteSync &&
        (major > 4 || (major == 4 && minor >= 4) || SDL_GL_ExtensionSupported("GL_ARB_buffer_storage"))) {
        r_state.use_persistent_buffers = true;
    }
    r_mat4_identity(r_state.view);
    r_mat4_identity(r_state.proj);
    r_mat4_identity(r_state.vp);

    glGenVertexArrays(1, &r_state.dyn_vao);
    glBindVertexArray(r_state.dyn_vao);
    glGenBuffers(1, &r_state.dyn_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, r_state.dyn_vbo);
    r_state.dyn_vbo_mapped = NULL;
    if (r_state.use_persistent_buffers) {
        r_state.dyn_vbo_slice_bytes = (size_t)GL33_DYN_VERTS_PER_SLICE * sizeof(RenderVertex);
        r_state.dyn_vbo_cap_bytes = r_state.dyn_vbo_slice_bytes * GL33_RING_FRAMES;
        GLbitfield flags = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
        pfn_glBufferStorage(GL_ARRAY_BUFFER, (GLsizeiptr)r_state.dyn_vbo_cap_bytes, NULL, flags);
        r_state.dyn_vbo_mapped = (uint8_t *)pfn_glMapBufferRange(GL_ARRAY_BUFFER, 0,
                                                                 (GLsizeiptr)r_state.dyn_vbo_cap_bytes, flags);
        r_state.dyn_vbo_cursor = 0;
        r_state.dyn_vbo_slice_end = r_state.dyn_vbo_slice_bytes;
    }
    if (!r_state.dyn_vbo_mapped) {
        r_state.use_persistent_buffers = false;
        r_state.dyn_vbo_cap_bytes = (size_t)GL33_INIT_VBO_VERTS * sizeof(RenderVertex);
        r_state.dyn_vbo_slice_bytes = r_state.dyn_vbo_cap_bytes;
        r_state.dyn_vbo_slice_end = r_state.dyn_vbo_cap_bytes;
        r_state.dyn_vbo_cursor = 0;
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)r_state.dyn_vbo_cap_bytes, NULL, GL_STREAM_DRAW);
    }

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(RenderVertex), (void *)offsetof(RenderVertex, pos));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(RenderVertex), (void *)offsetof(RenderVertex, color_or_normal));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(RenderVertex), (void *)offsetof(RenderVertex, uv));
    r_state.bound_vao = r_state.dyn_vao;
    r_state.bound_array_buf = r_state.dyn_vbo;

    glPolygonOffset(-2.0f, -2.0f);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glActiveTexture(GL_TEXTURE0);
    r_state.state_valid = false;

    gl33_shaders_init_ex(r_state.use_persistent_buffers);
    {
        char ver_buf[128];
        const char *ver = (const char *)glGetString(GL_VERSION);
        snprintf(ver_buf, sizeof(ver_buf), "%s [persist=%d invfb=%d]",
                 ver ? ver : "?", r_state.use_persistent_buffers ? 1 : 0,
                 pfn_glInvalidateFramebuffer ? 1 : 0);
        perf_profiler_set_gl_info((const char *)glGetString(GL_RENDERER), ver_buf);
    }
}

static void tex_cache_clear_all(void) {
    for (uint32_t b = 0; b < GL33_TEX_CACHE_BUCKETS; b++) {
        GPUTexture *cur = s_tex_cache[b];
        while (cur) {
            GPUTexture *next = cur->cache_next;
            if (cur->gl_tex) {
                if (r_state.bound_tex0 == cur->gl_tex) r_state.bound_tex0 = 0;
                glDeleteTextures(1, &cur->gl_tex);
            }
            free(cur);
            cur = next;
        }
        s_tex_cache[b] = NULL;
    }
}

#ifdef EXTERNAL_DATA
static void bg_precache_shutdown(void);
static void bg_precache_pump_uploads(void);
#endif

void r_shutdown(void) {
#ifdef EXTERNAL_DATA
    bg_precache_shutdown();
#endif
    s_dyn_batch.count = 0;
    for (uint32_t i = 0; i < GL33_RING_HALVES; i++) {
        if (r_state.ring_fences[i] && pfn_glDeleteSync) {
            pfn_glDeleteSync(r_state.ring_fences[i]);
            r_state.ring_fences[i] = NULL;
        }
    }
    tex_cache_clear_all();
    destroy_msaa_fbo();
    gl33_shaders_shutdown();
    if (r_state.dyn_vbo) {
        if (r_state.dyn_vbo_mapped && pfn_glUnmapBuffer) {
            glBindBuffer(GL_ARRAY_BUFFER, r_state.dyn_vbo);
            pfn_glUnmapBuffer(GL_ARRAY_BUFFER);
            r_state.dyn_vbo_mapped = NULL;
        }
        glDeleteBuffers(1, &r_state.dyn_vbo);
        r_state.dyn_vbo = 0;
    }
    if (r_state.dyn_vao) { glDeleteVertexArrays(1, &r_state.dyn_vao); r_state.dyn_vao = 0; }
}

void r_begin_frame_clear(uint32_t width, uint32_t height, float r, float g, float b, float a) {
    s_dyn_batch.count = 0;
    r_state.width = width;
    r_state.height = height ? height : 1;
    r_state.has_inherited_cc = false;
    r_state.has_inherited_lights = false;
    r_state.target_fbo = 0;

    if (r_state.use_persistent_buffers) {
        const uint32_t half_len = GL33_RING_FRAMES / GL33_RING_HALVES;
        if ((r_state.ring_idx % half_len) == 0u) {
            uint32_t half_idx = r_state.ring_idx / half_len;
            GLsync fence = r_state.ring_fences[half_idx];
            if (fence) {
                if (pfn_glClientWaitSync(fence, 0, 0) == GL_TIMEOUT_EXPIRED) {
                    pfn_glClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000ULL);
                }
                pfn_glDeleteSync(fence);
                r_state.ring_fences[half_idx] = NULL;
            }
        }
        gl33_shaders_begin_slice(r_state.ring_idx);
        r_state.dyn_vbo_cursor = (size_t)r_state.ring_idx * r_state.dyn_vbo_slice_bytes;
        r_state.dyn_vbo_slice_end = r_state.dyn_vbo_cursor + r_state.dyn_vbo_slice_bytes;
    }

    if (ensure_msaa_fbo(r_state.width, r_state.height)) {
        if (r_state.bound_fbo != r_state.msaa_fbo) {
            glBindFramebuffer(GL_FRAMEBUFFER, r_state.msaa_fbo);
            r_state.bound_fbo = r_state.msaa_fbo;
        }
        if (!r_state.multisample_on) {
            glEnable(GL_MULTISAMPLE);
            r_state.multisample_on = true;
        }
        r_state.msaa_active_this_frame = true;
    } else {
        if (r_state.bound_fbo != 0) {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            r_state.bound_fbo = 0;
        }
        if (r_state.multisample_on) {
            glDisable(GL_MULTISAMPLE);
            r_state.multisample_on = false;
        }
        r_state.msaa_active_this_frame = false;
    }

    if (r_state.cur_viewport_w != r_state.width || r_state.cur_viewport_h != r_state.height) {
        glViewport(0, 0, (GLsizei)r_state.width, (GLsizei)r_state.height);
        r_state.cur_viewport_w = r_state.width;
        r_state.cur_viewport_h = r_state.height;
    }
    if (r_state.cur_scissor_on) {
        glDisable(GL_SCISSOR_TEST);
        r_state.cur_scissor_on = false;
    }
    if (!r_state.state_valid || !r_state.cur_depth_mask) {
        glDepthMask(GL_TRUE);
        r_state.cur_depth_mask = true;
    }
    if (!r_state.has_clear_col ||
        r_state.cur_clear_col[0] != r || r_state.cur_clear_col[1] != g ||
        r_state.cur_clear_col[2] != b || r_state.cur_clear_col[3] != a) {
        glClearColor(r, g, b, a);
        r_state.cur_clear_col[0] = r;
        r_state.cur_clear_col[1] = g;
        r_state.cur_clear_col[2] = b;
        r_state.cur_clear_col[3] = a;
        r_state.has_clear_col = true;
    }
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void r_begin_frame(uint32_t width, uint32_t height) {
    r_begin_frame_clear(width, height, 0.0f, 0.0f, 0.0f, 1.0f);
}

void r_clear_color(float r, float g, float b, float a) {
    r_flush_batch();
    if (!r_state.has_clear_col ||
        r_state.cur_clear_col[0] != r || r_state.cur_clear_col[1] != g ||
        r_state.cur_clear_col[2] != b || r_state.cur_clear_col[3] != a) {
        glClearColor(r, g, b, a);
        r_state.cur_clear_col[0] = r;
        r_state.cur_clear_col[1] = g;
        r_state.cur_clear_col[2] = b;
        r_state.cur_clear_col[3] = a;
        r_state.has_clear_col = true;
    }
    glClear(GL_COLOR_BUFFER_BIT);
}

void r_resolve_msaa(void) {
    r_flush_batch();
    if (!r_state.msaa_active_this_frame || !r_state.msaa_fbo || r_state.msaa_samples <= 1) {
        return;
    }
    r_state.msaa_active_this_frame = false;
    if (r_state.cur_scissor_on) {
        glDisable(GL_SCISSOR_TEST);
        r_state.cur_scissor_on = false;
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, r_state.msaa_fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBlitFramebuffer(0, 0, (GLsizei)r_state.width, (GLsizei)r_state.height,
                      0, 0, (GLsizei)r_state.width, (GLsizei)r_state.height,
                      GL_COLOR_BUFFER_BIT, GL_NEAREST);
    if (pfn_glInvalidateFramebuffer) {
        static const GLenum k_attachments[2] = { GL_COLOR_ATTACHMENT0, GL_DEPTH_ATTACHMENT };
        pfn_glInvalidateFramebuffer(GL_READ_FRAMEBUFFER, 2, k_attachments);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    r_state.bound_fbo = 0;
    if (r_state.multisample_on) {
        glDisable(GL_MULTISAMPLE);
        r_state.multisample_on = false;
    }
}

void r_end_frame(void) {
    r_flush_batch();
    if (r_state.msaa_active_this_frame) {
        r_resolve_msaa();
    }
#ifdef EXTERNAL_DATA
    bg_precache_pump_uploads();
#endif
    if (r_state.use_persistent_buffers) {
        const uint32_t half_len = GL33_RING_FRAMES / GL33_RING_HALVES;
        if ((r_state.ring_idx % half_len) == (half_len - 1u)) {
            uint32_t half_idx = r_state.ring_idx / half_len;
            r_state.ring_fences[half_idx] = pfn_glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        }
        r_state.ring_idx = (r_state.ring_idx + 1u) & (GL33_RING_FRAMES - 1u);
    }
}

void r_set_camera(const float view[4][4], const float proj[4][4]) {
    memcpy(r_state.view, view, sizeof(r_state.view));
    memcpy(r_state.proj, proj, sizeof(r_state.proj));
    r_mat4_mul(r_state.vp, r_state.view, r_state.proj);
}

void r_set_lights(const RenderLights *lights) {
    if (!lights) return;
    r_state.lights = *lights;
    for (int i = 0; i < 2; i++) {
        r_state.lights_dirs_4[i][0] = lights->dirs[i][0];
        r_state.lights_dirs_4[i][1] = lights->dirs[i][1];
        r_state.lights_dirs_4[i][2] = lights->dirs[i][2];
        r_state.lights_dirs_4[i][3] = 0.0f;
        r_state.lights_cols_4[i][0] = lights->cols[i][0];
        r_state.lights_cols_4[i][1] = lights->cols[i][1];
        r_state.lights_cols_4[i][2] = lights->cols[i][2];
        r_state.lights_cols_4[i][3] = 1.0f;
    }
    r_state.lights_amb_4[0] = lights->ambient[0];
    r_state.lights_amb_4[1] = lights->ambient[1];
    r_state.lights_amb_4[2] = lights->ambient[2];
    r_state.lights_amb_4[3] = 1.0f;
}

void r_set_scissor(int x, int y, int w, int h) {
    int sx = x;
    int sy = (int)r_state.height - (y + h);
    int sw = w > 0 ? w : 0;
    int sh = h > 0 ? h : 0;
    bool need_enable = !r_state.cur_scissor_on;
    bool need_rect = (r_state.cur_scissor_rect[0] != sx || r_state.cur_scissor_rect[1] != sy ||
                      r_state.cur_scissor_rect[2] != sw || r_state.cur_scissor_rect[3] != sh);
    if (!need_enable && !need_rect) return;
    r_flush_batch();
    if (need_enable) {
        glEnable(GL_SCISSOR_TEST);
        r_state.cur_scissor_on = true;
    }
    if (need_rect) {
        glScissor(sx, sy, sw, sh);
        r_state.cur_scissor_rect[0] = sx;
        r_state.cur_scissor_rect[1] = sy;
        r_state.cur_scissor_rect[2] = sw;
        r_state.cur_scissor_rect[3] = sh;
    }
}

void r_set_scissor_2d(int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) {
        if (r_state.cur_scissor_on) {
            r_flush_batch();
            glDisable(GL_SCISSOR_TEST);
            r_state.cur_scissor_on = false;
        }
        return;
    }
    int sx = (x * (int)r_state.width) / 320;
    int sw = (((x + w) * (int)r_state.width) / 320) - sx;
    int sy_top = (y * (int)r_state.height) / 240;
    int sy_bot = (((y + h) * (int)r_state.height) / 240);
    r_set_scissor(sx, sy_top, sw, sy_bot - sy_top);
}

float r_get_aspect_ratio(void) {
    return (r_state.height > 0) ? ((float)r_state.width / (float)r_state.height) : (4.0f / 3.0f);
}

void r_set_filter_mode(uint32_t mode) {
    if (r_state.filter_mode != mode) {
        r_state.filter_mode = mode;
        r_state.filter_gen++;
        if (r_state.filter_gen == 0) r_state.filter_gen = 1;
    }
}

void r_set_msaa(uint32_t samples) {
    r_state.msaa_requested = samples;
}

static GLenum desired_gl_mag_filter(const GPUTexture *tex) {
    if (!tex || !tex->linear_filter) return GL_NEAREST;
    if (r_state.filter_mode == 1) return GL_LINEAR;
    if (r_state.filter_mode == 2 && tex->is_hd) return GL_LINEAR;
    return GL_NEAREST;
}

static GLenum desired_gl_min_filter(const GPUTexture *tex) {
    /* N64 textures have G_TX_NOLOD (single base level); mipmaps bleed interior eyes/edges into clamped borders. */
    return desired_gl_mag_filter(tex);
}

static void bind_texture_with_filter(GPUTexture *tex) {
    GLuint want_tex = tex ? tex->gl_tex : 0;
    if (r_state.bound_tex0 != want_tex) {
        glBindTexture(GL_TEXTURE_2D, want_tex);
        r_state.bound_tex0 = want_tex;
        g_perf_cur.tex_binds++;
    }
    if (tex && tex->applied_filter_gen != r_state.filter_gen) {
        GLenum want_min = desired_gl_min_filter(tex);
        GLenum want_mag = desired_gl_mag_filter(tex);
        if (tex->cur_gl_min_filter != want_min) {
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, want_min);
            tex->cur_gl_min_filter = want_min;
        }
        if (tex->cur_gl_mag_filter != want_mag) {
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, want_mag);
            tex->cur_gl_mag_filter = want_mag;
        }
        tex->applied_filter_gen = r_state.filter_gen;
    }
}

static uint32_t apply_filter_shader_opt(uint32_t sid, const GPUTexture *tex) {
    if (r_state.filter_mode == 2 && tex && tex->linear_filter && !tex->is_hd) {
        sid |= GL33_OPT_THREE_POINT;
    }
    return sid;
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
            c->cms == cms && c->cmt == cmt && c->linear_filter == linear_filter) {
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

                glGenTextures(1, &tex->gl_tex);
                glBindTexture(GL_TEXTURE_2D, tex->gl_tex);
                r_state.bound_tex0 = tex->gl_tex;
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, pw, ph, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
                GLenum min_filt = desired_gl_min_filter(tex);
                GLenum mag_filt = desired_gl_mag_filter(tex);
                tex->cur_gl_min_filter = min_filt;
                tex->cur_gl_mag_filter = mag_filt;
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, min_filt);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, mag_filt);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap_mode_to_gl(cms));
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap_mode_to_gl(cmt));
                stbi_image_free(img);
                return tex;
            }
            if (img) stbi_image_free(img);
        } else {
            if (fbuf) free(fbuf);
            fprintf(stderr, "gl33: missing external texture '%s'\n", vpath);
        }
    }
#endif

    size_t texels = (size_t)width * height;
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

    glGenTextures(1, &tex->gl_tex);
    glBindTexture(GL_TEXTURE_2D, tex->gl_tex);
    r_state.bound_tex0 = tex->gl_tex;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (GLsizei)width, (GLsizei)height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    GLenum min_filt = desired_gl_min_filter(tex);
    GLenum mag_filt = desired_gl_mag_filter(tex);
    tex->cur_gl_min_filter = min_filt;
    tex->cur_gl_mag_filter = mag_filt;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, min_filt);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, mag_filt);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap_mode_to_gl(cms));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap_mode_to_gl(cmt));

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
    if (tex->gl_tex) {
        if (r_state.bound_tex0 == tex->gl_tex) r_state.bound_tex0 = 0;
        glDeleteTextures(1, &tex->gl_tex);
    }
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
    volatile int state; /* 0=pending, 1=failed, 2=decoded ready, 3=uploaded */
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
            c->cms == cms && c->cmt == cmt && c->linear_filter == linear) {
            return true;
        }
    }
    return false;
}

static void decode_and_upload_png_batch(PngDecodeJob *jobs, uint32_t count) {
    if (count == 0) return;

    /* 1. Read compressed PNG bytes sequentially on main thread (safe for zip/dir fs). */
    uint32_t valid_count = 0;
    for (uint32_t i = 0; i < count; i++) {
        char vpath[512];
        snprintf(vpath, sizeof(vpath), "gfx/%s.png", (const char *)jobs[i].data);
        jobs[i].file_buf = fs_load_file_locked(vpath, &jobs[i].file_size);
        if (jobs[i].file_buf && jobs[i].file_size > 0) {
            valid_count++;
        } else {
            if (jobs[i].file_buf) { free(jobs[i].file_buf); jobs[i].file_buf = NULL; }
        }
    }

    /* 2. Decode all PNGs in parallel across worker threads. */
    if (valid_count >= 2) {
        uint32_t num_threads = valid_count < 8u ? valid_count : 8u;
        pthread_t threads[8];
        PngDecodePool pool = { jobs, count, 0u };
        uint32_t spawned = 0;
        for (uint32_t t = 0; t < num_threads; t++) {
            if (pthread_create(&threads[t], NULL, png_decode_worker, &pool) == 0) {
                spawned++;
            } else {
                break;
            }
        }
        if (spawned == 0) {
            png_decode_worker(&pool);
        } else {
            for (uint32_t t = 0; t < spawned; t++) {
                pthread_join(threads[t], NULL);
            }
        }
    } else if (valid_count == 1) {
        PngDecodePool pool = { jobs, count, 0u };
        png_decode_worker(&pool);
    }

    /* 3. Upload decoded RGBA8 images to OpenGL on main thread & populate s_tex_cache. */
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

        glGenTextures(1, &tex->gl_tex);
        glBindTexture(GL_TEXTURE_2D, tex->gl_tex);
        r_state.bound_tex0 = tex->gl_tex;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, j->pw, j->ph, 0, GL_RGBA, GL_UNSIGNED_BYTE, j->rgba);
        GLenum min_filt = desired_gl_min_filter(tex);
        GLenum mag_filt = desired_gl_mag_filter(tex);
        tex->cur_gl_min_filter = min_filt;
        tex->cur_gl_mag_filter = mag_filt;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, min_filt);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, mag_filt);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap_mode_to_gl(j->cms));
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap_mode_to_gl(j->cmt));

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
                dup = true;
                break;
            }
        }
        if (dup) continue;
        PngDecodeJob *j = &jobs[job_count++];
        j->data = m->tex_addr;
        j->pal = m->pal_addr;
        j->fmt = m->tex_fmt;
        j->siz = m->tex_siz;
        j->cms = m->tex_cms;
        j->cmt = m->tex_cmt;
        j->width = m->tex_width;
        j->height = m->tex_height;
        j->linear_filter = linear;
        j->bucket = bucket;
    }

    if (job_count >= 2) {
        decode_and_upload_png_batch(jobs, job_count);
    }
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
        return 0; /* Highest: title screen, Mario head backdrop, file select, HUD/font */
    }
    if (strncmp(name, "actors/mario/", 13) == 0 ||
        strncmp(name, "actors/mario_cap/", 17) == 0 ||
        strncmp(name, "actors/star/", 12) == 0 ||
        strncmp(name, "actors/coin/", 12) == 0 ||
        strncmp(name, "levels/castle_grounds/", 22) == 0 ||
        strncmp(name, "textures/outside/", 17) == 0) {
        return 1; /* Medium: Castle Grounds & Mario */
    }
    return 2; /* Background: all remaining levels & actors */
}

static int cmp_png_job_priority(const void *a, const void *b) {
    const PngDecodeJob *ja = (const PngDecodeJob *)a;
    const PngDecodeJob *jb = (const PngDecodeJob *)b;
    return (int)ja->priority - (int)jb->priority;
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
    Uint64 max_ticks = (Uint64)(freq * 0.0015); /* <= 1.5 ms GPU upload budget per frame */
    uint32_t uploaded = 0;

    while (s_bg_precache.next_upload < s_bg_precache.count) {
        PngDecodeJob *j = &s_bg_precache.jobs[s_bg_precache.next_upload];
        int st = j->state;
        __sync_synchronize();
        if (st == 0) break; /* Still decoding on worker thread */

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

                glGenTextures(1, &tex->gl_tex);
                glBindTexture(GL_TEXTURE_2D, tex->gl_tex);
                r_state.bound_tex0 = tex->gl_tex;
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, j->pw, j->ph, 0, GL_RGBA, GL_UNSIGNED_BYTE, j->rgba);
                GLenum min_filt = desired_gl_min_filter(tex);
                GLenum mag_filt = desired_gl_mag_filter(tex);
                tex->cur_gl_min_filter = min_filt;
                tex->cur_gl_mag_filter = mag_filt;
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, min_filt);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, mag_filt);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap_mode_to_gl(j->cms));
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap_mode_to_gl(j->cmt));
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
        fprintf(stdout, "gl33: background streaming precache finished (%u textures)\n", total);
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
                    dup = true;
                    break;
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
            j->data = m->tex_addr;
            j->pal = m->pal_addr;
            j->fmt = m->tex_fmt;
            j->siz = m->tex_siz;
            j->cms = m->tex_cms;
            j->cmt = m->tex_cmt;
            j->width = m->tex_width;
            j->height = m->tex_height;
            j->linear_filter = linear;
            j->bucket = bucket;
            j->priority = external_tex_priority((const char *)m->tex_addr);
        }
    }

    if (count == 0) {
        free(jobs);
        return;
    }

    /* Sort by priority: 0 (title/menus/HUD) -> 1 (Mario/Castle Grounds) -> 2 (rest) */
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
    fprintf(stdout, "gl33: started async background precache (%u textures, %u worker threads)\n",
            count, s_bg_precache.thread_count);
    fflush(stdout);
#endif
}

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
            /* N64 RDP texel centers sit at integers (0..W-1); OpenGL texel centers sit at (i + 0.5). */
            rv->uv[0] = (float)((sv->tc[0] * sm->material.tex_scale_s) >> 16) * (1.0f / 32.0f) + 0.5f;
            rv->uv[1] = (float)((sv->tc[1] * sm->material.tex_scale_t) >> 16) * (1.0f / 32.0f) + 0.5f;
        }
    }

    GPUMesh *gpu = (GPUMesh *)calloc(1, sizeof(GPUMesh));
    glGenVertexArrays(1, &gpu->vao);
    glBindVertexArray(gpu->vao);
    r_state.bound_vao = gpu->vao;

    glGenBuffers(1, &gpu->vbo);
    glBindBuffer(GL_ARRAY_BUFFER, gpu->vbo);
    r_state.bound_array_buf = gpu->vbo;
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(mesh->vertex_count * sizeof(RenderVertex)), verts, GL_STATIC_DRAW);

    glGenBuffers(1, &gpu->ebo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpu->ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(mesh->index_count * sizeof(uint32_t)), mesh->indices, GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(RenderVertex), (void *)offsetof(RenderVertex, pos));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(RenderVertex), (void *)offsetof(RenderVertex, color_or_normal));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(RenderVertex), (void *)offsetof(RenderVertex, uv));

    glBindVertexArray(0);
    r_state.bound_vao = 0;
    free(verts);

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
    if (mesh->ebo) glDeleteBuffers(1, &mesh->ebo);
    if (mesh->vbo) {
        if (r_state.bound_array_buf == mesh->vbo) r_state.bound_array_buf = 0;
        glDeleteBuffers(1, &mesh->vbo);
    }
    if (mesh->vao) {
        if (r_state.bound_vao == mesh->vao) r_state.bound_vao = 0;
        glDeleteVertexArrays(1, &mesh->vao);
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
    return decode_cc_rgb(a) == GL33_CC_TEXEL0 || decode_cc_rgb(a) == GL33_CC_TEXEL0A ||
           decode_cc_rgb(b) == GL33_CC_TEXEL0 || decode_cc_rgb(b) == GL33_CC_TEXEL0A ||
           decode_cc_rgb(c) == GL33_CC_TEXEL0 || decode_cc_rgb(c) == GL33_CC_TEXEL0A ||
           decode_cc_rgb(d) == GL33_CC_TEXEL0 || decode_cc_rgb(d) == GL33_CC_TEXEL0A ||
           decode_cc_alpha(aa) == GL33_CC_TEXEL0 ||
           decode_cc_alpha(ab) == GL33_CC_TEXEL0 ||
           decode_cc_alpha(ac) == GL33_CC_TEXEL0 ||
           decode_cc_alpha(ad) == GL33_CC_TEXEL0;
}

void r_reset_mesh_inheritance(void) {
    r_state.has_inherited_cc = false;
    r_state.has_inherited_lights = false;
}

void r_apply_trailing_material_state(const StaticMaterial *mat) {
    if (!mat || !(mat->state_flags & SM64_MAT_HAS_STATE_FLAGS)) return;
    if (mat->state_flags & SM64_MAT_HAS_CC) {
        r_state.inherited_cc_w0 = mat->cc_w0;
        r_state.inherited_cc_w1 = mat->cc_w1;
        r_state.has_inherited_cc = true;
    }
    if (mat->state_flags & SM64_MAT_HAS_LIGHTS) {
        r_state.inherited_num_lights = mat->num_lights;
        memcpy(r_state.inherited_light_dirs, mat->light_dirs, sizeof(mat->light_dirs));
        memcpy(r_state.inherited_light_cols, mat->light_cols, sizeof(mat->light_cols));
        memcpy(r_state.inherited_ambient_col, mat->ambient_col, sizeof(mat->ambient_col));
        r_state.has_inherited_lights = true;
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
    if (r_state.bound_vao != mesh->vao) {
        glBindVertexArray(mesh->vao);
        r_state.bound_vao = mesh->vao;
        g_perf_cur.vao_binds++;
    }
    static const uint32_t k_default_cc_w0 = (0xF6u << 24) | (0xFu << 20) | (31u << 15) | (7u << 12) | (7u << 9);
    static const uint32_t k_default_cc_w1 = (0xFu << 28) | (4u << 15) | (7u << 12) | (4u << 9);

    GL33UniformState ubo;
    if (!model) {
        r_mat4_identity(ubo.mvp);
        r_mat4_identity(ubo.modelview);
    } else {
        r_mat4_mul(ubo.mvp, model, r_state.vp);
        r_mat4_mul(ubo.modelview, model, r_state.view);
    }
    ubo.fog_params[0] = 0.0f;
    ubo.fog_params[1] = 0.0f;
    ubo.tex_offset[2] = 0.0f;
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
                        r_state.inherited_cc_w0 = mat_tmp.cc_w0;
                        r_state.inherited_cc_w1 = mat_tmp.cc_w1;
                        r_state.has_inherited_cc = true;
                    } else if (r_state.has_inherited_cc &&
                               (sm->tex != NULL || !cc_uses_texel(r_state.inherited_cc_w0, r_state.inherited_cc_w1))) {
                        mat_tmp.cc_w0 = r_state.inherited_cc_w0;
                        mat_tmp.cc_w1 = r_state.inherited_cc_w1;
                        mat_modified = true;
                    } else {
                        mat_tmp.cc_w0 = k_default_cc_w0;
                        mat_tmp.cc_w1 = k_default_cc_w1;
                        mat_modified = true;
                    }

                    if (mat_tmp.state_flags & SM64_MAT_HAS_LIGHTS) {
                        r_state.inherited_num_lights = mat_tmp.num_lights;
                        memcpy(r_state.inherited_light_dirs, mat_tmp.light_dirs, sizeof(mat_tmp.light_dirs));
                        memcpy(r_state.inherited_light_cols, mat_tmp.light_cols, sizeof(mat_tmp.light_cols));
                        memcpy(r_state.inherited_ambient_col, mat_tmp.ambient_col, sizeof(mat_tmp.ambient_col));
                        r_state.has_inherited_lights = true;
                    } else if (r_state.has_inherited_lights) {
                        mat_tmp.num_lights = r_state.inherited_num_lights;
                        memcpy(mat_tmp.light_dirs, r_state.inherited_light_dirs, sizeof(mat_tmp.light_dirs));
                        memcpy(mat_tmp.light_cols, r_state.inherited_light_cols, sizeof(mat_tmp.light_cols));
                        memcpy(mat_tmp.ambient_col, r_state.inherited_ambient_col, sizeof(mat_tmp.ambient_col));
                    }
                }

                if (need_default_mode_l) {
                    if (layer <= 4) {
                        mat_tmp.other_mode_l |= ALPHA_CVG_SEL;
                    } else {
                        mat_tmp.other_mode_l |= FORCE_BL;
                    }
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

        apply_material_gl_state(m, is_2d_state);
        bind_texture_with_filter(sm->tex);
        if (sm->tex1) {
            pfn_glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, sm->tex1->gl_tex);
            pfn_glActiveTexture(GL_TEXTURE0);
        }

        if (!(m->state_flags & SM64_MAT_HAS_STATE_FLAGS) || (m->state_flags & SM64_MAT_HAS_LIGHTS)) {
            if (sm->has_mat_lights) {
                memcpy(ubo.light_dirs, sm->light_dirs, sizeof(ubo.light_dirs));
                memcpy(ubo.light_cols, sm->light_cols, sizeof(ubo.light_cols));
                memcpy(ubo.ambient_col, sm->ambient_col, sizeof(ubo.ambient_col));
                ubo_has_scene_lights = false;
            } else if (!ubo_has_scene_lights) {
                memcpy(ubo.light_dirs, r_state.lights_dirs_4, sizeof(ubo.light_dirs));
                memcpy(ubo.light_cols, r_state.lights_cols_4, sizeof(ubo.light_cols));
                memcpy(ubo.ambient_col, r_state.lights_amb_4, sizeof(ubo.ambient_col));
                ubo_has_scene_lights = true;
            }
        } else {
            bool has_l = false;
            precompute_mat_lights(m, &has_l, ubo.light_dirs, ubo.light_cols, ubo.ambient_col);
            if (!has_l) {
                if (!ubo_has_scene_lights) {
                    memcpy(ubo.light_dirs, r_state.lights_dirs_4, sizeof(ubo.light_dirs));
                    memcpy(ubo.light_cols, r_state.lights_cols_4, sizeof(ubo.light_cols));
                    memcpy(ubo.ambient_col, r_state.lights_amb_4, sizeof(ubo.ambient_col));
                    ubo_has_scene_lights = true;
                }
            } else {
                ubo_has_scene_lights = false;
            }
        }

        if (env_override) {
            memcpy(ubo.env_col, env_override, sizeof(ubo.env_col));
        } else {
            memcpy(ubo.env_col, sm->env_col, sizeof(ubo.env_col));
        }
        memcpy(ubo.prim_col, sm->prim_col, sizeof(ubo.prim_col));
        memcpy(ubo.fog_col, sm->fog_col, sizeof(ubo.fog_col));
        memcpy(ubo.tex_scale, sm->tex_scale, sizeof(ubo.tex_scale));
        memcpy(ubo.tex_size, sm->tex_size, sizeof(ubo.tex_size));
        ubo.tex_offset[0] = m->tex_ofs_s;
        ubo.tex_offset[1] = m->tex_ofs_t;
        ubo.tex_offset[2] = (float)r_state.height / 240.0f;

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
        bool linear = sm->tex ? sm->tex->linear_filter : true;
        gl33_shaders_use(sid, &ubo, linear);
        glDrawElements(GL_TRIANGLES, (GLsizei)sm->index_count, GL_UNSIGNED_INT,
                       (const void *)(uintptr_t)(sm->index_offset * sizeof(uint32_t)));
        g_perf_cur.draw_static_submeshes++;
    }
    uint64_t dt_mesh = perf_now_ticks() - t_mesh0;
    if (is_2d_state) {
        g_perf_ticks_gl_2d += dt_mesh;
    } else {
        g_perf_ticks_gl_static += dt_mesh;
    }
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

static void draw_dyn_vertices(const RenderVertex *verts, size_t vert_count) {
    size_t need_bytes = vert_count * sizeof(RenderVertex);
    if (r_state.bound_vao != r_state.dyn_vao) {
        glBindVertexArray(r_state.dyn_vao);
        r_state.bound_vao = r_state.dyn_vao;
        g_perf_cur.vao_binds++;
    }
    if (r_state.dyn_vbo_mapped) {
        if (r_state.dyn_vbo_cursor + need_bytes > r_state.dyn_vbo_slice_end) {
            r_state.dyn_vbo_cursor = r_state.dyn_vbo_slice_end - r_state.dyn_vbo_slice_bytes;
            g_perf_cur.vbo_orphans++;
        }
        memcpy(r_state.dyn_vbo_mapped + r_state.dyn_vbo_cursor, verts, need_bytes);
        g_perf_cur.vbo_uploads++;
        GLint first_vert = (GLint)(r_state.dyn_vbo_cursor / sizeof(RenderVertex));
        glDrawArrays(GL_TRIANGLES, first_vert, (GLsizei)vert_count);
        r_state.dyn_vbo_cursor += need_bytes;
        return;
    }
    if (r_state.bound_array_buf != r_state.dyn_vbo) {
        glBindBuffer(GL_ARRAY_BUFFER, r_state.dyn_vbo);
        r_state.bound_array_buf = r_state.dyn_vbo;
    }
    if (need_bytes > r_state.dyn_vbo_cap_bytes) {
        size_t new_cap = r_state.dyn_vbo_cap_bytes ? r_state.dyn_vbo_cap_bytes : sizeof(RenderVertex);
        while (new_cap < need_bytes) {
            new_cap *= 2;
        }
        r_state.dyn_vbo_cap_bytes = new_cap;
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)r_state.dyn_vbo_cap_bytes, NULL, GL_STREAM_DRAW);
        r_state.dyn_vbo_cursor = 0;
        g_perf_cur.vbo_orphans++;
    } else if (r_state.dyn_vbo_cursor + need_bytes > r_state.dyn_vbo_cap_bytes) {
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)r_state.dyn_vbo_cap_bytes, NULL, GL_STREAM_DRAW);
        r_state.dyn_vbo_cursor = 0;
        g_perf_cur.vbo_orphans++;
    }
    glBufferSubData(GL_ARRAY_BUFFER, (GLintptr)r_state.dyn_vbo_cursor, (GLsizeiptr)need_bytes, verts);
    g_perf_cur.vbo_uploads++;
    GLint first_vert = (GLint)(r_state.dyn_vbo_cursor / sizeof(RenderVertex));
    glDrawArrays(GL_TRIANGLES, first_vert, (GLsizei)vert_count);
    r_state.dyn_vbo_cursor += need_bytes;
}

void r_flush_batch(void) {
    if (s_dyn_batch.count == 0) return;
    uint64_t t0 = perf_now_ticks();
    apply_gl_state_flags(s_dyn_batch.z_test, s_dyn_batch.z_upd, s_dyn_batch.z_decal,
                         s_dyn_batch.use_alpha, s_dyn_batch.cull_mode);
    bind_texture_with_filter(s_dyn_batch.tex);
    gl33_shaders_use(s_dyn_batch.shader_id, &s_dyn_batch.ubo, s_dyn_batch.linear);
    draw_dyn_vertices(s_dyn_batch.verts, s_dyn_batch.count);
    uint64_t dt = perf_now_ticks() - t0;
    if (s_dyn_batch.is_2d) {
        g_perf_ticks_gl_2d += dt;
    } else {
        g_perf_ticks_gl_dyn += dt;
    }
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

    GL33UniformState ubo;
    float id_mat[4][4];
    if (!model) {
        r_mat4_identity(id_mat);
    }
    fill_uniform_state(&ubo, mat, model ? model : id_mat, tex, model == NULL);
    uint32_t shader_id = apply_filter_shader_opt(material_to_shader_id(mat, is_2d), tex);
    bool linear = tex ? tex->linear_filter : true;

    if (vert_count <= GL33_BATCH_MAX_VERTS) {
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
            s_dyn_batch.count + vert_count <= GL33_BATCH_MAX_VERTS &&
            memcmp(&s_dyn_batch.ubo, &ubo, sizeof(GL33UniformState)) == 0) {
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
        s_dyn_batch.linear = linear;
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
    apply_gl_state_flags(z_test, z_upd, z_decal, use_alpha, cull_mode);
    bind_texture_with_filter(tex);
    gl33_shaders_use(shader_id, &ubo, linear);
    draw_dyn_vertices(verts, vert_count);
    uint64_t dt_dyn = perf_now_ticks() - t_dyn0;
    if (is_2d) {
        g_perf_ticks_gl_2d += dt_dyn;
    } else {
        g_perf_ticks_gl_dyn += dt_dyn;
    }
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

    uint32_t shader_id = GL33_OPT_ALPHA;
    float tw = 1.0f, th = 1.0f;
    if (tex) {
        // TEXEL0 * SHADE
        shader_id |= (GL33_CC_TEXEL0 << 0) | (GL33_CC_0 << 3) | (GL33_CC_SHADE << 6) | (GL33_CC_0 << 9);
        shader_id |= (GL33_CC_TEXEL0 << 12) | (GL33_CC_0 << 15) | (GL33_CC_SHADE << 18) | (GL33_CC_0 << 21);
        shader_id = apply_filter_shader_opt(shader_id, tex);
        tw = (float)tex->width;
        th = (float)tex->height;
    } else {
        // SHADE only
        shader_id |= (GL33_CC_SHADE << 9) | (GL33_CC_SHADE << 21);
    }

    if (s_dyn_batch.count > 0 &&
        (!s_dyn_batch.is_quad2d ||
         s_dyn_batch.shader_id != shader_id ||
         s_dyn_batch.tex != tex ||
         s_dyn_batch.count + 6 > GL33_BATCH_MAX_VERTS)) {
        g_perf_ticks_gl_2d += (perf_now_ticks() - t_q0);
        r_flush_batch();
        t_q0 = perf_now_ticks();
    }

    if (s_dyn_batch.count == 0) {
        static GL33UniformState quad_ubo;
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
        s_dyn_batch.linear = tex ? tex->linear_filter : false;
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

#endif // RAPI_GL33
