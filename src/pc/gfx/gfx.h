#ifndef SM64_PC_GFX_H
#define SM64_PC_GFX_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * 1. Screen Configuration & Window Manager API
 * ============================================================================ */

#define DESIRED_SCREEN_WIDTH  640
#define DESIRED_SCREEN_HEIGHT 480
#define WAPI_WIN_CENTERPOS    0xFFFFFFFF

typedef bool (*kb_callback_t)(int code);

struct GfxWindowManagerAPI {
    void (*init)(const char *window_title);
    void (*set_keyboard_callbacks)(kb_callback_t on_key_down, kb_callback_t on_key_up, void (*on_all_keys_up)(void));
    void (*main_loop)(void (*run_one_game_iter)(void));
    void (*get_dimensions)(uint32_t *width, uint32_t *height);
    void (*handle_events)(void);
    bool (*start_frame)(void);
    void (*swap_buffers_begin)(void);
    void (*swap_buffers_end)(void);
    double (*get_time)(void);
    void (*shutdown)(void);
};

extern struct GfxWindowManagerAPI gfx_sdl;

struct GfxDimensions {
    uint32_t width, height;
    float aspect_ratio;
};

extern struct GfxDimensions gfx_current_dimensions;

void gfx_init(struct GfxWindowManagerAPI *wapi, void *rapi_unused, const char *window_title);
void gfx_start_frame(void);
void gfx_render_frame(void);
void gfx_render_frame_ex(float alpha);
void gfx_end_frame(void);
void gfx_precache_textures(void);
void gfx_shutdown(void);

/* ============================================================================
 * 2. Static Mesh & Material Format
 * ============================================================================ */

#define SM64_MESH_MAGIC          0x48534D36u /* "6MSH" */
#define SM64_MESH_VERSION        2u

#define SM64_MAT_HAS_CC          (1u << 0)
#define SM64_MAT_HAS_LIGHTS      (1u << 1)
#define SM64_MAT_HAS_TEX         (1u << 2)
#define SM64_MAT_HAS_ENV         (1u << 3)
#define SM64_MAT_HAS_PRIM        (1u << 4)
#define SM64_MAT_HAS_FOG         (1u << 5)
#define SM64_MAT_HAS_STATE_FLAGS (1u << 31)

typedef struct {
    int16_t pos[3];
    int16_t tc[2];
    uint8_t cn[4]; /* color RGBA or normal XYZ + alpha */
} StaticVertex;

typedef struct {
    uint32_t cc_w0;
    uint32_t cc_w1;
    uint32_t geometry_mode;
    uint32_t other_mode_l;
    uint32_t other_mode_h;
    uint16_t tex_scale_s;
    uint16_t tex_scale_t;
    bool tex_on;

    /* Texture descriptor (N64 internal) */
    const void *tex_addr;
    const void *pal_addr;
    uint64_t tex_id_hash;
    uint8_t tex_fmt;
    uint8_t tex_siz;
    uint16_t tex_width;
    uint16_t tex_height;
    uint8_t tex_cms;
    uint8_t tex_cmt;

    /* Material colors & lights */
    uint32_t state_flags;
    uint8_t env_color[4];
    uint8_t prim_color[4];
    uint8_t fog_color[4];
    uint8_t num_lights;
    int8_t light_dirs[2][3];
    uint8_t light_cols[2][3];
    uint8_t ambient_col[3];
    float tex_ofs_s;
    float tex_ofs_t;

    /* Optional second texture (Tile 1 / TEXEL1, e.g. G_CC_TRILERP Peach-Bowser painting) */
    const void *tex1_addr;
    uint8_t tex1_fmt;
    uint8_t tex1_siz;
    uint16_t tex1_width;
    uint16_t tex1_height;
    uint8_t tex1_cms;
    uint8_t tex1_cmt;
} StaticMaterial;

typedef struct {
    uint32_t index_offset;
    uint32_t index_count;
    StaticMaterial material;
} StaticSubMesh;

typedef struct {
    StaticVertex *vertices;
    uint32_t vertex_count;
    uint32_t *indices;
    uint32_t index_count;
    StaticSubMesh *submeshes;
    uint32_t submesh_count;
    float bounds_center[3];
    float bounds_radius;
} StaticMesh;

typedef struct {
    const void *dl_ptr;
    StaticMesh mesh;
    StaticMaterial trailing_mat;
} PrebakedMeshEntry;

extern PrebakedMeshEntry gPrebakedMeshes[];
extern const uint32_t gPrebakedMeshCount;
void gfx_fixup_prebaked_meshes(void);

const PrebakedMeshEntry *gfx_lookup_prebaked_mesh(const void *dl_ptr);

bool dl2mesh_bake(const void *root_dl, StaticMesh *out_mesh);
bool dl2mesh_bake_ex(const void *root_dl, StaticMesh *out_mesh, StaticMaterial *out_trailing_mat);
void dl2mesh_free(StaticMesh *mesh);
bool dl2mesh_save_file(const char *path, const StaticMesh *mesh);
bool dl2mesh_load_file(const char *path, StaticMesh *out_mesh);

/* ============================================================================
 * 3. Renderer Backend API (r_*)
 * ============================================================================ */

typedef struct GPUMesh GPUMesh;
typedef struct GPUTexture GPUTexture;

typedef struct {
    float pos[3];
    float color_or_normal[4];
    float uv[2];
} RenderVertex;

typedef struct {
    float dirs[2][3];
    float cols[2][3];
    float ambient[3];
    uint8_t num_lights;
} RenderLights;

#define R_MESH_FLIP_CULL   0x01
#define R_MESH_NO_LIGHTING 0x02

void r_init(uint32_t width, uint32_t height);
void r_shutdown(void);

void r_begin_frame(uint32_t width, uint32_t height);
void r_begin_frame_clear(uint32_t width, uint32_t height, float r, float g, float b, float a);
void r_clear_color(float r, float g, float b, float a);
void r_flush_batch(void);
void r_resolve_msaa(void);
void r_end_frame(void);

void r_set_camera(const float view[4][4], const float proj[4][4]);
void r_set_lights(const RenderLights *lights);
void r_set_scissor(int x, int y, int w, int h);
void r_set_scissor_2d(int x, int y, int w, int h);
float r_get_aspect_ratio(void);
void r_set_filter_mode(uint32_t mode); /* 0=nearest, 1=linear, 2=three-point N64 */
void r_set_msaa(uint32_t samples);     /* 0/1=off, 2/4/8=MSAA samples */
#ifdef RAPI_D3D11
void r_d3d11_attach_window(void *sdl_window);
void r_d3d11_present(bool vsync);
#endif

GPUTexture *r_upload_texture_n64(const void *data, uint8_t fmt, uint8_t siz,
                                 uint32_t width, uint32_t height,
                                 const void *palette, uint8_t cms, uint8_t cmt,
                                 bool linear_filter);
void r_free_texture(GPUTexture *tex);
void r_precache_external_textures(void);

GPUMesh *r_upload_static_mesh(const StaticMesh *mesh);
void r_free_static_mesh(GPUMesh *mesh);
void r_draw_static_mesh(GPUMesh *mesh, const float model[4][4]);
void r_draw_static_mesh_ex(GPUMesh *mesh, const float model[4][4],
                           bool z_buffer, uint8_t layer, uint8_t flags,
                           const float env_override[4]);
void r_draw_static_mesh_2d(GPUMesh *mesh, const float model[4][4], const float env_override[4]);
void r_reset_mesh_inheritance(void);
void r_apply_trailing_material_state(const StaticMaterial *mat);

void r_draw_dynamic_tris(const RenderVertex *verts, size_t vert_count,
                         const StaticMaterial *mat, const float model[4][4]);
void r_draw_dynamic_tris_tex(const RenderVertex *verts, size_t vert_count,
                             const StaticMaterial *mat, GPUTexture *tex,
                             const float model[4][4], bool is_2d);

void r_draw_quad_2d(float x, float y, float w, float h,
                    float u0, float v0, float u1, float v1,
                    GPUTexture *tex, const float color[4]);

/* ============================================================================
 * 4. Mesh Cache & Render Queue API (mesh_cache_*, rq_*)
 * ============================================================================ */

void mesh_cache_init(void);
void mesh_cache_shutdown(void);
bool mesh_cache_draw_dl(const void *dl_ptr, const float model[4][4]);
bool mesh_cache_draw_dl_ex(const void *dl_ptr, const float model[4][4],
                           bool z_buffer, uint8_t layer, uint8_t flags, const float env_override[4]);
bool mesh_cache_draw_dl_2d(const void *dl_ptr, const float model[4][4], const float env_override[4]);
uint32_t mesh_cache_count(void);
GPUTexture *mesh_cache_get_texture_n64(const void *data, uint8_t fmt, uint8_t siz,
                                       uint32_t w, uint32_t h, const void *pal,
                                       uint8_t cms, uint8_t cmt, bool linear_filter);

void rq_reset(void);
void rq_push_camera(const float view[4][4], const float proj[4][4]);
void rq_push_lights(const RenderLights *lights);
void rq_push_camera_layered(const float view[4][4], const float proj[4][4], uint8_t layer);
void rq_push_lights_layered(const RenderLights *lights, uint8_t layer);
void rq_push_static_mesh(const void *dl_ptr, const float model[4][4], bool z_buffer, uint8_t layer);
void rq_push_static_mesh_env(const void *dl_ptr, const float model[4][4], bool z_buffer, uint8_t layer, const float env_color[4]);
void rq_push_dynamic_tris(const RenderVertex *verts, size_t vert_count,
                          const StaticMaterial *mat, const float model[4][4],
                          const void *tex_data, uint8_t fmt, uint8_t siz,
                          uint32_t tex_w, uint32_t tex_h,
                          uint8_t cms, uint8_t cmt, bool linear_filter);
void rq_push_dynamic_tris_layered(const RenderVertex *verts, size_t vert_count,
                                  const StaticMaterial *mat, const float model[4][4],
                                  const void *tex_data, uint8_t fmt, uint8_t siz,
                                  uint32_t tex_w, uint32_t tex_h,
                                  uint8_t cms, uint8_t cmt, bool linear_filter,
                                  uint8_t layer);
void rq_ml_begin(void);
void rq_ml_end(void);
void rq_set_mesh_env(uint8_t r, uint8_t g, uint8_t b, uint8_t a);
void rq_clear_mesh_env(void);
void rq_set_mesh_flip_cull(bool enable);
void rq_set_mesh_no_lighting(bool enable);
void rq_clear_mesh_state(void);

void rq_push_scissor(int x, int y, int w, int h);
void rq_push_quad_2d(float x, float y, float w, float h,
                     const void *tex_data, uint8_t fmt, uint8_t siz,
                     uint32_t tex_w, uint32_t tex_h, const float color[4]);
void rq_push_quad_2d_ex(float x, float y, float w, float h,
                        float u0, float v0, float u1, float v1,
                        const void *tex_data, uint8_t fmt, uint8_t siz,
                        uint32_t tex_w, uint32_t tex_h,
                        uint8_t cms, uint8_t cmt, bool linear_filter,
                        const float color[4]);
void rq_push_mesh_2d(const void *dl_ptr, const float model[4][4]);
void rq_push_dynamic_tris_2d(const RenderVertex *verts, size_t vert_count,
                             const StaticMaterial *mat, const float model[4][4],
                             const void *tex_data, uint8_t fmt, uint8_t siz,
                             uint32_t tex_w, uint32_t tex_h,
                             uint8_t cms, uint8_t cmt, bool linear_filter);

void rq_2d_mtx_identity(void);
void rq_2d_mtx_push(void);
void rq_2d_mtx_pop(void);
void rq_2d_mtx_translate(bool push, float x, float y, float z);
void rq_2d_mtx_rotate(bool push, float angle_deg, float x, float y, float z);
void rq_2d_mtx_scale(bool push, float x, float y, float z);
void rq_2d_mtx_top(float out[4][4]);
void rq_2d_set_env_color(uint8_t r, uint8_t g, uint8_t b, uint8_t a);
void rq_2d_get_env_color(float out[4]);

void rq_set_clear_color(float r, float g, float b, float a);
void rq_get_clear_color(float out[4]);

#define RQ_TARGET_MID  0x01
#define RQ_TARGET_CURR 0x02
#define RQ_TARGET_BOTH (RQ_TARGET_MID | RQ_TARGET_CURR)

void rq_execute(void);
void rq_execute_ex(float alpha);
void rq_execute_2d(void);
void rq_execute_2d_ex(float alpha);
void rq_commit_frame(void);
void rq_set_target_mask(uint8_t mask);
uint8_t rq_get_target_mask(void);
void rq_set_active_mtx_pair(const float (*mid_mtx)[4], const float (*curr_mtx)[4]);
void rq_push_camera_pair(const float mid_view[4][4], const float mid_proj[4][4],
                         const float curr_view[4][4], const float curr_proj[4][4]);
void rq_push_static_mesh_pair(const void *dl_ptr,
                              const float mid_model[4][4], const float curr_model[4][4],
                              bool z_buffer, uint8_t layer);
void rq_set_interp_scope(uint64_t obj_id, uint64_t node_id);
void rq_skip_interp_this_tick(void);
uint32_t rq_get_count(void);
uint32_t rq_get_culled_count(void);
void rq_set_frustum_culling(bool enabled);

#ifdef __cplusplus
}
#endif

#endif /* SM64_PC_GFX_H */
