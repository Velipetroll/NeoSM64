#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gfx.h"
#include "../platform.h"
#include "../configfile.h"

/* ============================================================================
 * 1. Pre-Baked Mesh Lookup & GPU Mesh/Texture Cache (mesh_cache)
 * ============================================================================ */

#ifndef GFX_BAKER_ONLY

#define MESH_CACHE_MAX     1024
#define MESH_HASH_LEN      2048
#define MESH_HASH_MASK     (MESH_HASH_LEN - 1)
#define PREBAKED_HASH_LEN  8192
#define PREBAKED_HASH_MASK (PREBAKED_HASH_LEN - 1)

static const PrebakedMeshEntry *s_prebaked_table[PREBAKED_HASH_LEN];
static bool s_prebaked_initialized = false;

static size_t prebaked_ptr_hash(const void *p) {
    uintptr_t v = (uintptr_t)p;
    return ((v >> 4) ^ (v >> 13) ^ (v >> 21)) & PREBAKED_HASH_MASK;
}

#ifdef GFX_STANDALONE_TEST
static PrebakedMeshEntry s_test_baked_entries[64];
static uint32_t s_test_baked_count = 0;
#endif

const PrebakedMeshEntry *gfx_lookup_prebaked_mesh(const void *dl_ptr) {
    if (!dl_ptr) return NULL;
#ifdef GFX_STANDALONE_TEST
    for (uint32_t i = 0; i < s_test_baked_count; i++) {
        if (s_test_baked_entries[i].dl_ptr == dl_ptr) {
            return &s_test_baked_entries[i];
        }
    }
    if (s_test_baked_count < 64) {
        PrebakedMeshEntry *e = &s_test_baked_entries[s_test_baked_count++];
        e->dl_ptr = dl_ptr;
        dl2mesh_bake_ex(dl_ptr, &e->mesh, &e->trailing_mat);
        return e;
    }
    return NULL;
#else
    if (!s_prebaked_initialized) {
        memset(s_prebaked_table, 0, sizeof(s_prebaked_table));
        for (uint32_t i = 0; i < gPrebakedMeshCount; i++) {
            const void *p = gPrebakedMeshes[i].dl_ptr;
            if (!p) continue;
            size_t slot = prebaked_ptr_hash(p);
            while (s_prebaked_table[slot] != NULL) {
                slot = (slot + 1) & PREBAKED_HASH_MASK;
            }
            s_prebaked_table[slot] = &gPrebakedMeshes[i];
        }
        s_prebaked_initialized = true;
    }
    size_t slot = prebaked_ptr_hash(dl_ptr);
    while (s_prebaked_table[slot] != NULL) {
        if (s_prebaked_table[slot]->dl_ptr == dl_ptr) {
            return s_prebaked_table[slot];
        }
        slot = (slot + 1) & PREBAKED_HASH_MASK;
    }
    return NULL;
#endif
}

typedef struct MeshCacheNode {
    struct MeshCacheNode *next;
    const void *dl_ptr;
    GPUMesh *gpu_mesh;
    StaticMaterial trailing_mat;
    bool empty_mesh;
} MeshCacheNode;

static struct {
    MeshCacheNode *buckets[MESH_HASH_LEN];
    MeshCacheNode pool[MESH_CACHE_MAX];
    uint32_t count;
} cache_state;

typedef struct Tex2DNode {
    struct Tex2DNode *next;
    const void *data;
    const void *pal;
    uint8_t fmt, siz, cms, cmt;
    bool linear_filter;
    uint32_t w, h;
    GPUTexture *tex;
} Tex2DNode;

static struct {
    Tex2DNode *buckets[MESH_HASH_LEN];
    Tex2DNode pool[MESH_CACHE_MAX];
    uint32_t count;
} tex2d_cache;

static size_t ptr_hash(const void *p) {
    uintptr_t v = (uintptr_t)p;
    return ((v >> 4) ^ (v >> 13)) & MESH_HASH_MASK;
}

void mesh_cache_init(void) {
    memset(&cache_state, 0, sizeof(cache_state));
    memset(&tex2d_cache, 0, sizeof(tex2d_cache));
}

void mesh_cache_shutdown(void) {
    for (uint32_t i = 0; i < cache_state.count; i++) {
        if (cache_state.pool[i].gpu_mesh) {
            r_free_static_mesh(cache_state.pool[i].gpu_mesh);
        }
    }
    for (uint32_t i = 0; i < tex2d_cache.count; i++) {
        if (tex2d_cache.pool[i].tex) {
            r_free_texture(tex2d_cache.pool[i].tex);
        }
    }
    memset(&cache_state, 0, sizeof(cache_state));
    memset(&tex2d_cache, 0, sizeof(tex2d_cache));
}

GPUTexture *mesh_cache_get_texture_n64(const void *data, uint8_t fmt, uint8_t siz,
                                       uint32_t w, uint32_t h, const void *pal,
                                       uint8_t cms, uint8_t cmt, bool linear_filter) {
    if (!data) return NULL;
    size_t b = ptr_hash(data);
    Tex2DNode *n = tex2d_cache.buckets[b];
    while (n) {
        if (n->data == data && n->pal == pal && n->fmt == fmt && n->siz == siz &&
            n->w == w && n->h == h && n->cms == cms && n->cmt == cmt &&
            n->linear_filter == linear_filter) {
            return n->tex;
        }
        n = n->next;
    }
    if (tex2d_cache.count >= MESH_CACHE_MAX) {
        return NULL;
    }
    n = &tex2d_cache.pool[tex2d_cache.count++];
    n->data = data;
    n->pal = pal;
    n->fmt = fmt;
    n->siz = siz;
    n->cms = cms;
    n->cmt = cmt;
    n->linear_filter = linear_filter;
    n->w = w;
    n->h = h;
    n->tex = r_upload_texture_n64(data, fmt, siz, w, h, pal, cms, cmt, linear_filter);
    n->next = tex2d_cache.buckets[b];
    tex2d_cache.buckets[b] = n;
    return n->tex;
}

static bool mesh_cache_draw_dl_internal(const void *dl_ptr, const float model[4][4],
                                        bool is_2d, bool z_buffer, uint8_t layer,
                                        uint8_t flags, const float env_override[4]) {
    if (!dl_ptr) return false;

    size_t h = ptr_hash(dl_ptr);
    MeshCacheNode *node = cache_state.buckets[h];
    while (node) {
        if (node->dl_ptr == dl_ptr) {
            if (node->gpu_mesh) {
                if (is_2d) r_draw_static_mesh_2d(node->gpu_mesh, model, env_override);
                else r_draw_static_mesh_ex(node->gpu_mesh, model, z_buffer, layer, flags, env_override);
            }
            if (!is_2d) {
                r_apply_trailing_material_state(&node->trailing_mat);
            }
            return true;
        }
        node = node->next;
    }

    if (cache_state.count >= MESH_CACHE_MAX) {
        mesh_cache_shutdown();
    }

    const PrebakedMeshEntry *pre = gfx_lookup_prebaked_mesh(dl_ptr);
    if (pre) {
        node = &cache_state.pool[cache_state.count++];
        node->dl_ptr = dl_ptr;
        node->trailing_mat = pre->trailing_mat;
        if (pre->mesh.index_count > 0) {
            node->gpu_mesh = r_upload_static_mesh(&pre->mesh);
            node->empty_mesh = (node->gpu_mesh == NULL);
        } else {
            node->gpu_mesh = NULL;
            node->empty_mesh = true;
        }
    } else {
#ifdef GFX_STANDALONE_TEST
        StaticMesh sm;
        StaticMaterial trailing_mat;
        if (!dl2mesh_bake_ex(dl_ptr, &sm, &trailing_mat)) {
            return false;
        }
        node = &cache_state.pool[cache_state.count++];
        node->dl_ptr = dl_ptr;
        node->trailing_mat = trailing_mat;
        if (sm.index_count > 0) {
            node->gpu_mesh = r_upload_static_mesh(&sm);
            node->empty_mesh = (node->gpu_mesh == NULL);
        } else {
            node->gpu_mesh = NULL;
            node->empty_mesh = true;
        }
        dl2mesh_free(&sm);
#else
        return false;
#endif
    }

    node->next = cache_state.buckets[h];
    cache_state.buckets[h] = node;

    if (node->gpu_mesh) {
        if (is_2d) r_draw_static_mesh_2d(node->gpu_mesh, model, env_override);
        else r_draw_static_mesh_ex(node->gpu_mesh, model, z_buffer, layer, flags, env_override);
    }
    if (!is_2d) {
        r_apply_trailing_material_state(&node->trailing_mat);
    }
    return true;
}

bool mesh_cache_draw_dl(const void *dl_ptr, const float model[4][4]) {
    return mesh_cache_draw_dl_internal(dl_ptr, model, false, true, 1, 0, NULL);
}

bool mesh_cache_draw_dl_ex(const void *dl_ptr, const float model[4][4],
                           bool z_buffer, uint8_t layer, uint8_t flags, const float env_override[4]) {
    return mesh_cache_draw_dl_internal(dl_ptr, model, false, z_buffer, layer, flags, env_override);
}

bool mesh_cache_draw_dl_2d(const void *dl_ptr, const float model[4][4], const float env_override[4]) {
    return mesh_cache_draw_dl_internal(dl_ptr, model, true, false, 0, 0, env_override);
}

uint32_t mesh_cache_count(void) {
    return cache_state.count;
}

/* ============================================================================
 * 3. Render Queue (render_queue)
 * ============================================================================ */

#define RQ_MAX_CMDS       4096
#define RQ_MAX_2D_CMDS    2048
#define RQ_MAX_DYN_VERTS  16384
#define RQ_2D_MTX_STACK   16

typedef enum {
    RQ_CMD_SET_CAMERA = 0,
    RQ_CMD_SET_LIGHTS,
    RQ_CMD_DRAW_STATIC_MESH,
    RQ_CMD_DRAW_DYNAMIC_TRIS
} RQCmdType;

typedef struct {
    uint32_t vert_offset;
    uint32_t vert_count;
    StaticMaterial mat;
    float model[4][4];
    bool has_model;
    const void *tex_data;
    uint8_t fmt, siz;
    uint32_t tex_w, tex_h;
    uint8_t cms, cmt;
    bool linear_filter;
} RQDynTrisData;

typedef struct {
    RQCmdType type;
    uint16_t obj_group;
    union {
        struct {
            float view[4][4];
            float proj[4][4];
        } cam;
        RenderLights lights;
        struct {
            const void *dl_ptr;
            float model[4][4];
            bool z_buffer;
            uint8_t layer;
            uint8_t flags;
            float env_color[4];
            bool has_env;
        } mesh;
        RQDynTrisData dyn;
    } data;
} RQCmd;

typedef enum {
    RQ_2D_SCISSOR = 0,
    RQ_2D_QUAD,
    RQ_2D_MESH,
    RQ_2D_DYNAMIC_TRIS
} RQ2DCmdType;

typedef struct {
    RQ2DCmdType type;
    union {
        struct {
            int x, y, w, h;
        } scissor;
        struct {
            float x, y, w, h;
            float u0, v0, u1, v1;
            const void *tex_data;
            uint8_t fmt, siz;
            uint32_t tex_w, tex_h;
            uint8_t cms, cmt;
            bool linear_filter;
            float color[4];
        } quad;
        struct {
            const void *dl_ptr;
            float model[4][4];
            float env_color[4];
            bool has_env;
        } mesh;
        RQDynTrisData dyn;
    } data;
} RQ2DCmd;

static RQCmd rq_cmds[RQ_MAX_CMDS];
static uint32_t rq_count = 0;

static RQ2DCmd rq_2d_cmds[RQ_MAX_2D_CMDS];
static uint32_t rq_2d_count = 0;

static RenderVertex rq_dyn_verts[RQ_MAX_DYN_VERTS];
static uint32_t rq_dyn_vert_count = 0;

static float rq_2d_stack[RQ_2D_MTX_STACK][4][4];
static uint32_t rq_2d_sp = 0;
static float rq_2d_env[4] = {1.0f, 1.0f, 1.0f, 1.0f};
static bool rq_2d_env_set = false;
static float rq_clear_col[4] = {0.0f, 0.0f, 0.0f, 1.0f};

static RQCmd rq_ml_pool[RQ_MAX_CMDS];
static int32_t rq_ml_next[RQ_MAX_CMDS];
static int32_t rq_ml_head[8];
static int32_t rq_ml_tail[8];
static uint32_t rq_ml_count = 0;
static bool rq_ml_active = false;
static float rq_mesh_env[4] = {1.0f, 1.0f, 1.0f, 1.0f};
static bool rq_mesh_has_env = false;
static uint8_t rq_mesh_flags = 0;
static uint16_t rq_obj_group = 0;

static void rq_mat4_ident(float m[4][4]) {
    memset(m, 0, 16 * sizeof(float));
    m[0][0] = m[1][1] = m[2][2] = m[3][3] = 1.0f;
}

static void rq_mat4_mul(float res[4][4], const float a[4][4], const float b[4][4]) {
    float tmp[4][4];
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            tmp[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j] + a[i][3] * b[3][j];
        }
    }
    memcpy(res, tmp, sizeof(tmp));
}

void rq_reset(void) {
    rq_count = 0;
    rq_2d_count = 0;
    rq_dyn_vert_count = 0;
    rq_2d_sp = 0;
    rq_mat4_ident(rq_2d_stack[0]);
    rq_2d_env[0] = rq_2d_env[1] = rq_2d_env[2] = rq_2d_env[3] = 1.0f;
    rq_2d_env_set = false;
    rq_clear_col[0] = rq_clear_col[1] = rq_clear_col[2] = 0.0f;
    rq_clear_col[3] = 1.0f;
    rq_ml_active = false;
    rq_ml_count = 0;
    rq_mesh_has_env = false;
    rq_mesh_flags = 0;
    rq_obj_group = 0;
}

void rq_set_clear_color(float r, float g, float b, float a) {
    rq_clear_col[0] = r;
    rq_clear_col[1] = g;
    rq_clear_col[2] = b;
    rq_clear_col[3] = a;
}

void rq_get_clear_color(float out[4]) {
    if (!out) return;
    memcpy(out, rq_clear_col, sizeof(rq_clear_col));
}

void rq_2d_mtx_identity(void) {
    rq_2d_sp = 0;
    rq_mat4_ident(rq_2d_stack[0]);
}

void rq_2d_mtx_push(void) {
    if (rq_2d_sp + 1 < RQ_2D_MTX_STACK) {
        memcpy(rq_2d_stack[rq_2d_sp + 1], rq_2d_stack[rq_2d_sp], sizeof(rq_2d_stack[0]));
        rq_2d_sp++;
    }
}

void rq_2d_mtx_pop(void) {
    if (rq_2d_sp > 0) {
        rq_2d_sp--;
    }
}

static void rq_2d_mtx_apply(bool push, const float m[4][4]) {
    if (push) {
        rq_2d_mtx_push();
    }
    rq_mat4_mul(rq_2d_stack[rq_2d_sp], m, rq_2d_stack[rq_2d_sp]);
}

void rq_2d_mtx_translate(bool push, float x, float y, float z) {
    float m[4][4];
    rq_mat4_ident(m);
    m[3][0] = x; m[3][1] = y; m[3][2] = z;
    rq_2d_mtx_apply(push, m);
}

void rq_2d_mtx_rotate(bool push, float angle_deg, float x, float y, float z) {
    float len = sqrtf(x * x + y * y + z * z);
    float m[4][4];
    rq_mat4_ident(m);
    if (len > 0.00001f) {
        x /= len; y /= len; z /= len;
        float rad = angle_deg * (3.14159265358979323846f / 180.0f);
        float c = cosf(rad);
        float s = sinf(rad);
        float omc = 1.0f - c;
        m[0][0] = x * x * omc + c;     m[0][1] = x * y * omc + z * s; m[0][2] = x * z * omc - y * s;
        m[1][0] = x * y * omc - z * s; m[1][1] = y * y * omc + c;     m[1][2] = y * z * omc + x * s;
        m[2][0] = x * z * omc + y * s; m[2][1] = y * z * omc - x * s; m[2][2] = z * z * omc + c;
    }
    rq_2d_mtx_apply(push, m);
}

void rq_2d_mtx_scale(bool push, float x, float y, float z) {
    float m[4][4];
    rq_mat4_ident(m);
    m[0][0] = x; m[1][1] = y; m[2][2] = z;
    rq_2d_mtx_apply(push, m);
}

void rq_2d_mtx_top(float out[4][4]) {
    memcpy(out, rq_2d_stack[rq_2d_sp], sizeof(rq_2d_stack[0]));
}

void rq_2d_set_env_color(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    rq_2d_env[0] = r / 255.0f;
    rq_2d_env[1] = g / 255.0f;
    rq_2d_env[2] = b / 255.0f;
    rq_2d_env[3] = a / 255.0f;
    rq_2d_env_set = true;
}

void rq_2d_get_env_color(float out[4]) {
    memcpy(out, rq_2d_env, sizeof(rq_2d_env));
}

static uint32_t rq_alloc_dyn_verts(const RenderVertex *verts, size_t vert_count) {
    if (!verts || vert_count == 0 || rq_dyn_vert_count + vert_count > RQ_MAX_DYN_VERTS) {
        return UINT32_MAX;
    }
    uint32_t off = rq_dyn_vert_count;
    memcpy(&rq_dyn_verts[off], verts, vert_count * sizeof(RenderVertex));
    rq_dyn_vert_count += (uint32_t)vert_count;
    return off;
}

static void rq_fill_dyn_data(RQDynTrisData *d, uint32_t off, size_t vert_count,
                             const StaticMaterial *mat, const float model[4][4],
                             const void *tex_data, uint8_t fmt, uint8_t siz,
                             uint32_t tex_w, uint32_t tex_h,
                             uint8_t cms, uint8_t cmt, bool linear_filter) {
    d->vert_offset = off;
    d->vert_count = (uint32_t)vert_count;
    d->mat = *mat;
    if (model) {
        memcpy(d->model, model, sizeof(d->model));
        d->has_model = true;
    } else {
        memset(d->model, 0, sizeof(d->model));
        d->model[0][0] = d->model[1][1] = d->model[2][2] = d->model[3][3] = 1.0f;
        d->has_model = false;
    }
    d->tex_data = tex_data;
    d->fmt = fmt;
    d->siz = siz;
    d->tex_w = tex_w;
    d->tex_h = tex_h;
    d->cms = cms;
    d->cmt = cmt;
    d->linear_filter = linear_filter;
}

void rq_push_camera(const float view[4][4], const float proj[4][4]) {
    if (rq_count >= RQ_MAX_CMDS) return;
    rq_obj_group++;
    RQCmd *c = &rq_cmds[rq_count++];
    c->type = RQ_CMD_SET_CAMERA;
    c->obj_group = rq_obj_group;
    memcpy(c->data.cam.view, view, sizeof(c->data.cam.view));
    memcpy(c->data.cam.proj, proj, sizeof(c->data.cam.proj));
}

void rq_push_lights(const RenderLights *lights) {
    if (!lights || rq_count >= RQ_MAX_CMDS) return;
    RQCmd *c = &rq_cmds[rq_count++];
    c->type = RQ_CMD_SET_LIGHTS;
    c->obj_group = rq_obj_group;
    c->data.lights = *lights;
}

static RQCmd *rq_alloc_3d_cmd(uint8_t layer);

void rq_push_camera_layered(const float view[4][4], const float proj[4][4], uint8_t layer) {
    rq_obj_group++;
    RQCmd *c = rq_alloc_3d_cmd(layer);
    if (!c) return;
    c->type = RQ_CMD_SET_CAMERA;
    memcpy(c->data.cam.view, view, sizeof(c->data.cam.view));
    memcpy(c->data.cam.proj, proj, sizeof(c->data.cam.proj));
}

void rq_push_lights_layered(const RenderLights *lights, uint8_t layer) {
    if (!lights) return;
    RQCmd *c = rq_alloc_3d_cmd(layer);
    if (!c) return;
    c->type = RQ_CMD_SET_LIGHTS;
    c->data.lights = *lights;
}

static RQCmd *rq_alloc_3d_cmd(uint8_t layer) {
    if (rq_ml_active) {
        if (rq_ml_count >= RQ_MAX_CMDS) return NULL;
        uint8_t l = (layer < 8) ? layer : 7;
        int32_t idx = (int32_t)(rq_ml_count++);
        rq_ml_next[idx] = -1;
        if (rq_ml_head[l] < 0) {
            rq_ml_head[l] = idx;
            rq_ml_tail[l] = idx;
        } else {
            rq_ml_next[rq_ml_tail[l]] = idx;
            rq_ml_tail[l] = idx;
        }
        rq_ml_pool[idx].obj_group = rq_obj_group;
        return &rq_ml_pool[idx];
    }
    if (rq_count >= RQ_MAX_CMDS) return NULL;
    RQCmd *c = &rq_cmds[rq_count++];
    c->obj_group = rq_obj_group;
    return c;
}

void rq_ml_begin(void) {
    rq_ml_active = true;
    rq_ml_count = 0;
    for (int i = 0; i < 8; i++) {
        rq_ml_head[i] = -1;
        rq_ml_tail[i] = -1;
    }
}

void rq_ml_end(void) {
    if (!rq_ml_active) return;
    rq_ml_active = false;
    for (int l = 0; l < 8; l++) {
        int32_t idx = rq_ml_head[l];
        while (idx >= 0) {
            if (rq_count < RQ_MAX_CMDS) {
                rq_cmds[rq_count++] = rq_ml_pool[idx];
            }
            idx = rq_ml_next[idx];
        }
    }
    rq_ml_count = 0;
}

void rq_set_mesh_env(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    rq_mesh_env[0] = r / 255.0f;
    rq_mesh_env[1] = g / 255.0f;
    rq_mesh_env[2] = b / 255.0f;
    rq_mesh_env[3] = a / 255.0f;
    rq_mesh_has_env = true;
}

void rq_clear_mesh_env(void) {
    rq_mesh_has_env = false;
}

void rq_set_mesh_flip_cull(bool enable) {
    if (enable) rq_mesh_flags |= R_MESH_FLIP_CULL;
    else rq_mesh_flags &= ~R_MESH_FLIP_CULL;
}

void rq_set_mesh_no_lighting(bool enable) {
    if (enable) rq_mesh_flags |= R_MESH_NO_LIGHTING;
    else rq_mesh_flags &= ~R_MESH_NO_LIGHTING;
}

void rq_clear_mesh_state(void) {
    rq_mesh_has_env = false;
    rq_mesh_flags = 0;
    rq_obj_group++;
}

void rq_push_static_mesh_env(const void *dl_ptr, const float model[4][4], bool z_buffer,
                             uint8_t layer, const float env_color[4]) {
    if (!dl_ptr) return;
    RQCmd *c = rq_alloc_3d_cmd(layer);
    if (!c) return;
    c->type = RQ_CMD_DRAW_STATIC_MESH;
    c->data.mesh.dl_ptr = dl_ptr;
    memcpy(c->data.mesh.model, model, sizeof(c->data.mesh.model));
    c->data.mesh.z_buffer = z_buffer;
    c->data.mesh.layer = layer;
    c->data.mesh.flags = rq_mesh_flags;
    if (env_color) {
        memcpy(c->data.mesh.env_color, env_color, sizeof(c->data.mesh.env_color));
        c->data.mesh.has_env = true;
    } else if (rq_mesh_has_env) {
        memcpy(c->data.mesh.env_color, rq_mesh_env, sizeof(c->data.mesh.env_color));
        c->data.mesh.has_env = true;
    } else {
        c->data.mesh.has_env = false;
    }
}

void rq_push_static_mesh(const void *dl_ptr, const float model[4][4], bool z_buffer, uint8_t layer) {
    rq_push_static_mesh_env(dl_ptr, model, z_buffer, layer, NULL);
}

void rq_push_dynamic_tris_layered(const RenderVertex *verts, size_t vert_count,
                                  const StaticMaterial *mat, const float model[4][4],
                                  const void *tex_data, uint8_t fmt, uint8_t siz,
                                  uint32_t tex_w, uint32_t tex_h,
                                  uint8_t cms, uint8_t cmt, bool linear_filter, uint8_t layer) {
    if (!mat) return;
    uint32_t off = rq_alloc_dyn_verts(verts, vert_count);
    if (off == UINT32_MAX) return;
    RQCmd *c = rq_alloc_3d_cmd(layer);
    if (!c) return;
    c->type = RQ_CMD_DRAW_DYNAMIC_TRIS;
    rq_fill_dyn_data(&c->data.dyn, off, vert_count, mat, model,
                     tex_data, fmt, siz, tex_w, tex_h, cms, cmt, linear_filter);
}

void rq_push_dynamic_tris(const RenderVertex *verts, size_t vert_count,
                          const StaticMaterial *mat, const float model[4][4],
                          const void *tex_data, uint8_t fmt, uint8_t siz,
                          uint32_t tex_w, uint32_t tex_h,
                          uint8_t cms, uint8_t cmt, bool linear_filter) {
    rq_push_dynamic_tris_layered(verts, vert_count, mat, model,
                                 tex_data, fmt, siz, tex_w, tex_h,
                                 cms, cmt, linear_filter, 1);
}

void rq_push_scissor(int x, int y, int w, int h) {
    if (rq_2d_count >= RQ_MAX_2D_CMDS) return;
    RQ2DCmd *c = &rq_2d_cmds[rq_2d_count++];
    c->type = RQ_2D_SCISSOR;
    c->data.scissor.x = x;
    c->data.scissor.y = y;
    c->data.scissor.w = w;
    c->data.scissor.h = h;
}

void rq_push_quad_2d_ex(float x, float y, float w, float h,
                        float u0, float v0, float u1, float v1,
                        const void *tex_data, uint8_t fmt, uint8_t siz,
                        uint32_t tex_w, uint32_t tex_h,
                        uint8_t cms, uint8_t cmt, bool linear_filter,
                        const float color[4]) {
    if (rq_2d_count >= RQ_MAX_2D_CMDS) return;
    RQ2DCmd *c = &rq_2d_cmds[rq_2d_count++];
    c->type = RQ_2D_QUAD;
    c->data.quad.x = x; c->data.quad.y = y; c->data.quad.w = w; c->data.quad.h = h;
    c->data.quad.u0 = u0; c->data.quad.v0 = v0; c->data.quad.u1 = u1; c->data.quad.v1 = v1;
    c->data.quad.tex_data = tex_data;
    c->data.quad.fmt = fmt;
    c->data.quad.siz = siz;
    c->data.quad.tex_w = tex_w;
    c->data.quad.tex_h = tex_h;
    c->data.quad.cms = cms;
    c->data.quad.cmt = cmt;
    c->data.quad.linear_filter = linear_filter;
    memcpy(c->data.quad.color, color, sizeof(c->data.quad.color));
}

void rq_push_quad_2d(float x, float y, float w, float h,
                     const void *tex_data, uint8_t fmt, uint8_t siz,
                     uint32_t tex_w, uint32_t tex_h, const float color[4]) {
    float u1 = tex_data ? (float)tex_w : 1.0f;
    float v1 = tex_data ? (float)tex_h : 1.0f;
    rq_push_quad_2d_ex(x, y, w, h, 0.0f, 0.0f, u1, v1,
                       tex_data, fmt, siz, tex_w, tex_h, 0, 0, false, color);
}

void rq_push_mesh_2d(const void *dl_ptr, const float model[4][4]) {
    if (!dl_ptr || rq_2d_count >= RQ_MAX_2D_CMDS) return;
    RQ2DCmd *c = &rq_2d_cmds[rq_2d_count++];
    c->type = RQ_2D_MESH;
    c->data.mesh.dl_ptr = dl_ptr;
    if (model) {
        memcpy(c->data.mesh.model, model, sizeof(c->data.mesh.model));
    } else {
        memcpy(c->data.mesh.model, rq_2d_stack[rq_2d_sp], sizeof(c->data.mesh.model));
    }
    memcpy(c->data.mesh.env_color, rq_2d_env, sizeof(c->data.mesh.env_color));
    c->data.mesh.has_env = rq_2d_env_set;
}

void rq_push_dynamic_tris_2d(const RenderVertex *verts, size_t vert_count,
                             const StaticMaterial *mat, const float model[4][4],
                             const void *tex_data, uint8_t fmt, uint8_t siz,
                             uint32_t tex_w, uint32_t tex_h,
                             uint8_t cms, uint8_t cmt, bool linear_filter) {
    if (!mat || rq_2d_count >= RQ_MAX_2D_CMDS) return;
    uint32_t off = rq_alloc_dyn_verts(verts, vert_count);
    if (off == UINT32_MAX) return;
    RQ2DCmd *c = &rq_2d_cmds[rq_2d_count++];
    c->type = RQ_2D_DYNAMIC_TRIS;
    rq_fill_dyn_data(&c->data.dyn, off, vert_count, mat, model,
                     tex_data, fmt, siz, tex_w, tex_h, cms, cmt, linear_filter);
}

static void rq_exec_dyn(const RQDynTrisData *d, bool is_2d) {
    GPUTexture *tex = NULL;
    if (d->tex_data) {
        tex = mesh_cache_get_texture_n64(d->tex_data, d->fmt, d->siz,
                                         d->tex_w, d->tex_h, NULL,
                                         d->cms, d->cmt, d->linear_filter);
    }
    r_draw_dynamic_tris_tex(&rq_dyn_verts[d->vert_offset], d->vert_count,
                            &d->mat, tex, d->has_model ? d->model : NULL, is_2d);
}

void rq_execute(void) {
    uint16_t cur_group = UINT16_MAX;
    for (uint32_t i = 0; i < rq_count; i++) {
        const RQCmd *c = &rq_cmds[i];
        if (c->obj_group != cur_group) {
            r_reset_mesh_inheritance();
            cur_group = c->obj_group;
        }
        switch (c->type) {
            case RQ_CMD_SET_CAMERA:
                r_reset_mesh_inheritance();
                r_set_camera(c->data.cam.view, c->data.cam.proj);
                break;
            case RQ_CMD_SET_LIGHTS:
                r_set_lights(&c->data.lights);
                break;
            case RQ_CMD_DRAW_STATIC_MESH:
                mesh_cache_draw_dl_ex(c->data.mesh.dl_ptr, c->data.mesh.model,
                                      c->data.mesh.z_buffer, c->data.mesh.layer,
                                      c->data.mesh.flags,
                                      c->data.mesh.has_env ? c->data.mesh.env_color : NULL);
                break;
            case RQ_CMD_DRAW_DYNAMIC_TRIS:
                rq_exec_dyn(&c->data.dyn, false);
                break;
        }
    }
}

void rq_execute_2d(void) {
    if (rq_2d_count == 0) return;

    float ortho_view[4][4] = {
        {1.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 0.0f, 1.0f},
    };
    float half_w = 120.0f * r_get_aspect_ratio();
    float left = 160.0f - half_w;
    float right = 160.0f + half_w;
    float width = right - left;
    float ortho_proj[4][4] = {
        { 2.0f / width,             0.0f,           0.0f, 0.0f},
        { 0.0f,                     2.0f / 240.0f,  0.0f, 0.0f},
        { 0.0f,                     0.0f,          -0.1f, 0.0f},
        {-(right + left) / width,  -1.0f,           0.0f, 1.0f},
    };
    r_set_camera(ortho_view, ortho_proj);

    for (uint32_t i = 0; i < rq_2d_count; i++) {
        const RQ2DCmd *c = &rq_2d_cmds[i];
        switch (c->type) {
            case RQ_2D_SCISSOR:
                r_set_scissor_2d(c->data.scissor.x, c->data.scissor.y,
                                 c->data.scissor.w, c->data.scissor.h);
                break;
            case RQ_2D_QUAD: {
                GPUTexture *tex = NULL;
                if (c->data.quad.tex_data) {
                    tex = mesh_cache_get_texture_n64(c->data.quad.tex_data, c->data.quad.fmt, c->data.quad.siz,
                                                     c->data.quad.tex_w, c->data.quad.tex_h, NULL,
                                                     c->data.quad.cms, c->data.quad.cmt, c->data.quad.linear_filter);
                }
                r_draw_quad_2d(c->data.quad.x, c->data.quad.y, c->data.quad.w, c->data.quad.h,
                               c->data.quad.u0, c->data.quad.v0, c->data.quad.u1, c->data.quad.v1,
                               tex, c->data.quad.color);
                break;
            }
            case RQ_2D_MESH:
                mesh_cache_draw_dl_2d(c->data.mesh.dl_ptr, c->data.mesh.model,
                                      c->data.mesh.has_env ? c->data.mesh.env_color : NULL);
                break;
            case RQ_2D_DYNAMIC_TRIS:
                rq_exec_dyn(&c->data.dyn, true);
                break;
        }
    }
    r_set_scissor_2d(0, 0, 0, 0);
}

uint32_t rq_get_count(void) {
    return rq_count;
}

/* ============================================================================
 * 4. Frame Lifecycle Coordinator (gfx_pc)
 * ============================================================================ */

#ifndef GFX_STANDALONE_TEST

struct GfxDimensions gfx_current_dimensions;
static struct GfxWindowManagerAPI *gfx_wapi = NULL;
static bool dropped_frame = false;

void gfx_get_dimensions(uint32_t *width, uint32_t *height) {
    gfx_wapi->get_dimensions(width, height);
}

void gfx_precache_textures(void) {
    // Only internal N64 textures are loaded on demand
}

void gfx_init(struct GfxWindowManagerAPI *wapi, void *rapi_unused, const char *window_title) {
    (void)rapi_unused;
    gfx_wapi = wapi;
    gfx_wapi->init(window_title);

    uint32_t init_w = DESIRED_SCREEN_WIDTH;
    uint32_t init_h = DESIRED_SCREEN_HEIGHT;
    gfx_wapi->get_dimensions(&init_w, &init_h);
    if (init_w == 0) init_w = DESIRED_SCREEN_WIDTH;
    if (init_h == 0) init_h = DESIRED_SCREEN_HEIGHT;

    r_init(init_w, init_h);
    r_set_filter_mode(configFiltering);
    mesh_cache_init();
    rq_reset();

    gfx_current_dimensions.width = init_w;
    gfx_current_dimensions.height = init_h;
    gfx_current_dimensions.aspect_ratio = (float)init_w / (float)init_h;
}

void gfx_start_frame(void) {
    r_set_filter_mode(configFiltering);
    gfx_wapi->handle_events();
    gfx_wapi->get_dimensions(&gfx_current_dimensions.width, &gfx_current_dimensions.height);
    if (gfx_current_dimensions.height == 0) {
        gfx_current_dimensions.height = 1;
    }
    gfx_current_dimensions.aspect_ratio = (float)gfx_current_dimensions.width / (float)gfx_current_dimensions.height;
}

void gfx_render_frame(void) {
    if (!gfx_wapi->start_frame()) {
        dropped_frame = true;
        return;
    }
    dropped_frame = false;

    r_begin_frame(gfx_current_dimensions.width, gfx_current_dimensions.height);
    float clear_col[4];
    rq_get_clear_color(clear_col);
    if (clear_col[0] != 0.0f || clear_col[1] != 0.0f || clear_col[2] != 0.0f || clear_col[3] != 1.0f) {
        r_clear_color(clear_col[0], clear_col[1], clear_col[2], clear_col[3]);
    }

    rq_execute();
    rq_execute_2d();
    rq_reset();

    gfx_wapi->swap_buffers_begin();
}

void gfx_end_frame(void) {
    if (!dropped_frame) {
        r_end_frame();
        gfx_wapi->swap_buffers_end();
    }
}

void gfx_shutdown(void) {
    mesh_cache_shutdown();
    r_shutdown();

    if (gfx_wapi) {
        if (gfx_wapi->shutdown) gfx_wapi->shutdown();
        gfx_wapi = NULL;
    }
}

#endif /* !GFX_STANDALONE_TEST */
#endif /* !GFX_BAKER_ONLY */
