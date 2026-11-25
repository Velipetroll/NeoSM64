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
#define GL33_MAX_VBO_VERTS (256 * 3)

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
} GL33UniformState;

bool gl33_load_functions(void) {
#define GL33_LOAD(type, name) \
    pfn_##name = (type)SDL_GL_GetProcAddress(#name); \
    if (!pfn_##name) return false;
    GL33_PROC_LIST(GL33_LOAD)
#undef GL33_LOAD
    return true;
}

/* ============================================================================
 * 2. GLSL 330 Core Shader Generator & UBO Manager
 * ============================================================================ */

#define MAX_SHADERS 256

typedef struct {
    uint32_t shader_id;
    GLuint program;
    GLint loc_tex0;
    GLint loc_tex1;
} GL33ShaderEntry;

static GL33ShaderEntry shader_pool[MAX_SHADERS];
static size_t shader_pool_count = 0;
static GLuint current_program = 0;
static GLuint state_ubo = 0;

static const char *cc_rgb_expr(uint8_t code) {
    switch (code) {
        case GL33_CC_TEXEL0:  return "tex0.rgb";
        case GL33_CC_TEXEL1:  return "tex1.rgb";
        case GL33_CC_PRIM:    return "u_PrimCol.rgb";
        case GL33_CC_SHADE:   return "v_Color.rgb";
        case GL33_CC_ENV:     return "u_EnvCol.rgb";
        case GL33_CC_TEXEL0A: return "vec3(tex0.a)";
        case GL33_CC_LOD:     return "vec3(0.0)";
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
        case GL33_CC_LOD:     return "0.0";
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
        "};\n"
        "out vec4 v_Color;\n"
        "out vec2 v_UV;\n"
        "out float v_Fog;\n"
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
        if (opt_texgen) {
            vlen += snprintf(vs + vlen, sizeof(vs) - vlen,
                "    v_UV = ((nrm.xy + 1.0) * 0.25) * u_TexScale;\n");
        } else {
            vlen += snprintf(vs + vlen, sizeof(vs) - vlen,
                "    v_UV = a_UV;\n");
        }
    } else {
        vlen += snprintf(vs + vlen, sizeof(vs) - vlen,
            "    v_Color = a_ColorOrNormal;\n"
            "    v_UV = a_UV;\n");
    }

    if (opt_fog) {
        vlen += snprintf(vs + vlen, sizeof(vs) - vlen,
            "    float w = max(clip.w, 0.0001);\n"
            "    float fz = (clip.z / w) * u_FogParams.x + u_FogParams.y;\n"
            "    v_Fog = clamp(fz / 255.0, 0.0, 1.0);\n");
    } else {
        vlen += snprintf(vs + vlen, sizeof(vs) - vlen,
            "    v_Fog = 0.0;\n");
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
        "in vec4 v_Color;\n"
        "in vec2 v_UV;\n"
        "in float v_Fog;\n"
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
        "};\n"
        "uniform sampler2D u_Tex0;\n"
        "uniform sampler2D u_Tex1;\n"
        "out vec4 FragColor;\n");

    if (opt_three_pt && (use_tex0 || use_tex1)) {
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
                : "    vec4 tex0 = textureLod(u_Tex0, v_UV / max(u_TexSize.xy, vec2(1.0)), 0.0);\n");
    }
    if (use_tex1) {
        flen += snprintf(fs + flen, sizeof(fs) - flen,
            opt_three_pt
                ? "    vec4 tex1 = tex2D3PointFilter(u_Tex1, v_UV, u_TexSize.zw);\n"
                : "    vec4 tex1 = textureLod(u_Tex1, v_UV / max(u_TexSize.zw, vec2(1.0)), 0.0);\n");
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

    GL33ShaderEntry *entry = &shader_pool[shader_pool_count++];
    entry->shader_id = shader_id;
    entry->program = prg;
    entry->loc_tex0 = glGetUniformLocation(prg, "u_Tex0");
    entry->loc_tex1 = glGetUniformLocation(prg, "u_Tex1");

    glUseProgram(prg);
    if (entry->loc_tex0 >= 0) glUniform1i(entry->loc_tex0, 0);
    if (entry->loc_tex1 >= 0) glUniform1i(entry->loc_tex1, 1);
    current_program = prg;

    return entry;
}

void gl33_shaders_init(void) {
    if (state_ubo) return;
    glGenBuffers(1, &state_ubo);
    glBindBuffer(GL_UNIFORM_BUFFER, state_ubo);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(GL33UniformState), NULL, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, state_ubo);
    current_program = 0;
    shader_pool_count = 0;
}

void gl33_shaders_shutdown(void) {
    for (size_t i = 0; i < shader_pool_count; i++) {
        glDeleteProgram(shader_pool[i].program);
    }
    shader_pool_count = 0;
    if (state_ubo) {
        glDeleteBuffers(1, &state_ubo);
        state_ubo = 0;
    }
    current_program = 0;
}

void gl33_shaders_use(uint32_t shader_id, const GL33UniformState *state, bool linear_filter) {
    (void)linear_filter;
    GL33ShaderEntry *found = NULL;
    for (size_t i = 0; i < shader_pool_count; i++) {
        if (shader_pool[i].shader_id == shader_id) {
            found = &shader_pool[i];
            break;
        }
    }
    if (!found) {
        found = create_shader(shader_id);
    } else if (current_program != found->program) {
        glUseProgram(found->program);
        current_program = found->program;
    }

    glBindBuffer(GL_UNIFORM_BUFFER, state_ubo);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(GL33UniformState), state);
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
    GLenum cur_gl_min_filter;
    GLenum cur_gl_mag_filter;
};

typedef struct {
    uint32_t index_offset;
    uint32_t index_count;
    uint32_t shader_id;
    StaticMaterial mat;
    GPUTexture *tex;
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
    int msaa_samples;
    int max_samples;
    GLuint msaa_fbo;
    GLuint msaa_color_rbo;
    GLuint msaa_depth_rbo;
    uint32_t msaa_width;
    uint32_t msaa_height;
    GLint target_fbo;
    bool has_anisotropy;
    float max_anisotropy;
    GLuint dyn_vao;
    GLuint dyn_vbo;
} r_state;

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

static void apply_material_gl_state(const StaticMaterial *m, bool is_2d) {
    bool z_test  = !is_2d && (m->geometry_mode & G_ZBUFFER) != 0;
    bool z_upd   = !is_2d && (m->other_mode_l & Z_UPD) != 0;
    bool z_decal = (m->other_mode_l & ZMODE_DEC) == ZMODE_DEC;
    bool use_alpha = (m->other_mode_l & (G_BL_A_MEM << 18)) == 0 &&
                     ((m->other_mode_l & FORCE_BL) != 0 || !(m->other_mode_l & ALPHA_CVG_SEL));

    if (z_test) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    glDepthMask(z_upd ? GL_TRUE : GL_FALSE);

    if (z_decal) {
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(-2.0f, -2.0f);
    } else {
        glDisable(GL_POLYGON_OFFSET_FILL);
    }

    if (use_alpha) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    } else {
        glDisable(GL_BLEND);
    }

    if (!is_2d && (m->geometry_mode & G_CULL_BOTH)) {
        glEnable(GL_CULL_FACE);
        if ((m->geometry_mode & G_CULL_BOTH) == G_CULL_FRONT) glCullFace(GL_FRONT);
        else if ((m->geometry_mode & G_CULL_BOTH) == G_CULL_BACK) glCullFace(GL_BACK);
        else glCullFace(GL_FRONT_AND_BACK);
    } else {
        glDisable(GL_CULL_FACE);
    }
}

static void fill_uniform_state(GL33UniformState *ubo, const StaticMaterial *m,
                               const float model[4][4], GPUTexture *tex, bool is_2d) {
    if (is_2d || !model) {
        r_mat4_identity(ubo->mvp);
        r_mat4_identity(ubo->modelview);
    } else {
        r_mat4_mul(ubo->mvp, model, r_state.vp);
        r_mat4_mul(ubo->modelview, model, r_state.view);
    }

    bool has_mat_lights = (m->num_lights > 0 &&
        (m->light_cols[0][0] || m->light_cols[0][1] || m->light_cols[0][2] ||
         m->light_cols[1][0] || m->light_cols[1][1] || m->light_cols[1][2] ||
         m->ambient_col[0]   || m->ambient_col[1]   || m->ambient_col[2]));

    if (has_mat_lights) {
        for (int i = 0; i < 2; i++) {
            float dx = (float)m->light_dirs[i][0];
            float dy = (float)m->light_dirs[i][1];
            float dz = (float)m->light_dirs[i][2];
            float len = sqrtf(dx * dx + dy * dy + dz * dz);
            if (len > 0.0001f) { dx /= len; dy /= len; dz /= len; }
            ubo->light_dirs[i][0] = dx;
            ubo->light_dirs[i][1] = dy;
            ubo->light_dirs[i][2] = dz;
            ubo->light_dirs[i][3] = 0.0f;
            ubo->light_cols[i][0] = m->light_cols[i][0] / 255.0f;
            ubo->light_cols[i][1] = m->light_cols[i][1] / 255.0f;
            ubo->light_cols[i][2] = m->light_cols[i][2] / 255.0f;
            ubo->light_cols[i][3] = 1.0f;
        }
        ubo->ambient_col[0] = m->ambient_col[0] / 255.0f;
        ubo->ambient_col[1] = m->ambient_col[1] / 255.0f;
        ubo->ambient_col[2] = m->ambient_col[2] / 255.0f;
        ubo->ambient_col[3] = 1.0f;
    } else {
        for (int i = 0; i < 2; i++) {
            memcpy(ubo->light_dirs[i], r_state.lights.dirs[i], 3 * sizeof(float));
            ubo->light_dirs[i][3] = 0.0f;
            memcpy(ubo->light_cols[i], r_state.lights.cols[i], 3 * sizeof(float));
            ubo->light_cols[i][3] = 1.0f;
        }
        memcpy(ubo->ambient_col, r_state.lights.ambient, 3 * sizeof(float));
        ubo->ambient_col[3] = 1.0f;
    }

    for (int i = 0; i < 4; i++) {
        ubo->env_col[i]  = m->env_color[i]  / 255.0f;
        ubo->prim_col[i] = m->prim_color[i] / 255.0f;
        ubo->fog_col[i]  = m->fog_color[i]  / 255.0f;
    }
    ubo->fog_params[0] = 0.0f;
    ubo->fog_params[1] = 0.0f;

    float tw = tex ? (float)tex->width  : (m->tex_width  ? (float)m->tex_width  : 1.0f);
    float th = tex ? (float)tex->height : (m->tex_height ? (float)m->tex_height : 1.0f);
    if (m->geometry_mode & G_TEXTURE_GEN) {
        ubo->tex_scale[0] = m->tex_scale_s / 32.0f;
        ubo->tex_scale[1] = m->tex_scale_t / 32.0f;
    } else {
        ubo->tex_scale[0] = (m->tex_scale_s / 65536.0f) * tw;
        ubo->tex_scale[1] = (m->tex_scale_t / 65536.0f) * th;
    }
    ubo->tex_size[0][0] = tw;
    ubo->tex_size[0][1] = th;
    ubo->tex_size[1][0] = tw;
    ubo->tex_size[1][1] = th;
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
    r_state.width = width;
    r_state.height = height ? height : 1;
    r_state.filter_mode = 2; // Original N64 3-point filtering by default
    r_state.msaa_requested = 4;
    glGetIntegerv(GL_MAX_SAMPLES, &r_state.max_samples);
    if (SDL_GL_ExtensionSupported("GL_EXT_texture_filter_anisotropic")) {
        r_state.has_anisotropy = true;
        glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &r_state.max_anisotropy);
        if (r_state.max_anisotropy > 8.0f) r_state.max_anisotropy = 8.0f;
    }
    r_mat4_identity(r_state.view);
    r_mat4_identity(r_state.proj);
    r_mat4_identity(r_state.vp);

    glGenVertexArrays(1, &r_state.dyn_vao);
    glBindVertexArray(r_state.dyn_vao);
    glGenBuffers(1, &r_state.dyn_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, r_state.dyn_vbo);
    glBufferData(GL_ARRAY_BUFFER, GL33_MAX_VBO_VERTS * sizeof(RenderVertex), NULL, GL_STREAM_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(RenderVertex), (void *)offsetof(RenderVertex, pos));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(RenderVertex), (void *)offsetof(RenderVertex, color_or_normal));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(RenderVertex), (void *)offsetof(RenderVertex, uv));

    gl33_shaders_init();
}

void r_shutdown(void) {
    destroy_msaa_fbo();
    gl33_shaders_shutdown();
    if (r_state.dyn_vbo) { glDeleteBuffers(1, &r_state.dyn_vbo); r_state.dyn_vbo = 0; }
    if (r_state.dyn_vao) { glDeleteVertexArrays(1, &r_state.dyn_vao); r_state.dyn_vao = 0; }
}

void r_begin_frame(uint32_t width, uint32_t height) {
    r_state.width = width;
    r_state.height = height ? height : 1;
    r_state.has_inherited_cc = false;
    r_state.has_inherited_lights = false;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &r_state.target_fbo);
    if (ensure_msaa_fbo(r_state.width, r_state.height)) {
        glBindFramebuffer(GL_FRAMEBUFFER, r_state.msaa_fbo);
        glEnable(GL_MULTISAMPLE);
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)r_state.target_fbo);
    }
    glViewport(0, 0, (GLsizei)r_state.width, (GLsizei)r_state.height);
    glDisable(GL_SCISSOR_TEST);
    glDepthMask(GL_TRUE);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void r_clear_color(float r, float g, float b, float a) {
    glClearColor(r, g, b, a);
    glClear(GL_COLOR_BUFFER_BIT);
}

void r_end_frame(void) {
    if (r_state.msaa_fbo && r_state.msaa_samples > 1) {
        glDisable(GL_SCISSOR_TEST);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, r_state.msaa_fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)r_state.target_fbo);
        glBlitFramebuffer(0, 0, (GLsizei)r_state.width, (GLsizei)r_state.height,
                          0, 0, (GLsizei)r_state.width, (GLsizei)r_state.height,
                          GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)r_state.target_fbo);
    }
    glFinish();
}

void r_set_camera(const float view[4][4], const float proj[4][4]) {
    memcpy(r_state.view, view, sizeof(r_state.view));
    memcpy(r_state.proj, proj, sizeof(r_state.proj));
    r_mat4_mul(r_state.vp, r_state.view, r_state.proj);
}

void r_set_lights(const RenderLights *lights) {
    if (lights) r_state.lights = *lights;
}

void r_set_scissor(int x, int y, int w, int h) {
    glEnable(GL_SCISSOR_TEST);
    glScissor(x, (int)r_state.height - (y + h), w > 0 ? w : 0, h > 0 ? h : 0);
}

void r_set_scissor_2d(int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) {
        glDisable(GL_SCISSOR_TEST);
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
    r_state.filter_mode = mode;
}

void r_set_msaa(uint32_t samples) {
    r_state.msaa_requested = samples;
}

static GLenum desired_gl_mag_filter(const GPUTexture *tex) {
    return (tex && r_state.filter_mode == 1 && tex->linear_filter) ? GL_LINEAR : GL_NEAREST;
}

static GLenum desired_gl_min_filter(const GPUTexture *tex) {
    /* N64 textures have G_TX_NOLOD (single base level); mipmaps bleed interior eyes/edges into clamped borders. */
    return desired_gl_mag_filter(tex);
}

static void bind_texture_with_filter(GPUTexture *tex) {
    glActiveTexture(GL_TEXTURE0);
    if (!tex) {
        glBindTexture(GL_TEXTURE_2D, 0);
        return;
    }
    glBindTexture(GL_TEXTURE_2D, tex->gl_tex);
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
}

static uint32_t apply_filter_shader_opt(uint32_t sid, const GPUTexture *tex) {
    if (r_state.filter_mode == 2 && tex && tex->linear_filter) {
        sid |= GL33_OPT_THREE_POINT;
    }
    return sid;
}

GPUTexture *r_upload_texture_n64(const void *data, uint8_t fmt, uint8_t siz,
                                 uint32_t width, uint32_t height,
                                 const void *palette, uint8_t cms, uint8_t cmt,
                                 bool linear_filter) {
    if (!data || width == 0 || height == 0) return NULL;

    size_t texels = (size_t)width * height;
    uint8_t *rgba = (uint8_t *)malloc(texels * 4);
    if (!rgba) return NULL;

    const uint8_t *src = (const uint8_t *)data;
    const uint8_t *pal = (const uint8_t *)palette;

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

    glGenTextures(1, &tex->gl_tex);
    glBindTexture(GL_TEXTURE_2D, tex->gl_tex);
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
    if (tex->gl_tex) glDeleteTextures(1, &tex->gl_tex);
    free(tex);
}

GPUMesh *r_upload_static_mesh(const StaticMesh *mesh) {
    if (!mesh || mesh->vertex_count == 0 || mesh->index_count == 0) return NULL;

    RenderVertex *verts = (RenderVertex *)calloc(mesh->vertex_count, sizeof(RenderVertex));
    uint8_t *v_lit = (uint8_t *)calloc(mesh->vertex_count, 1);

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
                rv->color_or_normal[0] = (float)((int8_t)sv->cn[0]) / 127.0f;
                rv->color_or_normal[1] = (float)((int8_t)sv->cn[1]) / 127.0f;
                rv->color_or_normal[2] = (float)((int8_t)sv->cn[2]) / 127.0f;
                rv->color_or_normal[3] = (float)sv->cn[3] / 255.0f;
            } else {
                rv->color_or_normal[0] = (float)sv->cn[0] / 255.0f;
                rv->color_or_normal[1] = (float)sv->cn[1] / 255.0f;
                rv->color_or_normal[2] = (float)sv->cn[2] / 255.0f;
                rv->color_or_normal[3] = (float)sv->cn[3] / 255.0f;
            }
            /* N64 RDP texel centers sit at integers (0..W-1); OpenGL texel centers sit at (i + 0.5). */
            rv->uv[0] = (float)((sv->tc[0] * sm->material.tex_scale_s) >> 16) / 32.0f + 0.5f;
            rv->uv[1] = (float)((sv->tc[1] * sm->material.tex_scale_t) >> 16) / 32.0f + 0.5f;
            v_lit[vi] = 1;
        }
    }
    free(v_lit);

    GPUMesh *gpu = (GPUMesh *)calloc(1, sizeof(GPUMesh));
    glGenVertexArrays(1, &gpu->vao);
    glBindVertexArray(gpu->vao);

    glGenBuffers(1, &gpu->vbo);
    glBindBuffer(GL_ARRAY_BUFFER, gpu->vbo);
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
    free(verts);

    gpu->submesh_count = mesh->submesh_count;
    gpu->submeshes = (GPUSubMesh *)calloc(mesh->submesh_count, sizeof(GPUSubMesh));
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
    }

    return gpu;
}

void r_free_static_mesh(GPUMesh *mesh) {
    if (!mesh) return;
    for (uint32_t s = 0; s < mesh->submesh_count; s++) {
        r_free_texture(mesh->submeshes[s].tex);
    }
    free(mesh->submeshes);
    if (mesh->ebo) glDeleteBuffers(1, &mesh->ebo);
    if (mesh->vbo) glDeleteBuffers(1, &mesh->vbo);
    if (mesh->vao) glDeleteVertexArrays(1, &mesh->vao);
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
    glBindVertexArray(mesh->vao);
    static const uint32_t k_default_cc_w0 = (0xF6u << 24) | (0xFu << 20) | (31u << 15) | (7u << 12) | (7u << 9);
    static const uint32_t k_default_cc_w1 = (0xFu << 28) | (4u << 15) | (7u << 12) | (4u << 9);

    for (uint32_t s = 0; s < mesh->submesh_count; s++) {
        const GPUSubMesh *sm = &mesh->submeshes[s];
        StaticMaterial mat = sm->mat;
        if (!is_2d_state) {
            if (mat.state_flags & SM64_MAT_HAS_STATE_FLAGS) {
                if (mat.state_flags & SM64_MAT_HAS_CC) {
                    r_state.inherited_cc_w0 = mat.cc_w0;
                    r_state.inherited_cc_w1 = mat.cc_w1;
                    r_state.has_inherited_cc = true;
                } else if (r_state.has_inherited_cc &&
                           (sm->tex != NULL || !cc_uses_texel(r_state.inherited_cc_w0, r_state.inherited_cc_w1))) {
                    mat.cc_w0 = r_state.inherited_cc_w0;
                    mat.cc_w1 = r_state.inherited_cc_w1;
                } else {
                    mat.cc_w0 = k_default_cc_w0;
                    mat.cc_w1 = k_default_cc_w1;
                }

                if (mat.state_flags & SM64_MAT_HAS_LIGHTS) {
                    r_state.inherited_num_lights = mat.num_lights;
                    memcpy(r_state.inherited_light_dirs, mat.light_dirs, sizeof(mat.light_dirs));
                    memcpy(r_state.inherited_light_cols, mat.light_cols, sizeof(mat.light_cols));
                    memcpy(r_state.inherited_ambient_col, mat.ambient_col, sizeof(mat.ambient_col));
                    r_state.has_inherited_lights = true;
                } else if (r_state.has_inherited_lights) {
                    mat.num_lights = r_state.inherited_num_lights;
                    memcpy(mat.light_dirs, r_state.inherited_light_dirs, sizeof(mat.light_dirs));
                    memcpy(mat.light_cols, r_state.inherited_light_cols, sizeof(mat.light_cols));
                    memcpy(mat.ambient_col, r_state.inherited_ambient_col, sizeof(mat.ambient_col));
                }
            }

            if ((mat.other_mode_l & (Z_UPD | FORCE_BL | ALPHA_CVG_SEL | ZMODE_DEC)) == 0) {
                if (layer <= 4) {
                    mat.other_mode_l |= ALPHA_CVG_SEL;
                } else {
                    mat.other_mode_l |= FORCE_BL;
                }
                if (z_buffer) {
                    if (layer == 0 || layer == 1 || layer == 3 || layer == 4) mat.other_mode_l |= Z_UPD;
                    if (layer == 2 || layer == 6) mat.other_mode_l |= ZMODE_DEC;
                    if (layer == 4) mat.other_mode_l |= CVG_X_ALPHA;
                }
            }
            if (!z_buffer) {
                mat.geometry_mode &= ~G_ZBUFFER;
                mat.other_mode_l &= ~Z_UPD;
            }
            if (flags & R_MESH_FLIP_CULL) {
                uint32_t cull = mat.geometry_mode & G_CULL_BOTH;
                if (cull == G_CULL_BACK) {
                    mat.geometry_mode = (mat.geometry_mode & ~G_CULL_BOTH) | G_CULL_FRONT;
                } else if (cull == G_CULL_FRONT) {
                    mat.geometry_mode = (mat.geometry_mode & ~G_CULL_BOTH) | G_CULL_BACK;
                }
            }
            if (flags & R_MESH_NO_LIGHTING) {
                mat.geometry_mode &= ~G_LIGHTING;
            }
            if (env_override && env_override[3] < 0.999f) {
                mat.other_mode_l |= FORCE_BL;
                mat.other_mode_l &= ~(G_BL_A_MEM << 18);
                mat.other_mode_l &= ~Z_UPD;
            }
        } else if (env_override && env_override[3] < 0.999f) {
            mat.other_mode_l |= FORCE_BL;
            mat.other_mode_l &= ~(G_BL_A_MEM << 18);
        }
        apply_material_gl_state(&mat, is_2d_state);
        bind_texture_with_filter(sm->tex);
        GL33UniformState ubo;
        fill_uniform_state(&ubo, &mat, model, sm->tex, false);
        if (env_override) {
            memcpy(ubo.env_col, env_override, sizeof(ubo.env_col));
        }
        uint32_t sid = apply_filter_shader_opt(material_to_shader_id(&mat, is_2d_state), sm->tex);
        bool linear = sm->tex ? sm->tex->linear_filter : true;
        gl33_shaders_use(sid, &ubo, linear);
        glDrawElements(GL_TRIANGLES, (GLsizei)sm->index_count, GL_UNSIGNED_INT,
                       (const void *)(uintptr_t)(sm->index_offset * sizeof(uint32_t)));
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

void r_draw_dynamic_tris_tex(const RenderVertex *verts, size_t vert_count,
                             const StaticMaterial *mat, GPUTexture *tex,
                             const float model[4][4], bool is_2d) {
    if (!verts || vert_count == 0 || !mat) return;
    apply_material_gl_state(mat, is_2d);
    bind_texture_with_filter(tex);
    GL33UniformState ubo;
    float id_mat[4][4];
    if (!model) {
        r_mat4_identity(id_mat);
    }
    fill_uniform_state(&ubo, mat, model ? model : id_mat, tex, model == NULL);
    uint32_t shader_id = apply_filter_shader_opt(material_to_shader_id(mat, is_2d), tex);
    bool linear = tex ? tex->linear_filter : true;
    gl33_shaders_use(shader_id, &ubo, linear);

    glBindVertexArray(r_state.dyn_vao);
    glBindBuffer(GL_ARRAY_BUFFER, r_state.dyn_vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(vert_count * sizeof(RenderVertex)), verts, GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)vert_count);
}

void r_draw_dynamic_tris(const RenderVertex *verts, size_t vert_count,
                         const StaticMaterial *mat, const float model[4][4]) {
    r_draw_dynamic_tris_tex(verts, vert_count, mat, NULL, model, false);
}

void r_draw_quad_2d(float x, float y, float w, float h,
                    float u0, float v0, float u1, float v1,
                    GPUTexture *tex, const float color[4]) {
    float half_w = 120.0f * r_get_aspect_ratio();
    float x0 = (x - 160.0f) / half_w;
    float x1 = ((x + w) - 160.0f) / half_w;
    float y0 = 1.0f - (y / 120.0f);
    float y1 = 1.0f - ((y + h) / 120.0f);

    RenderVertex quad[6] = {
        {{x0, y0, 0.0f}, {color[0], color[1], color[2], color[3]}, {u0, v0}},
        {{x0, y1, 0.0f}, {color[0], color[1], color[2], color[3]}, {u0, v1}},
        {{x1, y1, 0.0f}, {color[0], color[1], color[2], color[3]}, {u1, v1}},
        {{x0, y0, 0.0f}, {color[0], color[1], color[2], color[3]}, {u0, v0}},
        {{x1, y1, 0.0f}, {color[0], color[1], color[2], color[3]}, {u1, v1}},
        {{x1, y0, 0.0f}, {color[0], color[1], color[2], color[3]}, {u1, v0}},
    };

    StaticMaterial mat;
    memset(&mat, 0, sizeof(mat));
    mat.other_mode_l = FORCE_BL;
    uint32_t shader_id = GL33_OPT_ALPHA;
    if (tex) {
        // TEXEL0 * SHADE
        shader_id |= (GL33_CC_TEXEL0 << 0) | (GL33_CC_0 << 3) | (GL33_CC_SHADE << 6) | (GL33_CC_0 << 9);
        shader_id |= (GL33_CC_TEXEL0 << 12) | (GL33_CC_0 << 15) | (GL33_CC_SHADE << 18) | (GL33_CC_0 << 21);
        shader_id = apply_filter_shader_opt(shader_id, tex);
    } else {
        // SHADE only
        shader_id |= (GL33_CC_SHADE << 9) | (GL33_CC_SHADE << 21);
    }
    bind_texture_with_filter(tex);

    apply_material_gl_state(&mat, true);
    GL33UniformState ubo;
    float id_mat[4][4];
    r_mat4_identity(id_mat);
    fill_uniform_state(&ubo, &mat, id_mat, tex, true);
    gl33_shaders_use(shader_id, &ubo, tex ? tex->linear_filter : false);

    glBindVertexArray(r_state.dyn_vao);
    glBindBuffer(GL_ARRAY_BUFFER, r_state.dyn_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

#endif // RAPI_GL33
