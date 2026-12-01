#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gfx.h"
#include "../platform.h"
#include "../configfile.h"
#if !defined(GFX_BAKER_ONLY) && !defined(GFX_STANDALONE_TEST)
#include "../perf_profiler.h"
#ifdef _WIN32
#include "dxgi_present.h"
#endif
#endif

/* ============================================================================
 * 1. Pre-Baked Mesh Lookup & GPU Mesh/Texture Cache (mesh_cache)
 * ============================================================================ */

#ifndef GFX_BAKER_ONLY

#define MESH_CACHE_MAX     4096
#define MESH_HASH_LEN      8192
#define MESH_HASH_MASK     (MESH_HASH_LEN - 1)
#define PREBAKED_HASH_LEN  8192
#define PREBAKED_HASH_MASK (PREBAKED_HASH_LEN - 1)

#ifndef GFX_STANDALONE_TEST
static const PrebakedMeshEntry *s_prebaked_table[PREBAKED_HASH_LEN];
static bool s_prebaked_initialized = false;

static size_t prebaked_ptr_hash(const void *p) {
    uint64_t x = (uint64_t)(uintptr_t)p;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return (size_t)((x ^ (x >> 31)) & PREBAKED_HASH_MASK);
}
#endif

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
        gfx_fixup_prebaked_meshes();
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
    float bounds_center[3];
    float bounds_radius;
    bool empty_mesh;
} MeshCacheNode;

typedef struct {
    float a, b, c, d;
} FrustumPlane;

static FrustumPlane s_frustum[6];
static bool s_has_frustum = false;
static bool s_frustum_culling_enabled = true;
static uint32_t s_culled_count = 0;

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
    uint64_t x = (uint64_t)(uintptr_t)p;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return (size_t)((x ^ (x >> 31)) & MESH_HASH_MASK);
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

static bool sphere_in_frustum(const float center[3], float radius, const float model[4][4]) {
    if (!s_has_frustum || !s_frustum_culling_enabled || radius <= 0.0f) {
        return true;
    }
    float wx = center[0] * model[0][0] + center[1] * model[1][0] + center[2] * model[2][0] + model[3][0];
    float wy = center[0] * model[0][1] + center[1] * model[1][1] + center[2] * model[2][1] + model[3][1];
    float wz = center[0] * model[0][2] + center[1] * model[1][2] + center[2] * model[2][2] + model[3][2];
    float sx2 = model[0][0] * model[0][0] + model[0][1] * model[0][1] + model[0][2] * model[0][2];
    float sy2 = model[1][0] * model[1][0] + model[1][1] * model[1][1] + model[1][2] * model[1][2];
    float sz2 = model[2][0] * model[2][0] + model[2][1] * model[2][1] + model[2][2] * model[2][2];
    float max_s2 = sx2 > sy2 ? (sx2 > sz2 ? sx2 : sz2) : (sy2 > sz2 ? sy2 : sz2);
    float wr = (fabsf(max_s2 - 1.0f) < 1e-4f) ? radius : (radius * sqrtf(max_s2));
    for (int i = 0; i < 6; i++) {
        float dist = s_frustum[i].a * wx + s_frustum[i].b * wy + s_frustum[i].c * wz + s_frustum[i].d;
        if (dist < -wr) {
            return false;
        }
    }
    return true;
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
                if (is_2d) {
                    r_draw_static_mesh_2d(node->gpu_mesh, model, env_override);
                } else if (sphere_in_frustum(node->bounds_center, node->bounds_radius, model)) {
                    r_draw_static_mesh_ex(node->gpu_mesh, model, z_buffer, layer, flags, env_override);
                } else {
                    s_culled_count++;
                }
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
        memcpy(node->bounds_center, pre->mesh.bounds_center, sizeof(node->bounds_center));
        node->bounds_radius = pre->mesh.bounds_radius;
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
        memcpy(node->bounds_center, sm.bounds_center, sizeof(node->bounds_center));
        node->bounds_radius = sm.bounds_radius;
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
        if (is_2d) {
            r_draw_static_mesh_2d(node->gpu_mesh, model, env_override);
        } else if (sphere_in_frustum(node->bounds_center, node->bounds_radius, model)) {
            r_draw_static_mesh_ex(node->gpu_mesh, model, z_buffer, layer, flags, env_override);
        } else {
            s_culled_count++;
        }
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
    bool has_explicit_mid;
    uint64_t interp_key;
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
    bool has_explicit_mid;
    uint64_t interp_key;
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

typedef struct {
    RQCmd cmds[RQ_MAX_CMDS];
    uint32_t cmd_count;
    RQ2DCmd cmds_2d[RQ_MAX_2D_CMDS];
    uint32_t cmd_2d_count;
    RenderVertex dyn_verts[RQ_MAX_DYN_VERTS];
    uint32_t dyn_vert_count;
    float clear_col[4];
    bool has_explicit_mid;
    bool has_explicit_clear_mid;
} RQFrame;

static RQFrame s_rq_frames[5];
static int s_rq_build_mid_idx = 0;
static int s_rq_build_curr_idx = 1;
static int s_rq_curr_idx = 2;
static int s_rq_mid_idx = 3;
static int s_rq_prev_idx = 4;
static bool s_has_curr_frame = false;
static bool s_has_prev_frame = false;
static bool s_skip_interp_next = false;
static uint8_t s_rq_target_mask = RQ_TARGET_BOTH;
static const float (*s_active_mid_mtx)[4] = NULL;
static const float (*s_active_curr_mtx)[4] = NULL;

static uint64_t s_interp_obj = 0;
static uint64_t s_interp_node = 0;

#define RQ_KEY_HASH_LEN  8192
#define RQ_KEY_HASH_MASK (RQ_KEY_HASH_LEN - 1)
typedef struct {
    uint16_t gen;
    uint16_t val;
} RQHashSlot;
static uint64_t s_seq_keys[2][RQ_KEY_HASH_LEN];
static RQHashSlot s_seq_slots[2][RQ_KEY_HASH_LEN];
static uint64_t s_seq_2d_keys[2][RQ_KEY_HASH_LEN];
static RQHashSlot s_seq_2d_slots[2][RQ_KEY_HASH_LEN];
static uint16_t s_seq_gen = 1;
static uint64_t s_prev_keys[2][RQ_KEY_HASH_LEN];
static RQHashSlot s_prev_slots[2][RQ_KEY_HASH_LEN];
static uint16_t s_prev_gen[2] = { 1, 1 };
static uint64_t s_prev_2d_keys[2][RQ_KEY_HASH_LEN];
static RQHashSlot s_prev_2d_slots[2][RQ_KEY_HASH_LEN];
static uint16_t s_prev_2d_gen[2] = { 1, 1 };
static const RQFrame *s_last_hashed_3d[2] = { NULL, NULL };
static const RQFrame *s_last_hashed_2d[2] = { NULL, NULL };

static RenderVertex s_interp_dyn_scratch[RQ_MAX_DYN_VERTS];

static inline RQFrame *rq_build_frame_for(int t) {
    return &s_rq_frames[(t == 0) ? s_rq_build_mid_idx : s_rq_build_curr_idx];
}

static inline RQFrame *rq_build_frame(void) {
    return &s_rq_frames[s_rq_build_curr_idx];
}

static float rq_2d_stack[2][RQ_2D_MTX_STACK][4][4];
static uint32_t rq_2d_sp[2] = { 0, 0 };
static float rq_2d_env[2][4] = { {1.0f, 1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f} };
static bool rq_2d_env_set[2] = { false, false };

static RQCmd rq_ml_pool[2][RQ_MAX_CMDS];
static int32_t rq_ml_next[2][RQ_MAX_CMDS];
static int32_t rq_ml_head[2][8];
static int32_t rq_ml_tail[2][8];
static uint32_t rq_ml_count[2] = { 0, 0 };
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

static void rq_reset_build_state(void) {
    for (int t = 0; t < 2; t++) {
        RQFrame *b = rq_build_frame_for(t);
        b->cmd_count = 0;
        b->cmd_2d_count = 0;
        b->dyn_vert_count = 0;
        b->clear_col[0] = b->clear_col[1] = b->clear_col[2] = 0.0f;
        b->clear_col[3] = 1.0f;
        b->has_explicit_mid = false;
        b->has_explicit_clear_mid = false;
        rq_2d_sp[t] = 0;
        rq_mat4_ident(rq_2d_stack[t][0]);
        rq_2d_env[t][0] = rq_2d_env[t][1] = rq_2d_env[t][2] = rq_2d_env[t][3] = 1.0f;
        rq_2d_env_set[t] = false;
        rq_ml_count[t] = 0;
    }
    rq_ml_active = false;
    rq_mesh_has_env = false;
    rq_mesh_flags = 0;
    rq_obj_group = 0;
    s_interp_obj = 0;
    s_interp_node = 0;
    s_rq_target_mask = RQ_TARGET_BOTH;
    s_active_mid_mtx = NULL;
    s_active_curr_mtx = NULL;
    s_seq_gen++;
    if (s_seq_gen == 0) {
        memset(s_seq_slots, 0, sizeof(s_seq_slots));
        memset(s_seq_2d_slots, 0, sizeof(s_seq_2d_slots));
        s_seq_gen = 1;
    }
}

void rq_reset(void) {
    s_rq_build_mid_idx = 0;
    s_rq_build_curr_idx = 1;
    s_rq_curr_idx = 2;
    s_rq_mid_idx = 3;
    s_rq_prev_idx = 4;
    s_has_curr_frame = false;
    s_has_prev_frame = false;
    s_skip_interp_next = false;
    s_last_hashed_3d[0] = s_last_hashed_3d[1] = NULL;
    s_last_hashed_2d[0] = s_last_hashed_2d[1] = NULL;
    rq_reset_build_state();
}

void rq_set_target_mask(uint8_t mask) {
    s_rq_target_mask = mask ? mask : RQ_TARGET_BOTH;
    if ((s_rq_target_mask & RQ_TARGET_MID) && !(s_rq_target_mask & RQ_TARGET_CURR)) {
        s_rq_frames[s_rq_build_mid_idx].has_explicit_mid = true;
    }
}

uint8_t rq_get_target_mask(void) {
    return s_rq_target_mask;
}

void rq_set_active_mtx_pair(const float (*mid_mtx)[4], const float (*curr_mtx)[4]) {
    s_active_mid_mtx = mid_mtx;
    s_active_curr_mtx = curr_mtx;
    if (mid_mtx && curr_mtx && memcmp(mid_mtx, curr_mtx, 16 * sizeof(float)) != 0) {
        s_rq_frames[s_rq_build_mid_idx].has_explicit_mid = true;
    }
}

void rq_set_interp_scope(uint64_t obj_id, uint64_t node_id) {
    s_interp_obj = obj_id;
    s_interp_node = node_id;
}

void rq_skip_interp_this_tick(void) {
    s_skip_interp_next = true;
}

static uint64_t rq_make_interp_key_t(int t, RQCmdType type, const void *ptr) {
    uint64_t h = 0xCBF29CE484222325ULL;
    /* When scoped to an object+node, omit ptr so GEO_SWITCH_CASE DL swaps (coins, eyes) still interpolate. */
    uint64_t ptr_id = (s_interp_obj != 0 && s_interp_node != 0) ? 0ULL : (uint64_t)(uintptr_t)ptr;
    uint64_t vals[4] = { s_interp_obj, s_interp_node, (uint64_t)type, ptr_id };
    for (int i = 0; i < 4; i++) {
        h ^= vals[i];
        h *= 0x100000001B3ULL;
    }
    if (h == 0) h = 1;
    uint32_t slot = (uint32_t)(h ^ (h >> 17)) & RQ_KEY_HASH_MASK;
    while (s_seq_slots[t][slot].gen == s_seq_gen && s_seq_keys[t][slot] != h) {
        slot = (slot + 1u) & RQ_KEY_HASH_MASK;
    }
    if (s_seq_slots[t][slot].gen != s_seq_gen) {
        s_seq_slots[t][slot].gen = s_seq_gen;
        s_seq_slots[t][slot].val = 0;
        s_seq_keys[t][slot] = h;
    }
    uint16_t occ = s_seq_slots[t][slot].val++;
    uint64_t final_key = h ^ ((uint64_t)occ * 0x9E3779B97F4A7C15ULL);
    return final_key ? final_key : 1ULL;
}

static uint64_t rq_make_interp_key_2d_t(int t, RQ2DCmdType type, const void *ptr) {
    uint64_t h = 0xCBF29CE484222325ULL;
    uint64_t vals[4] = { s_interp_obj, s_interp_node, (uint64_t)type, (uint64_t)(uintptr_t)ptr };
    for (int i = 0; i < 4; i++) {
        h ^= vals[i];
        h *= 0x100000001B3ULL;
    }
    if (h == 0) h = 1;
    uint32_t slot = (uint32_t)(h ^ (h >> 17)) & RQ_KEY_HASH_MASK;
    while (s_seq_2d_slots[t][slot].gen == s_seq_gen && s_seq_2d_keys[t][slot] != h) {
        slot = (slot + 1u) & RQ_KEY_HASH_MASK;
    }
    if (s_seq_2d_slots[t][slot].gen != s_seq_gen) {
        s_seq_2d_slots[t][slot].gen = s_seq_gen;
        s_seq_2d_slots[t][slot].val = 0;
        s_seq_2d_keys[t][slot] = h;
    }
    uint16_t occ = s_seq_2d_slots[t][slot].val++;
    uint64_t final_key = h ^ ((uint64_t)occ * 0x9E3779B97F4A7C15ULL);
    return final_key ? final_key : 1ULL;
}

void rq_set_clear_color(float r, float g, float b, float a) {
    bool exp_mid = (s_rq_target_mask != RQ_TARGET_BOTH);
    for (int t = 0; t < 2; t++) {
        if (!(s_rq_target_mask & (1u << t))) continue;
        RQFrame *f = rq_build_frame_for(t);
        f->clear_col[0] = r;
        f->clear_col[1] = g;
        f->clear_col[2] = b;
        f->clear_col[3] = a;
        if (exp_mid) {
            f->has_explicit_clear_mid = true;
        }
    }
}

void rq_get_clear_color(float out[4]) {
    if (!out) return;
    const RQFrame *f = s_has_curr_frame ? &s_rq_frames[s_rq_curr_idx] : rq_build_frame();
    memcpy(out, f->clear_col, sizeof(f->clear_col));
}

void rq_2d_mtx_identity(void) {
    for (int t = 0; t < 2; t++) {
        if (!(s_rq_target_mask & (1u << t))) continue;
        rq_2d_sp[t] = 0;
        rq_mat4_ident(rq_2d_stack[t][0]);
    }
}

void rq_2d_mtx_push(void) {
    for (int t = 0; t < 2; t++) {
        if (!(s_rq_target_mask & (1u << t))) continue;
        if (rq_2d_sp[t] + 1 < RQ_2D_MTX_STACK) {
            memcpy(rq_2d_stack[t][rq_2d_sp[t] + 1], rq_2d_stack[t][rq_2d_sp[t]], sizeof(rq_2d_stack[0][0]));
            rq_2d_sp[t]++;
        }
    }
}

void rq_2d_mtx_pop(void) {
    for (int t = 0; t < 2; t++) {
        if (!(s_rq_target_mask & (1u << t))) continue;
        if (rq_2d_sp[t] > 0) {
            rq_2d_sp[t]--;
        }
    }
}

static void rq_2d_mtx_apply(bool push, const float m[4][4]) {
    for (int t = 0; t < 2; t++) {
        if (!(s_rq_target_mask & (1u << t))) continue;
        if (push && rq_2d_sp[t] + 1 < RQ_2D_MTX_STACK) {
            memcpy(rq_2d_stack[t][rq_2d_sp[t] + 1], rq_2d_stack[t][rq_2d_sp[t]], sizeof(rq_2d_stack[0][0]));
            rq_2d_sp[t]++;
        }
        rq_mat4_mul(rq_2d_stack[t][rq_2d_sp[t]], m, rq_2d_stack[t][rq_2d_sp[t]]);
    }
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
    int t = (s_rq_target_mask == RQ_TARGET_MID) ? 0 : 1;
    memcpy(out, rq_2d_stack[t][rq_2d_sp[t]], sizeof(rq_2d_stack[0][0]));
}

void rq_2d_set_env_color(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    float fr = r / 255.0f, fg = g / 255.0f, fb = b / 255.0f, fa = a / 255.0f;
    for (int t = 0; t < 2; t++) {
        if (!(s_rq_target_mask & (1u << t))) continue;
        rq_2d_env[t][0] = fr;
        rq_2d_env[t][1] = fg;
        rq_2d_env[t][2] = fb;
        rq_2d_env[t][3] = fa;
        rq_2d_env_set[t] = true;
    }
}

void rq_2d_get_env_color(float out[4]) {
    int t = (s_rq_target_mask == RQ_TARGET_MID) ? 0 : 1;
    memcpy(out, rq_2d_env[t], sizeof(rq_2d_env[0]));
}

static uint32_t rq_alloc_dyn_verts_t(int t, const RenderVertex *verts, size_t vert_count) {
    RQFrame *b = rq_build_frame_for(t);
    if (!verts || vert_count == 0 || b->dyn_vert_count + vert_count > RQ_MAX_DYN_VERTS) {
        return UINT32_MAX;
    }
    uint32_t off = b->dyn_vert_count;
    memcpy(&b->dyn_verts[off], verts, vert_count * sizeof(RenderVertex));
    b->dyn_vert_count += (uint32_t)vert_count;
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

static RQCmd *rq_alloc_3d_cmd_t(int t, uint8_t layer) {
    if (rq_ml_active) {
        if (rq_ml_count[t] >= RQ_MAX_CMDS) return NULL;
        uint8_t l = (layer < 8) ? layer : 7;
        int32_t idx = (int32_t)(rq_ml_count[t]++);
        rq_ml_next[t][idx] = -1;
        if (rq_ml_head[t][l] < 0) {
            rq_ml_head[t][l] = idx;
            rq_ml_tail[t][l] = idx;
        } else {
            rq_ml_next[t][rq_ml_tail[t][l]] = idx;
            rq_ml_tail[t][l] = idx;
        }
        rq_ml_pool[t][idx].obj_group = rq_obj_group;
        rq_ml_pool[t][idx].has_explicit_mid = false;
        rq_ml_pool[t][idx].interp_key = 0;
        return &rq_ml_pool[t][idx];
    }
    RQFrame *b = rq_build_frame_for(t);
    if (b->cmd_count >= RQ_MAX_CMDS) return NULL;
    RQCmd *c = &b->cmds[b->cmd_count++];
    c->obj_group = rq_obj_group;
    c->has_explicit_mid = false;
    c->interp_key = 0;
    return c;
}

void rq_push_camera(const float view[4][4], const float proj[4][4]) {
    rq_obj_group++;
    bool exp_mid = (s_rq_target_mask != RQ_TARGET_BOTH);
    for (int t = 0; t < 2; t++) {
        if (!(s_rq_target_mask & (1u << t))) continue;
        RQFrame *b = rq_build_frame_for(t);
        if (b->cmd_count >= RQ_MAX_CMDS) continue;
        RQCmd *c = &b->cmds[b->cmd_count++];
        c->type = RQ_CMD_SET_CAMERA;
        c->obj_group = rq_obj_group;
        c->has_explicit_mid = exp_mid;
        c->interp_key = rq_make_interp_key_t(t, RQ_CMD_SET_CAMERA, NULL);
        memcpy(c->data.cam.view, view, sizeof(c->data.cam.view));
        memcpy(c->data.cam.proj, proj, sizeof(c->data.cam.proj));
    }
}

void rq_push_camera_pair(const float mid_view[4][4], const float mid_proj[4][4],
                         const float curr_view[4][4], const float curr_proj[4][4]) {
    uint8_t prev_mask = s_rq_target_mask;
    if (memcmp(mid_view, curr_view, 16 * sizeof(float)) != 0 ||
        memcmp(mid_proj, curr_proj, 16 * sizeof(float)) != 0) {
        s_rq_frames[s_rq_build_mid_idx].has_explicit_mid = true;
    }
    s_rq_target_mask = RQ_TARGET_MID;
    rq_push_camera(mid_view, mid_proj);
    s_rq_target_mask = RQ_TARGET_CURR;
    rq_push_camera(curr_view, curr_proj);
    s_rq_target_mask = prev_mask;
}

void rq_push_lights(const RenderLights *lights) {
    if (!lights) return;
    for (int t = 0; t < 2; t++) {
        if (!(s_rq_target_mask & (1u << t))) continue;
        RQFrame *b = rq_build_frame_for(t);
        if (b->cmd_count >= RQ_MAX_CMDS) continue;
        RQCmd *c = &b->cmds[b->cmd_count++];
        c->type = RQ_CMD_SET_LIGHTS;
        c->obj_group = rq_obj_group;
        c->interp_key = 0;
        c->data.lights = *lights;
    }
}

void rq_push_camera_layered(const float view[4][4], const float proj[4][4], uint8_t layer) {
    rq_obj_group++;
    bool exp_mid = (s_rq_target_mask != RQ_TARGET_BOTH);
    for (int t = 0; t < 2; t++) {
        if (!(s_rq_target_mask & (1u << t))) continue;
        RQCmd *c = rq_alloc_3d_cmd_t(t, layer);
        if (!c) continue;
        c->type = RQ_CMD_SET_CAMERA;
        c->has_explicit_mid = exp_mid;
        c->interp_key = rq_make_interp_key_t(t, RQ_CMD_SET_CAMERA, NULL);
        memcpy(c->data.cam.view, view, sizeof(c->data.cam.view));
        memcpy(c->data.cam.proj, proj, sizeof(c->data.cam.proj));
    }
}

void rq_push_lights_layered(const RenderLights *lights, uint8_t layer) {
    if (!lights) return;
    for (int t = 0; t < 2; t++) {
        if (!(s_rq_target_mask & (1u << t))) continue;
        RQCmd *c = rq_alloc_3d_cmd_t(t, layer);
        if (!c) continue;
        c->type = RQ_CMD_SET_LIGHTS;
        c->interp_key = 0;
        c->data.lights = *lights;
    }
}

void rq_ml_begin(void) {
    rq_ml_active = true;
    for (int t = 0; t < 2; t++) {
        rq_ml_count[t] = 0;
        for (int i = 0; i < 8; i++) {
            rq_ml_head[t][i] = -1;
            rq_ml_tail[t][i] = -1;
        }
    }
}

void rq_ml_end(void) {
    if (!rq_ml_active) return;
    rq_ml_active = false;
    for (int t = 0; t < 2; t++) {
        RQFrame *b = rq_build_frame_for(t);
        for (int l = 0; l < 8; l++) {
            int32_t idx = rq_ml_head[t][l];
            while (idx >= 0) {
                if (b->cmd_count < RQ_MAX_CMDS) {
                    b->cmds[b->cmd_count++] = rq_ml_pool[t][idx];
                }
                idx = rq_ml_next[t][idx];
            }
        }
        rq_ml_count[t] = 0;
    }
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
    bool use_active_mid = (s_rq_target_mask == RQ_TARGET_BOTH) && s_active_mid_mtx && s_active_curr_mtx &&
                          model && (model == s_active_curr_mtx || memcmp(model, s_active_curr_mtx, 16 * sizeof(float)) == 0);
    bool exp_mid = (s_rq_target_mask != RQ_TARGET_BOTH) || use_active_mid;
    for (int t = 0; t < 2; t++) {
        if (!(s_rq_target_mask & (1u << t))) continue;
        RQCmd *c = rq_alloc_3d_cmd_t(t, layer);
        if (!c) continue;
        const float (*eff_model)[4] = (t == 0 && use_active_mid) ? s_active_mid_mtx : model;
        c->type = RQ_CMD_DRAW_STATIC_MESH;
        c->has_explicit_mid = exp_mid;
        c->interp_key = rq_make_interp_key_t(t, RQ_CMD_DRAW_STATIC_MESH, dl_ptr);
        c->data.mesh.dl_ptr = dl_ptr;
        memcpy(c->data.mesh.model, eff_model, sizeof(c->data.mesh.model));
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
}

void rq_push_static_mesh(const void *dl_ptr, const float model[4][4], bool z_buffer, uint8_t layer) {
    rq_push_static_mesh_env(dl_ptr, model, z_buffer, layer, NULL);
}

void rq_push_static_mesh_pair(const void *dl_ptr,
                              const float mid_model[4][4], const float curr_model[4][4],
                              bool z_buffer, uint8_t layer) {
    if (!dl_ptr) return;
    if (mid_model != curr_model && memcmp(mid_model, curr_model, 16 * sizeof(float)) != 0) {
        s_rq_frames[s_rq_build_mid_idx].has_explicit_mid = true;
    }
    uint8_t prev_mask = s_rq_target_mask;
    s_rq_target_mask = RQ_TARGET_MID;
    rq_push_static_mesh_env(dl_ptr, mid_model, z_buffer, layer, NULL);
    s_rq_target_mask = RQ_TARGET_CURR;
    rq_push_static_mesh_env(dl_ptr, curr_model, z_buffer, layer, NULL);
    s_rq_target_mask = prev_mask;
}

void rq_push_dynamic_tris_layered(const RenderVertex *verts, size_t vert_count,
                                  const StaticMaterial *mat, const float model[4][4],
                                  const void *tex_data, uint8_t fmt, uint8_t siz,
                                  uint32_t tex_w, uint32_t tex_h,
                                  uint8_t cms, uint8_t cmt, bool linear_filter, uint8_t layer) {
    if (!mat) return;
    bool use_active_mid = (s_rq_target_mask == RQ_TARGET_BOTH) && s_active_mid_mtx && s_active_curr_mtx &&
                          model && (model == s_active_curr_mtx || memcmp(model, s_active_curr_mtx, 16 * sizeof(float)) == 0);
    bool exp_mid = (s_rq_target_mask != RQ_TARGET_BOTH) || use_active_mid;
    for (int t = 0; t < 2; t++) {
        if (!(s_rq_target_mask & (1u << t))) continue;
        uint32_t off = rq_alloc_dyn_verts_t(t, verts, vert_count);
        if (off == UINT32_MAX) continue;
        RQCmd *c = rq_alloc_3d_cmd_t(t, layer);
        if (!c) continue;
        const float (*eff_model)[4] = (t == 0 && use_active_mid) ? s_active_mid_mtx : model;
        c->type = RQ_CMD_DRAW_DYNAMIC_TRIS;
        c->has_explicit_mid = exp_mid;
        c->interp_key = rq_make_interp_key_t(t, RQ_CMD_DRAW_DYNAMIC_TRIS, tex_data);
        rq_fill_dyn_data(&c->data.dyn, off, vert_count, mat, eff_model,
                         tex_data, fmt, siz, tex_w, tex_h, cms, cmt, linear_filter);
    }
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
    bool exp_mid = (s_rq_target_mask != RQ_TARGET_BOTH);
    for (int t = 0; t < 2; t++) {
        if (!(s_rq_target_mask & (1u << t))) continue;
        RQFrame *b = rq_build_frame_for(t);
        if (b->cmd_2d_count >= RQ_MAX_2D_CMDS) continue;
        RQ2DCmd *c = &b->cmds_2d[b->cmd_2d_count++];
        c->type = RQ_2D_SCISSOR;
        c->has_explicit_mid = exp_mid;
        c->interp_key = rq_make_interp_key_2d_t(t, RQ_2D_SCISSOR, NULL);
        c->data.scissor.x = x;
        c->data.scissor.y = y;
        c->data.scissor.w = w;
        c->data.scissor.h = h;
    }
}

void rq_push_quad_2d_ex(float x, float y, float w, float h,
                        float u0, float v0, float u1, float v1,
                        const void *tex_data, uint8_t fmt, uint8_t siz,
                        uint32_t tex_w, uint32_t tex_h,
                        uint8_t cms, uint8_t cmt, bool linear_filter,
                        const float color[4]) {
    bool exp_mid = (s_rq_target_mask != RQ_TARGET_BOTH);
    for (int t = 0; t < 2; t++) {
        if (!(s_rq_target_mask & (1u << t))) continue;
        RQFrame *b = rq_build_frame_for(t);
        if (b->cmd_2d_count >= RQ_MAX_2D_CMDS) continue;
        RQ2DCmd *c = &b->cmds_2d[b->cmd_2d_count++];
        c->type = RQ_2D_QUAD;
        c->has_explicit_mid = exp_mid;
        c->interp_key = rq_make_interp_key_2d_t(t, RQ_2D_QUAD, tex_data);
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
}

void rq_push_quad_2d(float x, float y, float w, float h,
                     const void *tex_data, uint8_t fmt, uint8_t siz,
                     uint32_t tex_w, uint32_t tex_h, const float color[4]) {
    float u1 = tex_data ? (float)tex_w : 1.0f;
    float v1 = tex_data ? (float)tex_h : 1.0f;
    rq_push_quad_2d_ex(x, y, w, h, 0.0f, 0.0f, u1, v1,
                       tex_data, fmt, siz, tex_w, tex_h, 2 /* G_TX_CLAMP */, 2 /* G_TX_CLAMP */, false, color);
}

static bool rq_2d_has_exp_mid(bool uses_stack, bool uses_env) {
    if (s_rq_target_mask != RQ_TARGET_BOTH) return true;
    if (uses_stack && rq_2d_sp[0] != rq_2d_sp[1]) return true;
    if (uses_stack &&
        memcmp(rq_2d_stack[0][rq_2d_sp[0]], rq_2d_stack[1][rq_2d_sp[1]], sizeof(rq_2d_stack[0][0])) != 0) {
        return true;
    }
    if (uses_env && (rq_2d_env_set[0] || rq_2d_env_set[1]) &&
        memcmp(rq_2d_env[0], rq_2d_env[1], sizeof(rq_2d_env[0])) != 0) {
        return true;
    }
    return false;
}

void rq_push_mesh_2d(const void *dl_ptr, const float model[4][4]) {
    if (!dl_ptr) return;
    bool exp_mid = rq_2d_has_exp_mid(model == NULL, true);
    if (exp_mid) s_rq_frames[s_rq_build_mid_idx].has_explicit_mid = true;
    for (int t = 0; t < 2; t++) {
        if (!(s_rq_target_mask & (1u << t))) continue;
        RQFrame *b = rq_build_frame_for(t);
        if (b->cmd_2d_count >= RQ_MAX_2D_CMDS) continue;
        RQ2DCmd *c = &b->cmds_2d[b->cmd_2d_count++];
        c->type = RQ_2D_MESH;
        c->has_explicit_mid = exp_mid;
        c->interp_key = rq_make_interp_key_2d_t(t, RQ_2D_MESH, dl_ptr);
        c->data.mesh.dl_ptr = dl_ptr;
        if (model) {
            memcpy(c->data.mesh.model, model, sizeof(c->data.mesh.model));
        } else {
            memcpy(c->data.mesh.model, rq_2d_stack[t][rq_2d_sp[t]], sizeof(c->data.mesh.model));
        }
        memcpy(c->data.mesh.env_color, rq_2d_env[t], sizeof(c->data.mesh.env_color));
        c->data.mesh.has_env = rq_2d_env_set[t];
    }
}

void rq_push_dynamic_tris_2d(const RenderVertex *verts, size_t vert_count,
                             const StaticMaterial *mat, const float model[4][4],
                             const void *tex_data, uint8_t fmt, uint8_t siz,
                             uint32_t tex_w, uint32_t tex_h,
                             uint8_t cms, uint8_t cmt, bool linear_filter) {
    if (!mat) return;
    bool exp_mid = rq_2d_has_exp_mid(model == NULL, model == NULL);
    if (exp_mid) s_rq_frames[s_rq_build_mid_idx].has_explicit_mid = true;
    for (int t = 0; t < 2; t++) {
        if (!(s_rq_target_mask & (1u << t))) continue;
        RQFrame *b = rq_build_frame_for(t);
        if (b->cmd_2d_count >= RQ_MAX_2D_CMDS) continue;
        uint32_t off = rq_alloc_dyn_verts_t(t, verts, vert_count);
        if (off == UINT32_MAX) continue;
        RQ2DCmd *c = &b->cmds_2d[b->cmd_2d_count++];
        c->type = RQ_2D_DYNAMIC_TRIS;
        c->has_explicit_mid = exp_mid;
        c->interp_key = rq_make_interp_key_2d_t(t, RQ_2D_DYNAMIC_TRIS, tex_data);
        /* When model is NULL, capture per-target 2D stack & env color so MID/CURR splits work. */
        StaticMaterial mat_copy = *mat;
        const float (*m_ptr)[4] = model;
        if (!m_ptr) {
            m_ptr = rq_2d_stack[t][rq_2d_sp[t]];
            if (rq_2d_env_set[t]) {
                for (int k = 0; k < 4; k++) {
                    mat_copy.env_color[k] = (uint8_t)(rq_2d_env[t][k] * 255.0f + 0.5f);
                }
            }
        }
        rq_fill_dyn_data(&c->data.dyn, off, vert_count, &mat_copy, m_ptr,
                         tex_data, fmt, siz, tex_w, tex_h, cms, cmt, linear_filter);
    }
}

static inline bool mat4_equal(const float a[4][4], const float b[4][4]) {
    for (int i = 0; i < 4; i++) {
        if (a[i][0] != b[i][0] || a[i][1] != b[i][1] ||
            a[i][2] != b[i][2] || a[i][3] != b[i][3]) {
            return false;
        }
    }
    return true;
}

/* Returns: 0 = identical (keep curr), 1 = interpolated into out, 2 = spatial jump (skip) */
static int interp_mat4_thresh(float out[4][4], const float a[4][4], const float b[4][4],
                              float alpha, float max_dist_sq) {
    if (mat4_equal(a, b)) {
        return 0;
    }
    float dx = b[3][0] - a[3][0], dy = b[3][1] - a[3][1], dz = b[3][2] - a[3][2];
    if (dx * dx + dy * dy + dz * dz > max_dist_sq) {
        return 2;
    }
    for (int r = 0; r < 3; r++) {
        if (a[r][0] == b[r][0] && a[r][1] == b[r][1] && a[r][2] == b[r][2]) {
            out[r][0] = a[r][0];
            out[r][1] = a[r][1];
            out[r][2] = a[r][2];
            out[r][3] = (a[r][3] == b[r][3]) ? a[r][3] : (a[r][3] + (b[r][3] - a[r][3]) * alpha);
            continue;
        }
        float la = sqrtf(a[r][0] * a[r][0] + a[r][1] * a[r][1] + a[r][2] * a[r][2]);
        float lb = sqrtf(b[r][0] * b[r][0] + b[r][1] * b[r][1] + b[r][2] * b[r][2]);
        if (la < 1e-6f || lb < 1e-6f) return 2;
        float inv_la = 1.0f / la;
        float inv_lb = 1.0f / lb;
        float ax = a[r][0] * inv_la, ay = a[r][1] * inv_la, az = a[r][2] * inv_la;
        float bx = b[r][0] * inv_lb, by = b[r][1] * inv_lb, bz = b[r][2] * inv_lb;
        if (ax * bx + ay * by + az * bz < -0.2f) return 2;
        float ix = ax + (bx - ax) * alpha;
        float iy = ay + (by - ay) * alpha;
        float iz = az + (bz - az) * alpha;
        float li = sqrtf(ix * ix + iy * iy + iz * iz);
        if (li < 1e-6f) return 2;
        float s = (la + (lb - la) * alpha) / li;
        out[r][0] = ix * s;
        out[r][1] = iy * s;
        out[r][2] = iz * s;
        out[r][3] = a[r][3] + (b[r][3] - a[r][3]) * alpha;
    }
    out[3][0] = a[3][0] + dx * alpha;
    out[3][1] = a[3][1] + dy * alpha;
    out[3][2] = a[3][2] + dz * alpha;
    out[3][3] = a[3][3] + (b[3][3] - a[3][3]) * alpha;
    return 1;
}

static int interp_mat4(float out[4][4], const float a[4][4], const float b[4][4], float alpha) {
    return interp_mat4_thresh(out, a, b, alpha, 500.0f * 500.0f);
}

static void rq_exec_dyn_interp(const RQDynTrisData *d, const RQDynTrisData *prev_d,
                               const RenderVertex *curr_verts, const RenderVertex *prev_verts,
                               float alpha, float max_mat_dist_sq, float max_vert_dist_sq, bool is_2d) {
    const RenderVertex *verts = curr_verts;
    const float (*model_ptr)[4] = d->has_model ? d->model : NULL;
    const StaticMaterial *mat_ptr = &d->mat;
    float imodel[4][4];
    StaticMaterial imat;

    if (prev_d && prev_verts && prev_d->vert_count == d->vert_count &&
        prev_d->has_model == d->has_model &&
        d->vert_count <= (sizeof(s_interp_dyn_scratch) / sizeof(s_interp_dyn_scratch[0]))) {
        bool jump = false;
        if (d->has_model) {
            int mres = interp_mat4_thresh(imodel, prev_d->model, d->model, alpha, max_mat_dist_sq);
            if (mres == 1) {
                model_ptr = imodel;
            } else if (mres == 2 && is_2d) {
                jump = true;
            }
        }
        if (!jump) {
            bool any_diff = false;
            for (uint32_t v = 0; v < d->vert_count; v++) {
                float dx = curr_verts[v].pos[0] - prev_verts[v].pos[0];
                float dy = curr_verts[v].pos[1] - prev_verts[v].pos[1];
                float dz = curr_verts[v].pos[2] - prev_verts[v].pos[2];
                if (dx * dx + dy * dy + dz * dz > max_vert_dist_sq) {
                    jump = true;
                    break;
                }
                if (dx != 0.0f || dy != 0.0f || dz != 0.0f ||
                    curr_verts[v].color_or_normal[0] != prev_verts[v].color_or_normal[0] ||
                    curr_verts[v].color_or_normal[1] != prev_verts[v].color_or_normal[1] ||
                    curr_verts[v].color_or_normal[2] != prev_verts[v].color_or_normal[2] ||
                    curr_verts[v].color_or_normal[3] != prev_verts[v].color_or_normal[3] ||
                    curr_verts[v].uv[0] != prev_verts[v].uv[0] ||
                    curr_verts[v].uv[1] != prev_verts[v].uv[1]) {
                    any_diff = true;
                }
                s_interp_dyn_scratch[v] = curr_verts[v];
                s_interp_dyn_scratch[v].pos[0] = prev_verts[v].pos[0] + dx * alpha;
                s_interp_dyn_scratch[v].pos[1] = prev_verts[v].pos[1] + dy * alpha;
                s_interp_dyn_scratch[v].pos[2] = prev_verts[v].pos[2] + dz * alpha;
                for (int k = 0; k < 4; k++) {
                    s_interp_dyn_scratch[v].color_or_normal[k] =
                        prev_verts[v].color_or_normal[k] + (curr_verts[v].color_or_normal[k] - prev_verts[v].color_or_normal[k]) * alpha;
                }
                for (int k = 0; k < 2; k++) {
                    s_interp_dyn_scratch[v].uv[k] =
                        prev_verts[v].uv[k] + (curr_verts[v].uv[k] - prev_verts[v].uv[k]) * alpha;
                }
            }
            if (!jump && any_diff) {
                verts = s_interp_dyn_scratch;
            }
        }
        if (!jump) {
            if (memcmp(prev_d->mat.env_color, d->mat.env_color, 4) != 0 ||
                memcmp(prev_d->mat.prim_color, d->mat.prim_color, 4) != 0 ||
                memcmp(prev_d->mat.fog_color, d->mat.fog_color, 4) != 0 ||
                prev_d->mat.tex_ofs_s != d->mat.tex_ofs_s ||
                prev_d->mat.tex_ofs_t != d->mat.tex_ofs_t) {
                imat = d->mat;
                for (int k = 0; k < 4; k++) {
                    imat.env_color[k] = (uint8_t)(prev_d->mat.env_color[k] + (d->mat.env_color[k] - prev_d->mat.env_color[k]) * alpha + 0.5f);
                    imat.prim_color[k] = (uint8_t)(prev_d->mat.prim_color[k] + (d->mat.prim_color[k] - prev_d->mat.prim_color[k]) * alpha + 0.5f);
                    imat.fog_color[k] = (uint8_t)(prev_d->mat.fog_color[k] + (d->mat.fog_color[k] - prev_d->mat.fog_color[k]) * alpha + 0.5f);
                }
                imat.tex_ofs_s = prev_d->mat.tex_ofs_s + (d->mat.tex_ofs_s - prev_d->mat.tex_ofs_s) * alpha;
                imat.tex_ofs_t = prev_d->mat.tex_ofs_t + (d->mat.tex_ofs_t - prev_d->mat.tex_ofs_t) * alpha;
                mat_ptr = &imat;
            }
        } else {
            verts = curr_verts;
            model_ptr = d->has_model ? d->model : NULL;
        }
    }

    GPUTexture *tex = NULL;
    if (d->tex_data) {
        tex = mesh_cache_get_texture_n64(d->tex_data, d->fmt, d->siz,
                                         d->tex_w, d->tex_h, NULL,
                                         d->cms, d->cmt, d->linear_filter);
    }
    r_draw_dynamic_tris_tex(verts, d->vert_count, mat_ptr, tex, model_ptr, is_2d);
}

static int rq_ensure_3d_hash(const RQFrame *prev) {
    if (!prev) return -1;
    if (prev == s_last_hashed_3d[0]) return 0;
    if (prev == s_last_hashed_3d[1]) return 1;
    int h_idx = (prev == &s_rq_frames[s_rq_prev_idx]) ? 1 : 0;
    uint16_t gen = ++s_prev_gen[h_idx];
    if (gen == 0) {
        memset(s_prev_slots[h_idx], 0, sizeof(s_prev_slots[h_idx]));
        gen = s_prev_gen[h_idx] = 1;
    }
    for (uint32_t i = 0; i < prev->cmd_count; i++) {
        uint64_t k = prev->cmds[i].interp_key;
        if (k == 0) continue;
        uint32_t slot = (uint32_t)(k ^ (k >> 17)) & RQ_KEY_HASH_MASK;
        while (s_prev_slots[h_idx][slot].gen == gen && s_prev_keys[h_idx][slot] != k) {
            slot = (slot + 1u) & RQ_KEY_HASH_MASK;
        }
        if (s_prev_slots[h_idx][slot].gen != gen) {
            s_prev_slots[h_idx][slot].gen = gen;
            s_prev_slots[h_idx][slot].val = (uint16_t)i;
            s_prev_keys[h_idx][slot] = k;
        }
    }
    s_last_hashed_3d[h_idx] = prev;
    return h_idx;
}

static int rq_ensure_2d_hash(const RQFrame *prev) {
    if (!prev) return -1;
    if (prev == s_last_hashed_2d[0]) return 0;
    if (prev == s_last_hashed_2d[1]) return 1;
    int h_idx = (prev == &s_rq_frames[s_rq_prev_idx]) ? 1 : 0;
    uint16_t gen = ++s_prev_2d_gen[h_idx];
    if (gen == 0) {
        memset(s_prev_2d_slots[h_idx], 0, sizeof(s_prev_2d_slots[h_idx]));
        gen = s_prev_2d_gen[h_idx] = 1;
    }
    for (uint32_t i = 0; i < prev->cmd_2d_count; i++) {
        uint64_t k = prev->cmds_2d[i].interp_key;
        if (k == 0) continue;
        uint32_t slot = (uint32_t)(k ^ (k >> 17)) & RQ_KEY_HASH_MASK;
        while (s_prev_2d_slots[h_idx][slot].gen == gen && s_prev_2d_keys[h_idx][slot] != k) {
            slot = (slot + 1u) & RQ_KEY_HASH_MASK;
        }
        if (s_prev_2d_slots[h_idx][slot].gen != gen) {
            s_prev_2d_slots[h_idx][slot].gen = gen;
            s_prev_2d_slots[h_idx][slot].val = (uint16_t)i;
            s_prev_2d_keys[h_idx][slot] = k;
        }
    }
    s_last_hashed_2d[h_idx] = prev;
    return h_idx;
}

static const RQCmd *find_prev_cmd(const RQFrame *prev, uint64_t key, RQCmdType type) {
    if (!prev || key == 0) return NULL;
#if !defined(GFX_BAKER_ONLY) && !defined(GFX_STANDALONE_TEST)
    g_perf_cur.prev_cmd_lookups++;
#endif
    int h_idx = rq_ensure_3d_hash(prev);
    if (h_idx < 0) return NULL;
    uint16_t gen = s_prev_gen[h_idx];
    uint32_t slot = (uint32_t)(key ^ (key >> 17)) & RQ_KEY_HASH_MASK;
    while (s_prev_slots[h_idx][slot].gen == gen) {
        if (s_prev_keys[h_idx][slot] == key) {
            const RQCmd *p = &prev->cmds[s_prev_slots[h_idx][slot].val];
            return (p->type == type) ? p : NULL;
        }
        slot = (slot + 1u) & RQ_KEY_HASH_MASK;
    }
    return NULL;
}

static const RQ2DCmd *find_prev_2d_cmd(const RQFrame *prev, uint64_t key, RQ2DCmdType type) {
    if (!prev || key == 0) return NULL;
#if !defined(GFX_BAKER_ONLY) && !defined(GFX_STANDALONE_TEST)
    g_perf_cur.prev_cmd_lookups++;
#endif
    int h_idx = rq_ensure_2d_hash(prev);
    if (h_idx < 0) return NULL;
    uint16_t gen = s_prev_2d_gen[h_idx];
    uint32_t slot = (uint32_t)(key ^ (key >> 17)) & RQ_KEY_HASH_MASK;
    while (s_prev_2d_slots[h_idx][slot].gen == gen) {
        if (s_prev_2d_keys[h_idx][slot] == key) {
            const RQ2DCmd *p = &prev->cmds_2d[s_prev_2d_slots[h_idx][slot].val];
            return (p->type == type) ? p : NULL;
        }
        slot = (slot + 1u) & RQ_KEY_HASH_MASK;
    }
    return NULL;
}

void rq_commit_frame(void) {
    if (s_has_curr_frame) {
        s_rq_prev_idx = s_rq_curr_idx;
        s_has_prev_frame = !s_skip_interp_next;
    } else {
        s_has_prev_frame = false;
    }
    s_skip_interp_next = false;

    s_rq_mid_idx = s_rq_build_mid_idx;
    s_rq_curr_idx = s_rq_build_curr_idx;
    s_has_curr_frame = true;

    int next_m = -1, next_c = -1;
    for (int i = 0; i < 5; i++) {
        if (i == s_rq_curr_idx || i == s_rq_mid_idx || (s_has_prev_frame && i == s_rq_prev_idx)) {
            continue;
        }
        if (next_m < 0) next_m = i;
        else { next_c = i; break; }
    }
    s_rq_build_mid_idx = next_m;
    s_rq_build_curr_idx = next_c;
    rq_reset_build_state();
    s_last_hashed_3d[0] = s_last_hashed_3d[1] = NULL;
    s_last_hashed_2d[0] = s_last_hashed_2d[1] = NULL;
}

static void frustum_extract(const float view[4][4], const float proj[4][4]) {
    float vp[4][4];
    rq_mat4_mul(vp, view, proj);
    for (int i = 0; i < 6; i++) {
        int col = i / 2;
        float sign = (i & 1) ? -1.0f : 1.0f;
        float a = vp[0][3] + sign * vp[0][col];
        float b = vp[1][3] + sign * vp[1][col];
        float c = vp[2][3] + sign * vp[2][col];
        float d = vp[3][3] + sign * vp[3][col];
        float len = sqrtf(a * a + b * b + c * c);
        if (len > 1e-6f) {
            float inv = 1.0f / len;
            s_frustum[i].a = a * inv;
            s_frustum[i].b = b * inv;
            s_frustum[i].c = c * inv;
            s_frustum[i].d = d * inv;
        } else {
            s_frustum[i].a = 0.0f; s_frustum[i].b = 0.0f;
            s_frustum[i].c = 0.0f; s_frustum[i].d = 1.0f;
        }
    }
    s_has_frustum = true;
}

uint32_t rq_get_culled_count(void) {
    return s_culled_count;
}

void rq_set_frustum_culling(bool enabled) {
    s_frustum_culling_enabled = enabled;
}

static void rq_execute_frame(const RQFrame *curr, const RQFrame *exec_prev, float sub_alpha,
                             const RQFrame *full_prev, float full_alpha) {
    s_culled_count = 0;
    s_has_frustum = false;
    uint16_t cur_group = UINT16_MAX;

    for (uint32_t i = 0; i < curr->cmd_count; i++) {
        const RQCmd *c = &curr->cmds[i];
        const RQFrame *prev = c->has_explicit_mid ? exec_prev : full_prev;
        float alpha = c->has_explicit_mid ? sub_alpha : full_alpha;
        if (prev == curr) {
            prev = NULL;
            alpha = 1.0f;
        }
        bool do_interp = (prev != NULL && alpha < 0.9999f);
        if (c->obj_group != cur_group) {
            r_reset_mesh_inheritance();
            cur_group = c->obj_group;
        }
        switch (c->type) {
            case RQ_CMD_SET_CAMERA: {
                r_reset_mesh_inheritance();
                const float (*view_ptr)[4] = c->data.cam.view;
                const float (*proj_ptr)[4] = c->data.cam.proj;
                float iview[4][4], iproj[4][4];
                if (do_interp) {
                    const RQCmd *p = find_prev_cmd(prev, c->interp_key, RQ_CMD_SET_CAMERA);
                    if (p) {
                        if (interp_mat4(iview, p->data.cam.view, c->data.cam.view, alpha) == 1) {
                            view_ptr = iview;
                        }
                        if (memcmp(p->data.cam.proj, c->data.cam.proj, 64) != 0) {
                            for (int r = 0; r < 4; r++) {
                                for (int k = 0; k < 4; k++) {
                                    iproj[r][k] = p->data.cam.proj[r][k] + (c->data.cam.proj[r][k] - p->data.cam.proj[r][k]) * alpha;
                                }
                            }
                            proj_ptr = iproj;
                        }
                    }
                }
                r_set_camera(view_ptr, proj_ptr);
                frustum_extract(view_ptr, proj_ptr);
                break;
            }
            case RQ_CMD_SET_LIGHTS:
                r_set_lights(&c->data.lights);
                break;
            case RQ_CMD_DRAW_STATIC_MESH: {
                const float (*model_ptr)[4] = c->data.mesh.model;
                float imodel[4][4];
                if (do_interp) {
                    const RQCmd *p = find_prev_cmd(prev, c->interp_key, RQ_CMD_DRAW_STATIC_MESH);
                    if (p && interp_mat4(imodel, p->data.mesh.model, c->data.mesh.model, alpha) == 1) {
                        model_ptr = imodel;
                    }
                }
                mesh_cache_draw_dl_ex(c->data.mesh.dl_ptr, model_ptr,
                                      c->data.mesh.z_buffer, c->data.mesh.layer,
                                      c->data.mesh.flags,
                                      c->data.mesh.has_env ? c->data.mesh.env_color : NULL);
                break;
            }
            case RQ_CMD_DRAW_DYNAMIC_TRIS: {
                const RQDynTrisData *d = &c->data.dyn;
                const RQDynTrisData *prev_d = NULL;
                const RenderVertex *prev_verts = NULL;
                if (do_interp) {
                    const RQCmd *p = find_prev_cmd(prev, c->interp_key, RQ_CMD_DRAW_DYNAMIC_TRIS);
                    if (p) {
                        prev_d = &p->data.dyn;
                        prev_verts = &prev->dyn_verts[p->data.dyn.vert_offset];
                    }
                }
                rq_exec_dyn_interp(d, prev_d, &curr->dyn_verts[d->vert_offset], prev_verts,
                                   alpha, 500.0f * 500.0f, 300.0f * 300.0f, false);
                break;
            }
        }
    }
    s_has_frustum = false;
}

static void rq_execute_2d_frame(const RQFrame *f, const RQFrame *exec_prev, float sub_alpha,
                                const RQFrame *full_prev, float full_alpha) {
    if (!f || f->cmd_2d_count == 0) return;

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

    for (uint32_t i = 0; i < f->cmd_2d_count; i++) {
        const RQ2DCmd *c = &f->cmds_2d[i];
        const RQFrame *prev = c->has_explicit_mid ? exec_prev : full_prev;
        float alpha = c->has_explicit_mid ? sub_alpha : full_alpha;
        if (prev == f) {
            prev = NULL;
            alpha = 1.0f;
        }
        bool do_interp = (prev != NULL && alpha < 0.9999f);
        switch (c->type) {
            case RQ_2D_SCISSOR: {
                int sx = c->data.scissor.x;
                int sy = c->data.scissor.y;
                int sw = c->data.scissor.w;
                int sh = c->data.scissor.h;
                if (do_interp) {
                    const RQ2DCmd *p = find_prev_2d_cmd(prev, c->interp_key, RQ_2D_SCISSOR);
                    if (p) {
                        sx = (int)(p->data.scissor.x + (sx - p->data.scissor.x) * alpha + 0.5f);
                        sy = (int)(p->data.scissor.y + (sy - p->data.scissor.y) * alpha + 0.5f);
                        sw = (int)(p->data.scissor.w + (sw - p->data.scissor.w) * alpha + 0.5f);
                        sh = (int)(p->data.scissor.h + (sh - p->data.scissor.h) * alpha + 0.5f);
                    }
                }
                r_set_scissor_2d(sx, sy, sw, sh);
                break;
            }
            case RQ_2D_QUAD: {
                float x = c->data.quad.x, y = c->data.quad.y;
                float w = c->data.quad.w, h = c->data.quad.h;
                float u0 = c->data.quad.u0, v0 = c->data.quad.v0;
                float u1 = c->data.quad.u1, v1 = c->data.quad.v1;
                float col[4];
                memcpy(col, c->data.quad.color, sizeof(col));
                if (do_interp) {
                    const RQ2DCmd *p = find_prev_2d_cmd(prev, c->interp_key, RQ_2D_QUAD);
                    if (p && p->data.quad.tex_data == c->data.quad.tex_data &&
                        fabsf(x - p->data.quad.x) <= 48.0f && fabsf(y - p->data.quad.y) <= 48.0f &&
                        fabsf(w - p->data.quad.w) <= 48.0f && fabsf(h - p->data.quad.h) <= 48.0f) {
                        x  = p->data.quad.x  + (x  - p->data.quad.x)  * alpha;
                        y  = p->data.quad.y  + (y  - p->data.quad.y)  * alpha;
                        w  = p->data.quad.w  + (w  - p->data.quad.w)  * alpha;
                        h  = p->data.quad.h  + (h  - p->data.quad.h)  * alpha;
                        u0 = p->data.quad.u0 + (u0 - p->data.quad.u0) * alpha;
                        v0 = p->data.quad.v0 + (v0 - p->data.quad.v0) * alpha;
                        u1 = p->data.quad.u1 + (u1 - p->data.quad.u1) * alpha;
                        v1 = p->data.quad.v1 + (v1 - p->data.quad.v1) * alpha;
                        for (int k = 0; k < 4; k++) {
                            col[k] = p->data.quad.color[k] + (col[k] - p->data.quad.color[k]) * alpha;
                        }
                    }
                }
                GPUTexture *tex = NULL;
                if (c->data.quad.tex_data) {
                    tex = mesh_cache_get_texture_n64(c->data.quad.tex_data, c->data.quad.fmt, c->data.quad.siz,
                                                     c->data.quad.tex_w, c->data.quad.tex_h, NULL,
                                                     c->data.quad.cms, c->data.quad.cmt, c->data.quad.linear_filter);
                }
                r_draw_quad_2d(x, y, w, h, u0, v0, u1, v1, tex, col);
                break;
            }
            case RQ_2D_MESH: {
                const float (*model_ptr)[4] = c->data.mesh.model;
                float imodel[4][4];
                float env[4];
                bool has_env = c->data.mesh.has_env;
                if (has_env) {
                    memcpy(env, c->data.mesh.env_color, sizeof(env));
                }
                if (do_interp) {
                    const RQ2DCmd *p = find_prev_2d_cmd(prev, c->interp_key, RQ_2D_MESH);
                    if (p && p->data.mesh.dl_ptr == c->data.mesh.dl_ptr) {
                        if (interp_mat4_thresh(imodel, p->data.mesh.model, c->data.mesh.model, alpha, 48.0f * 48.0f) == 1) {
                            model_ptr = imodel;
                        }
                        if (has_env && p->data.mesh.has_env) {
                            for (int k = 0; k < 4; k++) {
                                env[k] = p->data.mesh.env_color[k] + (env[k] - p->data.mesh.env_color[k]) * alpha;
                            }
                        }
                    }
                }
                mesh_cache_draw_dl_2d(c->data.mesh.dl_ptr, model_ptr, has_env ? env : NULL);
                break;
            }
            case RQ_2D_DYNAMIC_TRIS: {
                const RQDynTrisData *d = &c->data.dyn;
                const RQDynTrisData *prev_d = NULL;
                const RenderVertex *prev_verts = NULL;
                if (do_interp) {
                    const RQ2DCmd *p = find_prev_2d_cmd(prev, c->interp_key, RQ_2D_DYNAMIC_TRIS);
                    if (p) {
                        prev_d = &p->data.dyn;
                        prev_verts = &prev->dyn_verts[p->data.dyn.vert_offset];
                    }
                }
                rq_exec_dyn_interp(d, prev_d, &f->dyn_verts[d->vert_offset], prev_verts,
                                   alpha, 48.0f * 48.0f, 48.0f * 48.0f, true);
                break;
            }
        }
    }
    r_set_scissor_2d(0, 0, 0, 0);
}

static void rq_select_subframes(float alpha, const RQFrame **out_curr, const RQFrame **out_prev, float *out_alpha) {
    const RQFrame *curr = &s_rq_frames[s_rq_curr_idx];
    const RQFrame *mid  = &s_rq_frames[s_rq_mid_idx];
    const RQFrame *prev = s_has_prev_frame ? &s_rq_frames[s_rq_prev_idx] : NULL;

    if (alpha < 0.0f) alpha = 0.0f;
    if (alpha > 1.0f) alpha = 1.0f;

    if (!mid->has_explicit_mid) {
        *out_curr = curr;
        *out_prev = prev;
        *out_alpha = alpha;
        return;
    }

    if (alpha < 0.5f) {
        if (prev) {
            float sub = alpha * 2.0f;
            if (sub <= 1e-4f) {
                *out_curr = prev;
                *out_prev = NULL;
                *out_alpha = 1.0f;
            } else if (sub >= 1.0f - 1e-4f) {
                *out_curr = mid;
                *out_prev = NULL;
                *out_alpha = 1.0f;
            } else {
                *out_curr = mid;
                *out_prev = prev;
                *out_alpha = sub;
            }
        } else {
            *out_curr = mid;
            *out_prev = NULL;
            *out_alpha = 1.0f;
        }
    } else {
        float sub = (alpha - 0.5f) * 2.0f;
        if (sub <= 1e-4f) {
            *out_curr = mid;
            *out_prev = NULL;
            *out_alpha = 1.0f;
        } else if (sub >= 1.0f - 1e-4f) {
            *out_curr = curr;
            *out_prev = NULL;
            *out_alpha = 1.0f;
        } else {
            *out_curr = curr;
            *out_prev = mid;
            *out_alpha = sub;
        }
    }
}

void rq_execute(void) {
    rq_execute_frame(rq_build_frame_for(1), NULL, 1.0f, NULL, 1.0f);
}

void rq_execute_ex(float alpha) {
    if (!s_has_curr_frame) return;
    const RQFrame *exec_curr = NULL;
    const RQFrame *exec_prev = NULL;
    const RQFrame *full_prev = s_has_prev_frame ? &s_rq_frames[s_rq_prev_idx] : NULL;
    float sub_alpha = 1.0f;
    if (alpha < 0.0f) alpha = 0.0f;
    if (alpha > 1.0f) alpha = 1.0f;
    rq_select_subframes(alpha, &exec_curr, &exec_prev, &sub_alpha);
    rq_execute_frame(exec_curr, exec_prev, sub_alpha, full_prev, alpha);
}

void rq_execute_2d(void) {
    rq_execute_2d_frame(rq_build_frame_for(1), NULL, 1.0f, NULL, 1.0f);
}

void rq_execute_2d_ex(float alpha) {
    if (!s_has_curr_frame) return;
    const RQFrame *exec_curr = NULL;
    const RQFrame *exec_prev = NULL;
    const RQFrame *full_prev = s_has_prev_frame ? &s_rq_frames[s_rq_prev_idx] : NULL;
    float sub_alpha = 1.0f;
    if (alpha < 0.0f) alpha = 0.0f;
    if (alpha > 1.0f) alpha = 1.0f;
    rq_select_subframes(alpha, &exec_curr, &exec_prev, &sub_alpha);
    rq_execute_2d_frame(exec_curr, exec_prev, sub_alpha, full_prev, alpha);
}

uint32_t rq_get_count(void) {
    return rq_build_frame_for(1)->cmd_count;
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
#ifdef EXTERNAL_DATA
    r_precache_external_textures();
#endif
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
#ifdef _WIN32
    if (dxgi_present_active()) {
        r_set_present_fbo(dxgi_present_get_fbo(), true);
    }
#endif
    r_set_filter_mode(configFiltering);
    r_set_msaa(configMSAA);
    mesh_cache_init();
    rq_reset();

    gfx_current_dimensions.width = init_w;
    gfx_current_dimensions.height = init_h;
    gfx_current_dimensions.aspect_ratio = (float)init_w / (float)init_h;
}

void gfx_start_frame(void) {
    r_set_filter_mode(configFiltering);
    r_set_msaa(configMSAA);
    gfx_wapi->handle_events();
    gfx_wapi->get_dimensions(&gfx_current_dimensions.width, &gfx_current_dimensions.height);
    if (gfx_current_dimensions.height == 0) {
        gfx_current_dimensions.height = 1;
    }
    gfx_current_dimensions.aspect_ratio = (float)gfx_current_dimensions.width / (float)gfx_current_dimensions.height;
}

void gfx_render_frame_ex(float alpha) {
    if (!gfx_wapi->start_frame()) {
        dropped_frame = true;
        return;
    }
    dropped_frame = false;

    float cc[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    const RQFrame *exec_curr = NULL;
    const RQFrame *exec_prev = NULL;
    const RQFrame *full_prev = s_has_prev_frame ? &s_rq_frames[s_rq_prev_idx] : NULL;
    float sub_alpha = 1.0f;
    if (s_has_curr_frame) {
        if (alpha < 0.0f) alpha = 0.0f;
        if (alpha > 1.0f) alpha = 1.0f;
        rq_select_subframes(alpha, &exec_curr, &exec_prev, &sub_alpha);

        const RQFrame *cc_prev = exec_curr->has_explicit_clear_mid ? exec_prev : full_prev;
        float cc_alpha = exec_curr->has_explicit_clear_mid ? sub_alpha : alpha;
        if (cc_prev == exec_curr) {
            cc_prev = NULL;
            cc_alpha = 1.0f;
        }
        memcpy(cc, exec_curr->clear_col, sizeof(cc));
        if (exec_curr->has_explicit_clear_mid && cc_prev && cc_alpha < 0.9999f) {
            for (int k = 0; k < 4; k++) {
                cc[k] = cc_prev->clear_col[k] + (cc[k] - cc_prev->clear_col[k]) * cc_alpha;
            }
        }
    }

    uint64_t t_begin = perf_now_ticks();
    r_begin_frame_clear(gfx_current_dimensions.width, gfx_current_dimensions.height,
                        cc[0], cc[1], cc[2], cc[3]);
    uint64_t t_3d0 = perf_now_ticks();
    g_perf_cur.gl_begin_us = perf_ticks_to_us(t_3d0 - t_begin);

    if (s_has_curr_frame) {
        rq_execute_frame(exec_curr, exec_prev, sub_alpha, full_prev, alpha);
        r_flush_batch();
        uint64_t t_res0 = perf_now_ticks();
        g_perf_cur.rq_3d_us = perf_ticks_to_us(t_res0 - t_3d0);
        /* Resolve MSAA after 3D so 2D HUD/text draws directly at 1x on the backbuffer */
        r_resolve_msaa();
        uint64_t t_2d0 = perf_now_ticks();
        g_perf_cur.gl_end_blit_us = perf_ticks_to_us(t_2d0 - t_res0);
        rq_execute_2d_frame(exec_curr, exec_prev, sub_alpha, full_prev, alpha);
        r_flush_batch();
        g_perf_cur.rq_2d_us = perf_ticks_to_us(perf_now_ticks() - t_2d0);
    }

    uint64_t t_end0 = perf_now_ticks();
    r_end_frame();
    uint64_t t_swap0 = perf_now_ticks();
    g_perf_cur.gl_end_blit_us += perf_ticks_to_us(t_swap0 - t_end0);
    gfx_wapi->swap_buffers_begin();
    g_perf_cur.gl_swap_us = perf_ticks_to_us(perf_now_ticks() - t_swap0);
}

void gfx_render_frame(void) {
    gfx_render_frame_ex(1.0f);
}

void gfx_end_frame(void) {
    if (!dropped_frame) {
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
