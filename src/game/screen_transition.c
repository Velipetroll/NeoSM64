#include <PR/ultratypes.h>
#include <PR/gbi.h>

#include "area.h"
#include "camera.h"
#include "engine/graph_node.h"
#include "engine/math_util.h"
#include "game/game_init.h"
#include "geo_misc.h"
#include "gfx_dimensions.h"
#include "memory.h"
#include "screen_transition.h"
#include "segment2.h"
#include "sm64.h"

#include <string.h>
#include "pc/gfx/gfx.h"

u8 sTransitionColorFadeCount[4] = { 0 };
u16 sTransitionTextureFadeCount[2] = { 0 };

s32 set_and_reset_transition_fade_timer(s8 fadeTimer, u8 transTime) {
    s32 reset = FALSE;

    sTransitionColorFadeCount[fadeTimer]++;

    if (sTransitionColorFadeCount[fadeTimer] == transTime) {
        sTransitionColorFadeCount[fadeTimer] = 0;
        sTransitionTextureFadeCount[fadeTimer] = 0;
        reset = TRUE;
    }
    return reset;
}

u8 set_transition_color_fade_alpha_interp(s8 fadeType, s8 fadeTimer, f32 interpolationFraction, u8 transTime) {
    u8 time;
    f32 cnt = (sTransitionColorFadeCount[fadeTimer] == 0)
                  ? 0.0f
                  : (sTransitionColorFadeCount[fadeTimer] - 1 + interpolationFraction);

    switch (fadeType) {
        case 0:
            time = cnt * 255.0f / (f32)(transTime - 1) + 0.5f; // fade in
            break;
        case 1:
            time = (1.0f - cnt / (f32)(transTime - 1)) * 255.0f + 0.5f; // fade out
            break;
    }
    return time;
}

u8 set_transition_color_fade_alpha(s8 fadeType, s8 fadeTimer, u8 transTime) {
    return set_transition_color_fade_alpha_interp(fadeType, fadeTimer, 1.0f, transTime);
}

Vtx *vertex_transition_color(struct WarpTransitionData *transData, u8 alpha) {
    Vtx *verts = alloc_display_list(4 * sizeof(*verts));
    u8 r = transData->red;
    u8 g = transData->green;
    u8 b = transData->blue;

    if (verts != NULL) {
        make_vertex(verts, 0, GFX_DIMENSIONS_FROM_LEFT_EDGE(0), 0, -1, 0, 0, r, g, b, alpha);
        make_vertex(verts, 1, GFX_DIMENSIONS_FROM_RIGHT_EDGE(0), 0, -1, 0, 0, r, g, b, alpha);
        make_vertex(verts, 2, GFX_DIMENSIONS_FROM_RIGHT_EDGE(0), SCREEN_HEIGHT, -1, 0, 0, r, g, b, alpha);
        make_vertex(verts, 3, GFX_DIMENSIONS_FROM_LEFT_EDGE(0), SCREEN_HEIGHT, -1, 0, 0, r, g, b, alpha);
    } else {
    }
    return verts;
}

s32 dl_transition_color_ex(s8 fadeTimer, u8 transTime, struct WarpTransitionData *transData, u8 alphaMid, u8 alphaCurr) {
    float x_left = GFX_DIMENSIONS_FROM_LEFT_EDGE(0);
    float x_right = GFX_DIMENSIONS_FROM_RIGHT_EDGE(0);
    float colMid[4] = {
        transData->red / 255.0f,
        transData->green / 255.0f,
        transData->blue / 255.0f,
        alphaMid / 255.0f
    };
    float colCurr[4] = {
        transData->red / 255.0f,
        transData->green / 255.0f,
        transData->blue / 255.0f,
        alphaCurr / 255.0f
    };
    rq_set_target_mask(RQ_TARGET_MID);
    rq_push_quad_2d(x_left, 0.0f, x_right - x_left, (float)SCREEN_HEIGHT,
                    NULL, 0, 0, 0, 0, colMid);
    rq_set_target_mask(RQ_TARGET_CURR);
    rq_push_quad_2d(x_left, 0.0f, x_right - x_left, (float)SCREEN_HEIGHT,
                    NULL, 0, 0, 0, 0, colCurr);
    rq_set_target_mask(RQ_TARGET_BOTH);
    return set_and_reset_transition_fade_timer(fadeTimer, transTime);
}

s32 dl_transition_color(s8 fadeTimer, u8 transTime, struct WarpTransitionData *transData, u8 alpha) {
    return dl_transition_color_ex(fadeTimer, transTime, transData, alpha, alpha);
}

s32 render_fade_transition_from_color(s8 fadeTimer, u8 transTime, struct WarpTransitionData *transData) {
    u8 alphaMid = set_transition_color_fade_alpha_interp(1, fadeTimer, 0.5f, transTime);
    u8 alphaCurr = set_transition_color_fade_alpha_interp(1, fadeTimer, 1.0f, transTime);

    return dl_transition_color_ex(fadeTimer, transTime, transData, alphaMid, alphaCurr);
}

s32 render_fade_transition_into_color(s8 fadeTimer, u8 transTime, struct WarpTransitionData *transData) {
    u8 alphaMid = set_transition_color_fade_alpha_interp(0, fadeTimer, 0.5f, transTime);
    u8 alphaCurr = set_transition_color_fade_alpha_interp(0, fadeTimer, 1.0f, transTime);

    return dl_transition_color_ex(fadeTimer, transTime, transData, alphaMid, alphaCurr);
}

s16 calc_tex_transition_radius(s8 fadeTimer, f32 interpolationFraction, s8 transTime, struct WarpTransitionData *transData) {
    f32 texRadius = transData->endTexRadius - transData->startTexRadius;
    f32 radiusTime = (sTransitionColorFadeCount[fadeTimer] == 0 ? 0.0f
                      : sTransitionColorFadeCount[fadeTimer] - 1 + interpolationFraction) * texRadius / (f32)(transTime - 1);
    f32 result = transData->startTexRadius + radiusTime;

    return (s16)(result + 0.5);
}

f32 calc_tex_transition_time(s8 fadeTimer, s8 transTime, struct WarpTransitionData *transData) {
    f32 startX = transData->startTexX;
    f32 startY = transData->startTexY;
    f32 endX = transData->endTexX;
    f32 endY = transData->endTexY;
    f32 sqrtfXY = sqrtf((startX - endX) * (startX - endX) + (startY - endY) * (startY - endY));
    f32 result = (f32) sTransitionColorFadeCount[fadeTimer] * sqrtfXY / (f32)(transTime - 1);

    return result;
}

u16 convert_tex_transition_angle_to_pos(struct WarpTransitionData *transData) {
    f32 x = transData->endTexX - transData->startTexX;
    f32 y = transData->endTexY - transData->startTexY;

    return atan2s(x, y);
}

s16 center_tex_transition_x(struct WarpTransitionData *transData, f32 texTransTime, u16 texTransPos) {
    f32 x = transData->startTexX + coss(texTransPos) * texTransTime;

    return (s16)(x + 0.5);
}

s16 center_tex_transition_y(struct WarpTransitionData *transData, f32 texTransTime, u16 texTransPos) {
    f32 y = transData->startTexY + sins(texTransPos) * texTransTime;

    return (s16)(y + 0.5);
}

void make_tex_transition_vertex(Vtx *verts, s32 n, s8 fadeTimer, struct WarpTransitionData *transData, s16 centerTransX, s16 centerTransY,
                   s16 texRadius1, s16 texRadius2, s16 tx, s16 ty) {
    u8 r = transData->red;
    u8 g = transData->green;
    u8 b = transData->blue;
    u16 zeroTimer = sTransitionTextureFadeCount[fadeTimer];
    f32 centerX = texRadius1 * coss(zeroTimer) - texRadius2 * sins(zeroTimer) + centerTransX;
    f32 centerY = texRadius1 * sins(zeroTimer) + texRadius2 * coss(zeroTimer) + centerTransY;
    s16 x = round_float(centerX);
    s16 y = round_float(centerY);

    make_vertex(verts, n, x, y, -1, tx * 32, ty * 32, r, g, b, 255);
}

void load_tex_transition_vertex(Vtx *verts, s8 fadeTimer, struct WarpTransitionData *transData, s16 centerTransX, s16 centerTransY,
                   s16 texTransRadius, s8 transTexType) {
    switch (transTexType) {
        case TRANS_TYPE_MIRROR:
            make_tex_transition_vertex(verts, 0, fadeTimer, transData, centerTransX, centerTransY, -texTransRadius, -texTransRadius, -31, 63);
            make_tex_transition_vertex(verts, 1, fadeTimer, transData, centerTransX, centerTransY, texTransRadius, -texTransRadius, 31, 63);
            make_tex_transition_vertex(verts, 2, fadeTimer, transData, centerTransX, centerTransY, texTransRadius, texTransRadius, 31, 0);
            make_tex_transition_vertex(verts, 3, fadeTimer, transData, centerTransX, centerTransY, -texTransRadius, texTransRadius, -31, 0);
            break;
        case TRANS_TYPE_CLAMP:
            make_tex_transition_vertex(verts, 0, fadeTimer, transData, centerTransX, centerTransY, -texTransRadius, -texTransRadius, 0, 63);
            make_tex_transition_vertex(verts, 1, fadeTimer, transData, centerTransX, centerTransY, texTransRadius, -texTransRadius, 63, 63);
            make_tex_transition_vertex(verts, 2, fadeTimer, transData, centerTransX, centerTransY, texTransRadius, texTransRadius, 63, 0);
            make_tex_transition_vertex(verts, 3, fadeTimer, transData, centerTransX, centerTransY, -texTransRadius, texTransRadius, 0, 0);
            break;
    }
    make_tex_transition_vertex(verts, 4, fadeTimer, transData, centerTransX, centerTransY, -2000, -2000, 0, 0);
    make_tex_transition_vertex(verts, 5, fadeTimer, transData, centerTransX, centerTransY, 2000, -2000, 0, 0);
    make_tex_transition_vertex(verts, 6, fadeTimer, transData, centerTransX, centerTransY, 2000, 2000, 0, 0);
    make_tex_transition_vertex(verts, 7, fadeTimer, transData, centerTransX, centerTransY, -2000, 2000, 0, 0);
}

void *sTextureTransitionID[] = {
    texture_transition_star_half,
    texture_transition_circle_half,
    texture_transition_mario,
    texture_transition_bowser_half,
};

static void vtx_to_render_vert(const Vtx *v, RenderVertex *rv) {
    rv->pos[0] = (f32) v->n.ob[0];
    rv->pos[1] = (f32) v->n.ob[1];
    rv->pos[2] = (f32) v->n.ob[2];
    rv->color_or_normal[0] = v->v.cn[0] / 255.0f;
    rv->color_or_normal[1] = v->v.cn[1] / 255.0f;
    rv->color_or_normal[2] = v->v.cn[2] / 255.0f;
    rv->color_or_normal[3] = v->v.cn[3] / 255.0f;
    rv->uv[0] = v->n.tc[0] / 32.0f + 0.5f;
    rv->uv[1] = v->n.tc[1] / 32.0f + 0.5f;
}

static void push_indexed_verts_2d(const Vtx *verts, const u8 *indices, size_t tri_count,
                                  const StaticMaterial *mat, const void *tex_data,
                                  u8 fmt, u8 siz, u32 tex_w, u32 tex_h,
                                  u8 cms, u8 cmt, bool linear) {
    RenderVertex out[24];
    size_t vcount = tri_count * 3;
    for (size_t i = 0; i < vcount; i++) {
        vtx_to_render_vert(&verts[indices[i]], &out[i]);
    }
    static const float id_mat[4][4] = {
        {1.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 0.0f, 1.0f},
    };
    rq_push_dynamic_tris_2d(out, vcount, mat, id_mat, tex_data, fmt, siz, tex_w, tex_h, cms, cmt, linear);
}

s32 render_textured_transition(s8 fadeTimer, s8 transTime, struct WarpTransitionData *transData, s8 texID, s8 transTexType) {
    f32 texTransTime = calc_tex_transition_time(fadeTimer, transTime, transData);
    u16 texTransPos = convert_tex_transition_angle_to_pos(transData);
    s16 centerTransX = center_tex_transition_x(transData, texTransTime, texTransPos);
    s16 centerTransY = center_tex_transition_y(transData, texTransTime, texTransPos);
    s16 texTransRadius = calc_tex_transition_radius(fadeTimer, 1.0f, transTime, transData);
    s16 texTransRadiusMid = calc_tex_transition_radius(fadeTimer, 0.5f, transTime, transData);
    Vtx verts[8];
    Vtx vertsMid[8];
    load_tex_transition_vertex(verts, fadeTimer, transData, centerTransX, centerTransY, texTransRadius, transTexType);
    load_tex_transition_vertex(vertsMid, fadeTimer, transData, centerTransX, centerTransY, texTransRadiusMid, transTexType);

    static const u8 filled_idx[24] = {
        0, 4, 1,  1, 4, 5,
        1, 5, 2,  2, 5, 6,
        2, 6, 7,  2, 7, 3,
        3, 4, 0,  3, 7, 4,
    };
    static const u8 quad_idx[6] = { 0, 1, 2,  0, 2, 3 };

    StaticMaterial mat_fill;
    memset(&mat_fill, 0, sizeof(mat_fill));
    const Gfx cc_shade = gsDPSetCombineMode(G_CC_SHADE, G_CC_SHADE);
    mat_fill.cc_w0 = cc_shade.words.w0;
    mat_fill.cc_w1 = cc_shade.words.w1;
    mat_fill.other_mode_l = G_RM_AA_OPA_SURF;

    StaticMaterial mat_tex;
    memset(&mat_tex, 0, sizeof(mat_tex));
    const Gfx cc_mod = gsDPSetCombineMode(G_CC_MODULATEIDECALA, G_CC_MODULATEIDECALA);
    mat_tex.cc_w0 = cc_mod.words.w0;
    mat_tex.cc_w1 = cc_mod.words.w1;
    mat_tex.other_mode_l = FORCE_BL;
    u32 tex_w = (transTexType == TRANS_TYPE_MIRROR) ? 32 : 64;
    u8 cm = (transTexType == TRANS_TYPE_MIRROR) ? (G_TX_WRAP | G_TX_MIRROR) : G_TX_CLAMP;

    rq_set_target_mask(RQ_TARGET_MID);
    push_indexed_verts_2d(vertsMid, filled_idx, 8, &mat_fill, NULL, 0, 0, 0, 0, 0, 0, false);
    push_indexed_verts_2d(vertsMid, quad_idx, 2, &mat_tex, sTextureTransitionID[texID],
                          G_IM_FMT_IA, G_IM_SIZ_8b, tex_w, 64, cm, cm, true);

    rq_set_target_mask(RQ_TARGET_CURR);
    push_indexed_verts_2d(verts, filled_idx, 8, &mat_fill, NULL, 0, 0, 0, 0, 0, 0, false);
    push_indexed_verts_2d(verts, quad_idx, 2, &mat_tex, sTextureTransitionID[texID],
                          G_IM_FMT_IA, G_IM_SIZ_8b, tex_w, 64, cm, cm, true);

    rq_set_target_mask(RQ_TARGET_BOTH);

    sTransitionTextureFadeCount[fadeTimer] += transData->texTimer;
    return set_and_reset_transition_fade_timer(fadeTimer, transTime);
}

int render_screen_transition(s8 fadeTimer, s8 transType, u8 transTime, struct WarpTransitionData *transData) {
    switch (transType) {
        case WARP_TRANSITION_FADE_FROM_COLOR:
            return render_fade_transition_from_color(fadeTimer, transTime, transData);
            break;
        case WARP_TRANSITION_FADE_INTO_COLOR:
            return render_fade_transition_into_color(fadeTimer, transTime, transData);
            break;
        case WARP_TRANSITION_FADE_FROM_STAR:
            return render_textured_transition(fadeTimer, transTime, transData, TEX_TRANS_STAR, TRANS_TYPE_MIRROR);
            break;
        case WARP_TRANSITION_FADE_INTO_STAR:
            return render_textured_transition(fadeTimer, transTime, transData, TEX_TRANS_STAR, TRANS_TYPE_MIRROR);
            break;
        case WARP_TRANSITION_FADE_FROM_CIRCLE:
            return render_textured_transition(fadeTimer, transTime, transData, TEX_TRANS_CIRCLE, TRANS_TYPE_MIRROR);
            break;
        case WARP_TRANSITION_FADE_INTO_CIRCLE:
            return render_textured_transition(fadeTimer, transTime, transData, TEX_TRANS_CIRCLE, TRANS_TYPE_MIRROR);
            break;
        case WARP_TRANSITION_FADE_FROM_MARIO:
            return render_textured_transition(fadeTimer, transTime, transData, TEX_TRANS_MARIO, TRANS_TYPE_CLAMP);
            break;
        case WARP_TRANSITION_FADE_INTO_MARIO:
            return render_textured_transition(fadeTimer, transTime, transData, TEX_TRANS_MARIO, TRANS_TYPE_CLAMP);
            break;
        case WARP_TRANSITION_FADE_FROM_BOWSER:
            return render_textured_transition(fadeTimer, transTime, transData, TEX_TRANS_BOWSER, TRANS_TYPE_MIRROR);
            break;
        case WARP_TRANSITION_FADE_INTO_BOWSER:
            return render_textured_transition(fadeTimer, transTime, transData, TEX_TRANS_BOWSER, TRANS_TYPE_MIRROR);
            break;
    }
}

Gfx *render_cannon_circle_base(void) {
    Vtx verts[8];
    make_vertex(verts, 0, 0, 0, -1, -1152, 1824, 0, 0, 0, 255);
    make_vertex(verts, 1, SCREEN_WIDTH, 0, -1, 1152, 1824, 0, 0, 0, 255);
    make_vertex(verts, 2, SCREEN_WIDTH, SCREEN_HEIGHT, -1, 1152, 192, 0, 0, 0, 255);
    make_vertex(verts, 3, 0, SCREEN_HEIGHT, -1, -1152, 192, 0, 0, 0, 255);

    make_vertex(verts, 4, GFX_DIMENSIONS_FROM_LEFT_EDGE(0), 0, -1, 0, 0, 0, 0, 0, 255);
    make_vertex(verts, 5, GFX_DIMENSIONS_FROM_RIGHT_EDGE(0), 0, -1, 0, 0, 0, 0, 0, 255);
    make_vertex(verts, 6, GFX_DIMENSIONS_FROM_RIGHT_EDGE(0), SCREEN_HEIGHT, -1, 0, 0, 0, 0, 0, 255);
    make_vertex(verts, 7, GFX_DIMENSIONS_FROM_LEFT_EDGE(0), SCREEN_HEIGHT, -1, 0, 0, 0, 0, 0, 255);

    static const u8 quad_idx[6] = { 0, 1, 2,  0, 2, 3 };
    static const u8 bars_idx[12] = { 4, 0, 3,  4, 3, 7,  1, 5, 6,  1, 6, 2 };

    StaticMaterial mat_tex;
    memset(&mat_tex, 0, sizeof(mat_tex));
    const Gfx cc_mod = gsDPSetCombineMode(G_CC_MODULATEIDECALA, G_CC_MODULATEIDECALA);
    mat_tex.cc_w0 = cc_mod.words.w0;
    mat_tex.cc_w1 = cc_mod.words.w1;
    mat_tex.other_mode_l = FORCE_BL;
    push_indexed_verts_2d(verts, quad_idx, 2, &mat_tex, sTextureTransitionID[TEX_TRANS_CIRCLE],
                          G_IM_FMT_IA, G_IM_SIZ_8b, 32, 64,
                          G_TX_WRAP | G_TX_MIRROR, G_TX_WRAP | G_TX_MIRROR, true);

    StaticMaterial mat_bars;
    memset(&mat_bars, 0, sizeof(mat_bars));
    const Gfx cc_shade = gsDPSetCombineMode(G_CC_SHADE, G_CC_SHADE);
    mat_bars.cc_w0 = cc_shade.words.w0;
    mat_bars.cc_w1 = cc_shade.words.w1;
    mat_bars.other_mode_l = G_RM_AA_OPA_SURF;
    push_indexed_verts_2d(verts, bars_idx, 4, &mat_bars, NULL, 0, 0, 0, 0, 0, 0, false);
    return NULL;
}

Gfx *geo_cannon_circle_base(s32 callContext, struct GraphNode *node, UNUSED Mat4 mtx) {
    struct GraphNodeGenerated *graphNode = (struct GraphNodeGenerated *) node;
    Gfx *dlist = NULL;

    if (callContext == GEO_CONTEXT_RENDER && gCurrentArea != NULL
        && gCurrentArea->camera->mode == CAMERA_MODE_INSIDE_CANNON) {
        graphNode->fnNode.node.flags = (graphNode->fnNode.node.flags & 0xFF) | 0x500;
        dlist = render_cannon_circle_base();
    }
    return dlist;
}
