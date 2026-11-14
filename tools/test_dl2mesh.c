#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

#ifndef _LANGUAGE_C
# define _LANGUAGE_C
#endif
#include <types.h>
#include <PR/gbi.h>

#include "../src/pc/gfx/gfx.h"

// Include real SM64 actor models directly to test against authentic Display Lists
#include "actors/blue_coin_switch/model.inc.c"
#include "actors/amp/model.inc.c"
#include "actors/bobomb/model.inc.c"
#include "actors/mario/model.inc.c"

// Independent reference Display List evaluator (flat triangle list, no deduplication)
typedef struct {
    StaticVertex verts[3];
    StaticMaterial mat;
} RefTriangle;

typedef struct {
    RefTriangle *tris;
    uint32_t count;
    uint32_t cap;
    Vtx vtx_buf[64];
    StaticMaterial mat;
} RefEvaluator;

static uint64_t ref_hash_ptr(const void *p) {
    uint64_t x = (uint64_t)(uintptr_t)p;
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccduLL;
    x ^= x >> 33;
    return x;
}

static void ref_push_tri(RefEvaluator *ev, uint8_t i0, uint8_t i1, uint8_t i2) {
    if (ev->count >= ev->cap) {
        ev->cap = ev->cap ? ev->cap * 2 : 256;
        ev->tris = (RefTriangle *)realloc(ev->tris, ev->cap * sizeof(RefTriangle));
    }
    RefTriangle *t = &ev->tris[ev->count++];
    uint8_t idx[3] = {i0, i1, i2};
    for (int k = 0; k < 3; k++) {
        const Vtx *v = &ev->vtx_buf[idx[k]];
        t->verts[k].pos[0] = v->v.ob[0];
        t->verts[k].pos[1] = v->v.ob[1];
        t->verts[k].pos[2] = v->v.ob[2];
        t->verts[k].tc[0]  = v->v.tc[0];
        t->verts[k].tc[1]  = v->v.tc[1];
        t->verts[k].cn[0]  = v->v.cn[0];
        t->verts[k].cn[1]  = v->v.cn[1];
        t->verts[k].cn[2]  = v->v.cn[2];
        t->verts[k].cn[3]  = v->v.cn[3];
    }
    t->mat = ev->mat;
}

#define RC0(pos, width) ((cmd->words.w0 >> (pos)) & ((1U << (width)) - 1))
#define RC1(pos, width) ((cmd->words.w1 >> (pos)) & ((1U << (width)) - 1))

static void ref_eval_dl(RefEvaluator *ev, const Gfx *cmd) {
    for (;;) {
        uint32_t op = cmd->words.w0 >> 24;
        switch (op) {
            case G_DL: {
                const Gfx *target = (const Gfx *)(uintptr_t)cmd->words.w1;
                if (RC0(16, 1) == 0) ref_eval_dl(ev, target);
                else { cmd = target; --cmd; }
                break;
            }
            case (uint8_t)G_ENDDL:
                return;
            case G_VTX: {
                size_t n = RC0(12, 8);
                size_t dest = RC0(1, 7) - n;
                const Vtx *src = (const Vtx *)(uintptr_t)cmd->words.w1;
                if (dest + n <= 64) memcpy(&ev->vtx_buf[dest], src, n * sizeof(Vtx));
                break;
            }
            case (uint8_t)G_TRI1:
                ref_push_tri(ev, RC0(16, 8) / 2, RC0(8, 8) / 2, RC0(0, 8) / 2);
                break;
            case (uint8_t)G_TRI2:
                ref_push_tri(ev, RC0(16, 8) / 2, RC0(8, 8) / 2, RC0(0, 8) / 2);
                ref_push_tri(ev, RC1(16, 8) / 2, RC1(8, 8) / 2, RC1(0, 8) / 2);
                break;
            case G_GEOMETRYMODE:
                ev->mat.geometry_mode = (ev->mat.geometry_mode & RC0(0, 24)) | cmd->words.w1;
                break;
            case (uint8_t)G_TEXTURE:
                ev->mat.tex_scale_s = (uint16_t)RC1(16, 16);
                ev->mat.tex_scale_t = (uint16_t)RC1(0, 16);
                ev->mat.tex_on = RC0(1, 7) != 0;
                ev->mat.state_flags |= SM64_MAT_HAS_TEX;
                break;
            case G_MOVEMEM:
                if (RC0(0, 8) == G_MV_LIGHT) {
                    int li = (RC0(8, 8) * 8) / 24 - 2;
                    int num_dir = ev->mat.num_lights > 0 ? (int)ev->mat.num_lights - 1 : 1;
                    const Light_t *l = (const Light_t *)(uintptr_t)cmd->words.w1;
                    if (li == num_dir) {
                        memcpy(ev->mat.ambient_col, l->col, 3);
                        ev->mat.state_flags |= SM64_MAT_HAS_LIGHTS;
                    } else if (li >= 0 && li < num_dir && li < 2) {
                        memcpy(ev->mat.light_dirs[li], l->dir, 3);
                        memcpy(ev->mat.light_cols[li], l->col, 3);
                        ev->mat.state_flags |= SM64_MAT_HAS_LIGHTS;
                    }
                }
                break;
            case (uint8_t)G_MOVEWORD:
                if (RC0(16, 8) == G_MW_NUMLIGHT) {
                    ev->mat.num_lights = (uint8_t)(cmd->words.w1 / 24 + 1);
                    ev->mat.state_flags |= SM64_MAT_HAS_LIGHTS;
                }
                break;
            case G_SETTIMG:
                ev->mat.tex_addr = (const void *)(uintptr_t)cmd->words.w1;
                ev->mat.tex_id_hash = ref_hash_ptr(ev->mat.tex_addr);
                break;
            case G_SETTILE:
                if (RC1(24, 3) == G_TX_RENDERTILE) {
                    ev->mat.tex_fmt = (uint8_t)RC0(21, 3);
                    ev->mat.tex_siz = (uint8_t)RC0(19, 2);
                    ev->mat.tex_cmt = (uint8_t)RC1(18, 2);
                    ev->mat.tex_cms = (uint8_t)RC1(8, 2);
                }
                break;
            case G_SETTILESIZE:
                if (RC1(24, 3) == G_TX_RENDERTILE) {
                    uint16_t uls = (uint16_t)RC0(12, 12);
                    uint16_t ult = (uint16_t)RC0(0, 12);
                    uint16_t lrs = (uint16_t)RC1(12, 12);
                    uint16_t lrt = (uint16_t)RC1(0, 12);
                    ev->mat.tex_width  = ((lrs - uls) >> G_TEXTURE_IMAGE_FRAC) + 1;
                    ev->mat.tex_height = ((lrt - ult) >> G_TEXTURE_IMAGE_FRAC) + 1;
                }
                break;
            case G_LOADTLUT:
                ev->mat.pal_addr = ev->mat.tex_addr;
                break;
            case G_SETENVCOLOR:
                ev->mat.env_color[0] = (uint8_t)RC1(24, 8);
                ev->mat.env_color[1] = (uint8_t)RC1(16, 8);
                ev->mat.env_color[2] = (uint8_t)RC1(8, 8);
                ev->mat.env_color[3] = (uint8_t)RC1(0, 8);
                ev->mat.state_flags |= SM64_MAT_HAS_ENV;
                break;
            case G_SETPRIMCOLOR:
                ev->mat.prim_color[0] = (uint8_t)RC1(24, 8);
                ev->mat.prim_color[1] = (uint8_t)RC1(16, 8);
                ev->mat.prim_color[2] = (uint8_t)RC1(8, 8);
                ev->mat.prim_color[3] = (uint8_t)RC1(0, 8);
                ev->mat.state_flags |= SM64_MAT_HAS_PRIM;
                break;
            case G_SETFOGCOLOR:
                ev->mat.fog_color[0] = (uint8_t)RC1(24, 8);
                ev->mat.fog_color[1] = (uint8_t)RC1(16, 8);
                ev->mat.fog_color[2] = (uint8_t)RC1(8, 8);
                ev->mat.fog_color[3] = (uint8_t)RC1(0, 8);
                ev->mat.state_flags |= SM64_MAT_HAS_FOG;
                break;
            case G_SETCOMBINE:
                ev->mat.cc_w0 = cmd->words.w0;
                ev->mat.cc_w1 = cmd->words.w1;
                ev->mat.state_flags |= SM64_MAT_HAS_CC;
                break;
            default:
                break;
        }
        ++cmd;
    }
}

static void verify_model(const char *name, const Gfx *dl, const char *tmp_path) {
    StaticMesh mesh;
    if (!dl2mesh_bake(dl, &mesh)) {
        fprintf(stderr, "[FAIL] %s: dl2mesh_bake returned false\n", name);
        exit(1);
    }

    RefEvaluator ref;
    memset(&ref, 0, sizeof(ref));
    ref.mat.state_flags = SM64_MAT_HAS_STATE_FLAGS;
    ref.mat.geometry_mode = G_ZBUFFER | G_SHADE | G_CULL_BACK | G_LIGHTING | G_SHADING_SMOOTH;
    ref.mat.other_mode_h = G_TF_BILERP;
    ref.mat.num_lights = 2;
    ref.mat.tex_scale_s = 0xFFFF;
    ref.mat.tex_scale_t = 0xFFFF;
    memset(ref.mat.env_color, 255, sizeof(ref.mat.env_color));
    memset(ref.mat.prim_color, 255, sizeof(ref.mat.prim_color));
    ref_eval_dl(&ref, dl);

    if (mesh.index_count != ref.count * 3) {
        fprintf(stderr, "[FAIL] %s: triangle count mismatch (mesh=%u, ref=%u)\n",
                name, mesh.index_count / 3, ref.count);
        exit(1);
    }

    // Compare every single triangle, vertex, UV, normal/color, and material against original DL
    uint32_t tri_idx = 0;
    for (uint32_t s = 0; s < mesh.submesh_count; s++) {
        const StaticSubMesh *sm = &mesh.submeshes[s];
        for (uint32_t i = 0; i < sm->index_count; i += 3) {
            const RefTriangle *rt = &ref.tris[tri_idx];
            if (memcmp(&sm->material, &rt->mat, sizeof(StaticMaterial)) != 0) {
                fprintf(stderr, "[FAIL] %s: material mismatch at tri %u (submesh %u)\n", name, tri_idx, s);
                exit(1);
            }
            for (int k = 0; k < 3; k++) {
                uint32_t vi = mesh.indices[sm->index_offset + i + k];
                const StaticVertex *mv = &mesh.vertices[vi];
                if (memcmp(mv, &rt->verts[k], sizeof(StaticVertex)) != 0) {
                    fprintf(stderr, "[FAIL] %s: vertex mismatch at tri %u corner %d\n", name, tri_idx, k);
                    exit(1);
                }
            }
            tri_idx++;
        }
    }

    // Verify binary save + reload roundtrip
    if (!dl2mesh_save_file(tmp_path, &mesh)) {
        fprintf(stderr, "[FAIL] %s: save_file failed\n", name);
        exit(1);
    }
    StaticMesh reloaded;
    if (!dl2mesh_load_file(tmp_path, &reloaded)) {
        fprintf(stderr, "[FAIL] %s: load_file failed\n", name);
        exit(1);
    }
    assert(reloaded.vertex_count == mesh.vertex_count);
    assert(reloaded.index_count == mesh.index_count);
    assert(reloaded.submesh_count == mesh.submesh_count);
    assert(memcmp(reloaded.vertices, mesh.vertices, mesh.vertex_count * sizeof(StaticVertex)) == 0);
    assert(memcmp(reloaded.indices, mesh.indices, mesh.index_count * sizeof(uint32_t)) == 0);
    for (uint32_t s = 0; s < mesh.submesh_count; s++) {
        StaticMaterial m1 = mesh.submeshes[s].material;
        StaticMaterial m2 = reloaded.submeshes[s].material;
        m1.tex_addr = m2.tex_addr = NULL;
        m1.pal_addr = m2.pal_addr = NULL;
        assert(memcmp(&m1, &m2, sizeof(StaticMaterial)) == 0);
    }

    printf("[PASS] %-20s | tris=%3u | unique_verts=%3u (raw=%3u) | submeshes=%2u | exact 100%% parity + disk roundtrip OK\n",
           name, mesh.index_count / 3, mesh.vertex_count, mesh.index_count, mesh.submesh_count);

    dl2mesh_free(&reloaded);
    dl2mesh_free(&mesh);
    free(ref.tris);
}

int main(void) {
    const char *tmp = "C:/Users/PC/.gemini/antigravity/brain/e666eb7a-c255-4ed3-9a87-d6dff036de3e/scratch/test_out.sm64mesh";

    verify_model("blue_coin_switch", blue_coin_switch_seg8_dl_08000E08, tmp);
    verify_model("amp_electricity",  amp_seg8_dl_08002BA0, tmp);
    verify_model("amp_eyes",         amp_seg8_dl_08002C88, tmp);
    verify_model("amp_mouth",        amp_seg8_dl_08002D70, tmp);
    verify_model("bobomb_eyes",      bobomb_seg8_dl_08022B58, tmp);
    verify_model("bobomb_eyes_blink",bobomb_seg8_dl_08022B88, tmp);
    verify_model("mario_butt",       mario_butt, tmp);
    verify_model("mario_torso",      mario_torso, tmp);
    verify_model("mario_left_arm",   mario_left_arm, tmp);
    verify_model("mario_left_forearm_shared_dl", mario_left_forearm_shared_dl, tmp);

    printf("ALL DL2MESH TESTS PASSED!\n");
    return 0;
}
