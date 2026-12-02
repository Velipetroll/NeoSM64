#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _LANGUAGE_C
# define _LANGUAGE_C
#endif
#include <PR/gbi.h>

#include "../src/pc/gfx/gfx.h"

#define C0(pos, width) ((cmd->words.w0 >> (pos)) & ((1U << (width)) - 1))
#define C1(pos, width) ((cmd->words.w1 >> (pos)) & ((1U << (width)) - 1))

typedef struct {
    Vtx vtx_buf[64];
    StaticMaterial mat;
    uint16_t tile_uls, tile_ult, tile_lrs, tile_lrt;
    uint32_t tile_line_bytes;
    uint32_t loaded_bytes;
    const void *pending_timg;
    uint16_t tile_tmem[8];
    bool has_tile1;

    StaticVertex *vertices;
    uint32_t vertex_count;
    uint32_t vertex_cap;

    uint32_t *indices;
    uint32_t index_count;
    uint32_t index_cap;

    StaticSubMesh *submeshes;
    uint32_t submesh_count;
    uint32_t submesh_cap;
    uint32_t submesh_first_vertex;
    int depth;
} BakerState;

static bool is_valid_host_ptr(uintptr_t p) {
    return p > 0x10000000ULL;
}

static uint64_t hash_ptr(const void *p) {
    uint64_t x = (uint64_t)(uintptr_t)p;
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccduLL;
    x ^= x >> 33;
    return x;
}

static uint32_t add_or_reuse_vertex(BakerState *st, const Vtx *v) {
    StaticVertex sv;
    sv.pos[0] = v->v.ob[0];
    sv.pos[1] = v->v.ob[1];
    sv.pos[2] = v->v.ob[2];
    sv.tc[0]  = v->v.tc[0];
    sv.tc[1]  = v->v.tc[1];
    sv.cn[0]  = v->v.cn[0];
    sv.cn[1]  = v->v.cn[1];
    sv.cn[2]  = v->v.cn[2];
    sv.cn[3]  = v->v.cn[3];

    for (uint32_t i = st->submesh_first_vertex; i < st->vertex_count; i++) {
        if (memcmp(&st->vertices[i], &sv, sizeof(StaticVertex)) == 0) {
            return i;
        }
    }

    if (st->vertex_count >= st->vertex_cap) {
        st->vertex_cap = st->vertex_cap ? st->vertex_cap * 2 : 128;
        st->vertices = (StaticVertex *)realloc(st->vertices, st->vertex_cap * sizeof(StaticVertex));
    }
    uint32_t idx = st->vertex_count++;
    st->vertices[idx] = sv;
    return idx;
}

static void emit_triangle(BakerState *st, uint8_t i0, uint8_t i1, uint8_t i2) {
    if (i0 >= 64 || i1 >= 64 || i2 >= 64) return;
    if (st->submesh_count == 0 ||
        memcmp(&st->submeshes[st->submesh_count - 1].material, &st->mat, sizeof(StaticMaterial)) != 0) {
        if (st->submesh_count >= st->submesh_cap) {
            st->submesh_cap = st->submesh_cap ? st->submesh_cap * 2 : 16;
            st->submeshes = (StaticSubMesh *)realloc(st->submeshes, st->submesh_cap * sizeof(StaticSubMesh));
        }
        StaticSubMesh *sm = &st->submeshes[st->submesh_count++];
        sm->index_offset = st->index_count;
        sm->index_count = 0;
        sm->material = st->mat;
        st->submesh_first_vertex = st->vertex_count;
    }

    if (st->index_count + 3 > st->index_cap) {
        st->index_cap = st->index_cap ? st->index_cap * 2 : 256;
        st->indices = (uint32_t *)realloc(st->indices, st->index_cap * sizeof(uint32_t));
    }

    st->indices[st->index_count++] = add_or_reuse_vertex(st, &st->vtx_buf[i0]);
    st->indices[st->index_count++] = add_or_reuse_vertex(st, &st->vtx_buf[i1]);
    st->indices[st->index_count++] = add_or_reuse_vertex(st, &st->vtx_buf[i2]);
    st->submeshes[st->submesh_count - 1].index_count += 3;
}

static void run_dl(BakerState *st, const Gfx *cmd) {
    if (!cmd || !is_valid_host_ptr((uintptr_t)cmd) || st->depth >= 16) return;
    st->depth++;
    for (int step = 0; step < 8192; step++) {
        uint32_t opcode = cmd->words.w0 >> 24;
        switch (opcode) {
            case G_DL: {
                const Gfx *target = (const Gfx *)(uintptr_t)cmd->words.w1;
                if (!is_valid_host_ptr((uintptr_t)target)) {
                    st->depth--;
                    return;
                }
                if (C0(16, 1) == 0) {
                    run_dl(st, target);
                } else {
                    cmd = target;
                    --cmd;
                }
                break;
            }
            case (uint8_t)G_ENDDL:
                st->depth--;
                return;
            case G_VTX: {
                size_t n = C0(12, 8);
                size_t dest = C0(1, 7) - n;
                const Vtx *src = (const Vtx *)(uintptr_t)cmd->words.w1;
                if (src && is_valid_host_ptr((uintptr_t)src) && dest + n <= 64) {
                    memcpy(&st->vtx_buf[dest], src, n * sizeof(Vtx));
                }
                break;
            }
            case (uint8_t)G_TRI1:
                emit_triangle(st, C0(16, 8) / 2, C0(8, 8) / 2, C0(0, 8) / 2);
                break;
            case (uint8_t)G_TRI2:
                emit_triangle(st, C0(16, 8) / 2, C0(8, 8) / 2, C0(0, 8) / 2);
                emit_triangle(st, C1(16, 8) / 2, C1(8, 8) / 2, C1(0, 8) / 2);
                break;
            case G_GEOMETRYMODE: {
                uint32_t keep = C0(0, 24);
                uint32_t set = cmd->words.w1;
                st->mat.geometry_mode = (st->mat.geometry_mode & keep) | set;
                break;
            }
            case (uint8_t)G_TEXTURE:
                st->mat.tex_scale_s = (uint16_t)C1(16, 16);
                st->mat.tex_scale_t = (uint16_t)C1(0, 16);
                st->mat.tex_on = C0(1, 7) != 0;
                st->mat.state_flags |= SM64_MAT_HAS_TEX;
                break;
            case G_MOVEMEM: {
                uint8_t idx = (uint8_t)C0(0, 8);
                uint8_t off = (uint8_t)(C0(8, 8) * 8);
                const void *data = (const void *)(uintptr_t)cmd->words.w1;
                if (idx == G_MV_LIGHT && data && is_valid_host_ptr((uintptr_t)data)) {
                    int li = off / 24 - 2;
                    int num_dir = st->mat.num_lights > 0 ? (int)st->mat.num_lights - 1 : 1;
                    const Light_t *l = (const Light_t *)data;
                    if (li == num_dir) {
                        st->mat.ambient_col[0] = l->col[0];
                        st->mat.ambient_col[1] = l->col[1];
                        st->mat.ambient_col[2] = l->col[2];
                        st->mat.state_flags |= SM64_MAT_HAS_LIGHTS;
                    } else if (li >= 0 && li < num_dir && li < 2) {
                        st->mat.light_dirs[li][0] = l->dir[0];
                        st->mat.light_dirs[li][1] = l->dir[1];
                        st->mat.light_dirs[li][2] = l->dir[2];
                        st->mat.light_cols[li][0] = l->col[0];
                        st->mat.light_cols[li][1] = l->col[1];
                        st->mat.light_cols[li][2] = l->col[2];
                        st->mat.state_flags |= SM64_MAT_HAS_LIGHTS;
                    }
                }
                break;
            }
            case (uint8_t)G_MOVEWORD: {
                uint8_t idx = (uint8_t)C0(16, 8);
                if (idx == G_MW_NUMLIGHT) {
                    st->mat.num_lights = (uint8_t)(cmd->words.w1 / 24 + 1);
                    st->mat.state_flags |= SM64_MAT_HAS_LIGHTS;
                }
                break;
            }
            case (uint8_t)G_SETOTHERMODE_L: {
                uint32_t shift = 31 - C0(8, 8) - C0(0, 8);
                uint32_t bits = C0(0, 8) + 1;
                uint32_t mask = (bits == 32) ? 0xFFFFFFFFu : ((1u << bits) - 1u);
                st->mat.other_mode_l = (st->mat.other_mode_l & ~(mask << shift)) | (cmd->words.w1 & (mask << shift));
                break;
            }
            case (uint8_t)G_SETOTHERMODE_H: {
                uint32_t shift = 31 - C0(8, 8) - C0(0, 8);
                uint32_t bits = C0(0, 8) + 1;
                uint32_t mask = (bits == 32) ? 0xFFFFFFFFu : ((1u << bits) - 1u);
                st->mat.other_mode_h = (st->mat.other_mode_h & ~(mask << shift)) | (cmd->words.w1 & (mask << shift));
                break;
            }
            case G_SETTIMG:
                if (is_valid_host_ptr((uintptr_t)cmd->words.w1)) {
                    st->pending_timg = (const void *)(uintptr_t)cmd->words.w1;
                    if (!st->has_tile1) {
                        st->mat.tex_addr = st->pending_timg;
                        st->mat.tex_id_hash = hash_ptr(st->mat.tex_addr);
                    }
                } else {
                    st->pending_timg = NULL;
                    if (!st->has_tile1) {
                        st->mat.tex_addr = NULL;
                        st->mat.tex_id_hash = 0;
                    }
                }
                break;
            case G_SETTILE: {
                uint8_t tile = (uint8_t)C1(24, 3);
                uint16_t tmem = (uint16_t)C0(0, 9);
                st->tile_tmem[tile] = tmem;
                if (tile == G_TX_RENDERTILE) {
                    st->mat.tex_fmt = (uint8_t)C0(21, 3);
                    st->mat.tex_siz = (uint8_t)C0(19, 2);
                    st->tile_line_bytes = C0(9, 9) * 8;
                    st->mat.tex_cmt = (uint8_t)C1(18, 2);
                    st->mat.tex_cms = (uint8_t)C1(8, 2);
                } else if (tile == G_TX_RENDERTILE + 1) {
                    st->mat.tex1_fmt = (uint8_t)C0(21, 3);
                    st->mat.tex1_siz = (uint8_t)C0(19, 2);
                    st->mat.tex1_cmt = (uint8_t)C1(18, 2);
                    st->mat.tex1_cms = (uint8_t)C1(8, 2);
                    st->has_tile1 = true;
                }
                break;
            }
            case G_SETTILESIZE: {
                uint8_t tile = (uint8_t)C1(24, 3);
                if (tile == G_TX_RENDERTILE) {
                    st->tile_uls = (uint16_t)C0(12, 12);
                    st->tile_ult = (uint16_t)C0(0, 12);
                    st->tile_lrs = (uint16_t)C1(12, 12);
                    st->tile_lrt = (uint16_t)C1(0, 12);
                    st->mat.tex_width  = ((st->tile_lrs - st->tile_uls) >> G_TEXTURE_IMAGE_FRAC) + 1;
                    st->mat.tex_height = ((st->tile_lrt - st->tile_ult) >> G_TEXTURE_IMAGE_FRAC) + 1;
                } else if (tile == G_TX_RENDERTILE + 1) {
                    uint16_t uls = (uint16_t)C0(12, 12);
                    uint16_t ult = (uint16_t)C0(0, 12);
                    uint16_t lrs = (uint16_t)C1(12, 12);
                    uint16_t lrt = (uint16_t)C1(0, 12);
                    st->mat.tex1_width  = ((lrs - uls) >> G_TEXTURE_IMAGE_FRAC) + 1;
                    st->mat.tex1_height = ((lrt - ult) >> G_TEXTURE_IMAGE_FRAC) + 1;
                    st->has_tile1 = true;
                }
                break;
            }
            case G_LOADBLOCK:
            case G_LOADTILE: {
                uint8_t tile = (uint8_t)C1(24, 3);
                uint16_t tmem = st->tile_tmem[tile];
                if (st->has_tile1 && st->tile_tmem[1] != st->tile_tmem[0] && tmem == st->tile_tmem[1]) {
                    st->mat.tex1_addr = st->pending_timg;
                } else if (st->has_tile1) {
                    st->mat.tex_addr = st->pending_timg;
                    st->mat.tex_id_hash = st->pending_timg ? hash_ptr(st->pending_timg) : 0;
                }
                break;
            }
            case G_LOADTLUT:
                st->mat.pal_addr = st->pending_timg ? st->pending_timg : st->mat.tex_addr;
                break;
            case G_SETENVCOLOR:
                st->mat.env_color[0] = (uint8_t)C1(24, 8);
                st->mat.env_color[1] = (uint8_t)C1(16, 8);
                st->mat.env_color[2] = (uint8_t)C1(8, 8);
                st->mat.env_color[3] = (uint8_t)C1(0, 8);
                st->mat.state_flags |= SM64_MAT_HAS_ENV;
                break;
            case G_SETPRIMCOLOR:
                st->mat.prim_color[0] = (uint8_t)C1(24, 8);
                st->mat.prim_color[1] = (uint8_t)C1(16, 8);
                st->mat.prim_color[2] = (uint8_t)C1(8, 8);
                st->mat.prim_color[3] = (uint8_t)C1(0, 8);
                st->mat.state_flags |= SM64_MAT_HAS_PRIM;
                break;
            case G_SETFOGCOLOR:
                st->mat.fog_color[0] = (uint8_t)C1(24, 8);
                st->mat.fog_color[1] = (uint8_t)C1(16, 8);
                st->mat.fog_color[2] = (uint8_t)C1(8, 8);
                st->mat.fog_color[3] = (uint8_t)C1(0, 8);
                st->mat.state_flags |= SM64_MAT_HAS_FOG;
                break;
            case G_SETCOMBINE:
                st->mat.cc_w0 = cmd->words.w0;
                st->mat.cc_w1 = cmd->words.w1;
                st->mat.state_flags |= SM64_MAT_HAS_CC;
                break;
            default:
                break;
        }
        ++cmd;
    }
    st->depth--;
}

static void compute_mesh_bounds(StaticMesh *mesh) {
    if (!mesh || mesh->vertex_count == 0 || !mesh->vertices) {
        if (mesh) {
            memset(mesh->bounds_center, 0, sizeof(mesh->bounds_center));
            mesh->bounds_radius = 0.0f;
        }
        return;
    }
    float bmin[3] = { (float)mesh->vertices[0].pos[0], (float)mesh->vertices[0].pos[1], (float)mesh->vertices[0].pos[2] };
    float bmax[3] = { bmin[0], bmin[1], bmin[2] };
    for (uint32_t i = 1; i < mesh->vertex_count; i++) {
        for (int k = 0; k < 3; k++) {
            float v = (float)mesh->vertices[i].pos[k];
            if (v < bmin[k]) bmin[k] = v;
            if (v > bmax[k]) bmax[k] = v;
        }
    }
    float c[3] = { 0.5f * (bmin[0] + bmax[0]), 0.5f * (bmin[1] + bmax[1]), 0.5f * (bmin[2] + bmax[2]) };
    float max_r2 = 0.0f;
    for (uint32_t i = 0; i < mesh->vertex_count; i++) {
        float dx = (float)mesh->vertices[i].pos[0] - c[0];
        float dy = (float)mesh->vertices[i].pos[1] - c[1];
        float dz = (float)mesh->vertices[i].pos[2] - c[2];
        float r2 = dx * dx + dy * dy + dz * dz;
        if (r2 > max_r2) max_r2 = r2;
    }
    mesh->bounds_center[0] = c[0];
    mesh->bounds_center[1] = c[1];
    mesh->bounds_center[2] = c[2];
    mesh->bounds_radius = sqrtf(max_r2);
}

bool dl2mesh_bake_ex(const void *root_dl, StaticMesh *out_mesh, StaticMaterial *out_trailing_mat) {
    if (!root_dl || !out_mesh) return false;
    BakerState st;
    memset(&st, 0, sizeof(st));
    for (int i = 0; i < 64; i++) {
        st.vtx_buf[i].v.ob[0] = (s16)i;
    }
    st.mat.state_flags = SM64_MAT_HAS_STATE_FLAGS;
    st.mat.geometry_mode = G_ZBUFFER | G_SHADE | G_CULL_BACK | G_LIGHTING | G_SHADING_SMOOTH;
    st.mat.other_mode_h = G_TF_BILERP;
    st.mat.num_lights = 2;
    st.mat.tex_scale_s = 0xFFFF;
    st.mat.tex_scale_t = 0xFFFF;
    memset(st.mat.env_color, 255, sizeof(st.mat.env_color));
    memset(st.mat.prim_color, 255, sizeof(st.mat.prim_color));

    run_dl(&st, (const Gfx *)root_dl);

    out_mesh->vertices = st.vertices;
    out_mesh->vertex_count = st.vertex_count;
    out_mesh->indices = st.indices;
    out_mesh->index_count = st.index_count;
    out_mesh->submeshes = st.submeshes;
    out_mesh->submesh_count = st.submesh_count;
    compute_mesh_bounds(out_mesh);
    if (out_trailing_mat) {
        *out_trailing_mat = st.mat;
    }
    return true;
}

bool dl2mesh_bake(const void *root_dl, StaticMesh *out_mesh) {
    return dl2mesh_bake_ex(root_dl, out_mesh, NULL);
}

void dl2mesh_free(StaticMesh *mesh) {
    if (!mesh) return;
    free(mesh->vertices);
    free(mesh->indices);
    free(mesh->submeshes);
    memset(mesh, 0, sizeof(*mesh));
}

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t vertex_count;
    uint32_t index_count;
    uint32_t submesh_count;
} MeshFileHeader;

bool dl2mesh_save_file(const char *path, const StaticMesh *mesh) {
    FILE *f = fopen(path, "wb");
    if (!f) return false;

    MeshFileHeader hdr = {
        SM64_MESH_MAGIC,
        SM64_MESH_VERSION,
        mesh->vertex_count,
        mesh->index_count,
        mesh->submesh_count
    };
    fwrite(&hdr, sizeof(hdr), 1, f);
    if (mesh->vertex_count) fwrite(mesh->vertices, sizeof(StaticVertex), mesh->vertex_count, f);
    if (mesh->index_count)  fwrite(mesh->indices, sizeof(uint32_t), mesh->index_count, f);
    for (uint32_t i = 0; i < mesh->submesh_count; i++) {
        StaticSubMesh sm = mesh->submeshes[i];
        sm.material.tex_addr = NULL;
        sm.material.pal_addr = NULL;
        fwrite(&sm, sizeof(StaticSubMesh), 1, f);
    }
    fclose(f);
    return true;
}

bool dl2mesh_load_file(const char *path, StaticMesh *out_mesh) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;

    MeshFileHeader hdr;
    if (fread(&hdr, sizeof(hdr), 1, f) != 1 || hdr.magic != SM64_MESH_MAGIC || hdr.version != SM64_MESH_VERSION) {
        fclose(f);
        return false;
    }

    memset(out_mesh, 0, sizeof(*out_mesh));
    out_mesh->vertex_count = hdr.vertex_count;
    out_mesh->index_count = hdr.index_count;
    out_mesh->submesh_count = hdr.submesh_count;

    if (hdr.vertex_count) {
        out_mesh->vertices = (StaticVertex *)malloc(hdr.vertex_count * sizeof(StaticVertex));
        fread(out_mesh->vertices, sizeof(StaticVertex), hdr.vertex_count, f);
    }
    if (hdr.index_count) {
        out_mesh->indices = (uint32_t *)malloc(hdr.index_count * sizeof(uint32_t));
        fread(out_mesh->indices, sizeof(uint32_t), hdr.index_count, f);
    }
    if (hdr.submesh_count) {
        out_mesh->submeshes = (StaticSubMesh *)malloc(hdr.submesh_count * sizeof(StaticSubMesh));
        fread(out_mesh->submeshes, sizeof(StaticSubMesh), hdr.submesh_count, f);
    }
    compute_mesh_bounds(out_mesh);
    fclose(f);
    return true;
}
