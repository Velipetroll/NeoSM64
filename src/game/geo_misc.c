#include <PR/ultratypes.h>

#include "sm64.h"
#include "geo_misc.h"

#include "area.h"
#include "engine/math_util.h"
#include "level_update.h"
#include "levels/castle_inside/header.h"
#include "levels/ending/header.h"
#include "levels/rr/header.h"
#include "mario.h"
#include "mario_actions_cutscene.h"
#include "memory.h"
#include "object_list_processor.h"
#include "rendering_graph_node.h"
#include "save_file.h"
#include "segment2.h"
#include <string.h>
#include "pc/gfx/gfx.h"

/**
 * @file geo_misc.c
 * This file contains miscellaneous geo_asm scripts.
 *
 * In particular, it builds:
 *   - the light that shows the player where to look for Tower of the Wing Cap,
 *   - the flying carpets seen in Rainbow Ride, and
 *   - the end screen displaying Peach's delicious cake.
 */

#define NUM_FLYING_CARPET_VERTICES 21
extern const s16 flying_carpet_static_vertex_data[NUM_FLYING_CARPET_VERTICES];

static s16 sCurAreaTimer = 1;
static s16 sPrevAreaTimer = 0;
static s16 sFlyingCarpetRippleTimer = 0;

s8 gFlyingCarpetState;

/**
 * Create a vertex with the given parameters and insert it into `vtx` at
 * position `n`.
 *
 * Texture coordinates are s10.5 fixed-point, which means you should left-shift the actual coordinates by 5.
 */
void make_vertex(Vtx *vtx, s32 n, f32 x, f32 y, f32 z, s16 tx, s16 ty, u8 r, u8 g, u8 b, u8 a) {
    vtx[n].v.ob[0] = x;
    vtx[n].v.ob[1] = y;
    vtx[n].v.ob[2] = z;

    vtx[n].v.flag = 0;

    vtx[n].v.tc[0] = tx;
    vtx[n].v.tc[1] = ty;

    vtx[n].v.cn[0] = r;
    vtx[n].v.cn[1] = g;
    vtx[n].v.cn[2] = b;
    vtx[n].v.cn[3] = a;
}

/**
 * Round `num` to the nearest `s16`.
 */
s16 round_float(f32 num) {
    // Note that double literals are used here, rather than float literals.
    if (num >= 0.0) {
        return num + 0.5;
    } else {
        return num - 0.5;
    }
}

/**
 * Create a display list for the light in the castle lobby that shows the
 * player where to look to enter Tower of the Wing Cap.
 */
Gfx *geo_exec_inside_castle_light(s32 callContext, struct GraphNode *node, f32 mtx[4][4]) {
    s32 flags;
    struct GraphNodeGenerated *generatedNode;
    Gfx *displayList = NULL;

    if (callContext == GEO_CONTEXT_RENDER) {
        flags = save_file_get_flags();
        if (gHudDisplay.stars >= 10 && (flags & SAVE_FLAG_HAVE_WING_CAP) == 0) {
            generatedNode = (struct GraphNodeGenerated *) node;
            generatedNode->fnNode.node.flags = (generatedNode->fnNode.node.flags & 0xFF) | 0x500;
            rq_push_static_mesh(dl_castle_lobby_wing_cap_light, mtx,
                                (gCurGraphNodeMasterList && (gCurGraphNodeMasterList->node.flags & GRAPH_RENDER_Z_BUFFER)),
                                5);
        }
    }

    return displayList;
}

/**
 * Update static timer variables that control the flying carpets' ripple effect.
 */
Gfx *geo_exec_flying_carpet_timer_update(s32 callContext, UNUSED struct GraphNode *node,
                                         UNUSED f32 mtx[4][4]) {
    if (callContext != GEO_CONTEXT_RENDER) {
        sFlyingCarpetRippleTimer = 0;
        sPrevAreaTimer = gAreaUpdateCounter - 1;
        sCurAreaTimer = gAreaUpdateCounter;
        gFlyingCarpetState = FLYING_CARPET_IDLE;
    } else {
        sPrevAreaTimer = sCurAreaTimer;
        sCurAreaTimer = gAreaUpdateCounter;
        if (sPrevAreaTimer != sCurAreaTimer) {
            sFlyingCarpetRippleTimer += 0x400;
        }
    }

    return NULL;
}

/**
 * Create a display list for a flying carpet with dynamic ripples.
 */
Gfx *geo_exec_flying_carpet_create(s32 callContext, struct GraphNode *node, UNUSED f32 mtx[4][4]) {
    s16 n, row, col, x, y, z, tx, ty;
    struct GraphNodeGenerated *generatedNode = (struct GraphNodeGenerated *) node;

    s16 *sp64 = segmented_to_virtual(&flying_carpet_static_vertex_data);
    Gfx *displayList = NULL;
    struct Object *curGraphNodeObject;

    if (callContext == GEO_CONTEXT_RENDER) {
        static const uint8_t half_idx[36] = {
            0,  1,  3,   3,  1,  4,
            1,  2,  4,   4,  2,  5,
            3,  4,  6,   6,  4,  7,
            4,  5,  7,   7,  5,  8,
            6,  7,  9,   9,  7, 10,
            7,  8, 10,  10,  8, 11
        };
        RenderVertex rv_pool[NUM_FLYING_CARPET_VERTICES];
        RenderVertex tris[72];
        generatedNode->fnNode.node.flags = (generatedNode->fnNode.node.flags & 0xFF) | 0x100;

        for (n = 0; n <= 20; n++) {
            row = n / 3;
            col = n % 3;

            x = sp64[n * 4 + 0];
            y = round_float(sins(sFlyingCarpetRippleTimer + (row << 12) + (col << 14)) * 20.0);
            z = sp64[n * 4 + 1];
            tx = sp64[n * 4 + 2];
            ty = sp64[n * 4 + 3];

            rv_pool[n].pos[0] = (float)x;
            rv_pool[n].pos[1] = (float)y;
            rv_pool[n].pos[2] = (float)z;
            rv_pool[n].color_or_normal[0] = 0.0f;
            rv_pool[n].color_or_normal[1] = 1.0f;
            rv_pool[n].color_or_normal[2] = 0.0f;
            rv_pool[n].color_or_normal[3] = 1.0f;
            rv_pool[n].uv[0] = (float)tx / 32.0f + 0.5f;
            rv_pool[n].uv[1] = (float)ty / 32.0f + 0.5f;
        }
        for (int i = 0; i < 36; i++) {
            tris[i]      = rv_pool[half_idx[i]];
            tris[36 + i] = rv_pool[9 + half_idx[i]];
        }

        StaticMaterial mat;
        memset(&mat, 0, sizeof(mat));
        const Gfx cc = gsDPSetCombineMode(G_CC_MODULATERGB, G_CC_MODULATERGB);
        mat.cc_w0 = cc.words.w0;
        mat.cc_w1 = cc.words.w1;
        mat.geometry_mode = G_ZBUFFER | G_SHADE | G_LIGHTING | G_SHADING_SMOOTH;
        mat.other_mode_l = Z_UPD;
        mat.num_lights = 1;
        mat.ambient_col[0] = 0x5f; mat.ambient_col[1] = 0x5f; mat.ambient_col[2] = 0x5f;
        mat.light_cols[0][0] = 0xff; mat.light_cols[0][1] = 0xff; mat.light_cols[0][2] = 0xff;
        mat.light_dirs[0][0] = 0x28; mat.light_dirs[0][1] = 0x28; mat.light_dirs[0][2] = 0x28;

        rq_push_dynamic_tris_layered(tris, 72, &mat, (const float (*)[4])mtx,
                                     texture_quarter_flying_carpet, G_IM_FMT_RGBA, G_IM_SIZ_16b,
                                     32, 32, G_TX_CLAMP, G_TX_CLAMP, true, 1);

        curGraphNodeObject = (struct Object *) gCurGraphNodeObject;
        if (gMarioObject->platform == curGraphNodeObject) {
            gFlyingCarpetState = FLYING_CARPET_MOVING_WITH_MARIO;
        } else if (curGraphNodeObject->oForwardVel != 0.0) {
            gFlyingCarpetState = FLYING_CARPET_MOVING_WITHOUT_MARIO;
        } else {
            gFlyingCarpetState = FLYING_CARPET_IDLE;
        }
    }

    return displayList;
}

/**
 * Create a display list for the end screen with Peach's delicious cake.
 */
Gfx *geo_exec_cake_end_screen(s32 callContext, struct GraphNode *node, UNUSED f32 mtx[4][4]) {
    struct GraphNodeGenerated *generatedNode = (struct GraphNodeGenerated *) node;
    Gfx *displayList = NULL;

    if (callContext == GEO_CONTEXT_RENDER) {
        generatedNode->fnNode.node.flags = (generatedNode->fnNode.node.flags & 0xFF) | 0x100;
        float id_mat[4][4];
        rq_2d_mtx_identity();
        rq_2d_mtx_top(id_mat);
        rq_push_mesh_2d(dl_cake_end_screen, id_mat);
#ifdef VERSION_EU
        switch (eu_get_language()) {
            case LANGUAGE_ENGLISH:
                rq_push_mesh_2d(dl_cake_end_screen_eu_070296F8, id_mat);
                break;
            case LANGUAGE_FRENCH:
                rq_push_mesh_2d(dl_cake_end_screen_eu_07029768, id_mat);
                break;
            case LANGUAGE_GERMAN:
                rq_push_mesh_2d(dl_cake_end_screen_eu_070297D8, id_mat);
                break;
        }
#endif
    }

    return displayList;
}
