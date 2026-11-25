#include <PR/ultratypes.h>

#include "game/game_init.h"
#include "game/memory.h"
#include "game/rendering_graph_node.h"
#include "game/segment2.h"
#include "game/segment7.h"
#include "intro_geo.h"
#include "sm64.h"
#include "textures.h"
#include "types.h"
#include "prevent_bss_reordering.h"

#include "gfx_dimensions.h"
#include <string.h>
#include "engine/math_util.h"
#include "pc/gfx/gfx.h"

// frame counts for the zoom in, hold, and zoom out of title model
#define INTRO_STEPS_ZOOM_IN 20
#define INTRO_STEPS_HOLD_1 75
#define INTRO_STEPS_ZOOM_OUT 91

// background types
#define INTRO_BACKGROUND_SUPER_MARIO 0
#define INTRO_BACKGROUND_GAME_OVER 1

struct GraphNodeMore {
    /*0x00*/ struct GraphNode node;
    /*0x14*/ void *todo;
    /*0x18*/ u32 unk18;
};

// intro geo bss
s32 gGameOverFrameCounter;
s32 gGameOverTableIndex;
s16 gTitleZoomCounter;
s32 gTitleFadeCounter;

// intro screen background display lists for each of four 80x20 textures
const Gfx *introBackgroundDlRows[] = { title_screen_bg_dl_0A000130, title_screen_bg_dl_0A000148,
                                       title_screen_bg_dl_0A000160, title_screen_bg_dl_0A000178 };

// intro screen background texture X offsets
float introBackgroundOffsetX[] = {
    0.0, 80.0, 160.0, 240.0, 0.0, 80.0, 160.0, 240.0, 0.0, 80.0, 160.0, 240.0,
};

// intro screen background texture Y offsets
float introBackgroundOffsetY[] = {
    160.0, 160.0, 160.0, 160.0, 80.0, 80.0, 80.0, 80.0, 0.0, 0.0, 0.0, 0.0,
};

// table that points to either the "Super Mario 64" or "Game Over" tables
const u8 *const *introBackgroundTextureType[] = { mario_title_texture_table, game_over_texture_table };

s8 introBackgroundIndexTable[] = {
    INTRO_BACKGROUND_SUPER_MARIO, INTRO_BACKGROUND_SUPER_MARIO, INTRO_BACKGROUND_SUPER_MARIO,
    INTRO_BACKGROUND_SUPER_MARIO, INTRO_BACKGROUND_SUPER_MARIO, INTRO_BACKGROUND_SUPER_MARIO,
    INTRO_BACKGROUND_SUPER_MARIO, INTRO_BACKGROUND_SUPER_MARIO, INTRO_BACKGROUND_SUPER_MARIO,
    INTRO_BACKGROUND_SUPER_MARIO, INTRO_BACKGROUND_SUPER_MARIO, INTRO_BACKGROUND_SUPER_MARIO,
};

// only one table of indexes listed
s8 *introBackgroundTables[] = { introBackgroundIndexTable };

s8 gameOverBackgroundTable[] = {
    INTRO_BACKGROUND_GAME_OVER, INTRO_BACKGROUND_GAME_OVER, INTRO_BACKGROUND_GAME_OVER,
    INTRO_BACKGROUND_GAME_OVER, INTRO_BACKGROUND_GAME_OVER, INTRO_BACKGROUND_GAME_OVER,
    INTRO_BACKGROUND_GAME_OVER, INTRO_BACKGROUND_GAME_OVER, INTRO_BACKGROUND_GAME_OVER,
    INTRO_BACKGROUND_GAME_OVER, INTRO_BACKGROUND_GAME_OVER, INTRO_BACKGROUND_GAME_OVER,
};

// order of tiles that are flipped from "Game Over" to "Super Mario 64"
s8 gameOverBackgroundFlipOrder[] = { 0x00, 0x01, 0x02, 0x03, 0x07, 0x0B,
                                     0x0a, 0x09, 0x08, 0x04, 0x05, 0x06 };

Gfx *geo_title_screen(s32 sp50, struct GraphNode *sp54, void *context) {
    struct GraphNode *graphNode; // sp4c
    Gfx *displayList;            // sp48
    f32 *scaleTable1;            // sp3c
    f32 *scaleTable2;            // sp38
    f32 scaleX;                  // sp34
    f32 scaleY;                  // sp30
    f32 scaleZ;                  // sp2c
    static Vec3f sIntroScale = { 0.0f, 0.0f, 0.0f };
    static u32 sIntroScaleTimestamp = 0;
    graphNode = sp54;
    displayList = NULL;
    scaleTable1 = segmented_to_virtual(intro_seg7_table_0700C790);
    scaleTable2 = segmented_to_virtual(intro_seg7_table_0700C880);
    if (sp50 != 1) {
        gTitleZoomCounter = 0;
        sIntroScaleTimestamp = 0;
    } else if (sp50 == 1) {
        graphNode->flags = (graphNode->flags & 0xFF) | 0x100;
        if (gTitleZoomCounter >= 0 && gTitleZoomCounter < INTRO_STEPS_ZOOM_IN) {
            scaleX = scaleTable1[gTitleZoomCounter * 3];
            scaleY = scaleTable1[gTitleZoomCounter * 3 + 1];
            scaleZ = scaleTable1[gTitleZoomCounter * 3 + 2];
        } else if (gTitleZoomCounter >= INTRO_STEPS_ZOOM_IN && gTitleZoomCounter < INTRO_STEPS_HOLD_1) {
            scaleX = 1.0f;
            scaleY = 1.0f;
            scaleZ = 1.0f;
        } else if (gTitleZoomCounter >= INTRO_STEPS_HOLD_1
                   && gTitleZoomCounter < INTRO_STEPS_ZOOM_OUT) {
            scaleX = scaleTable2[(gTitleZoomCounter - INTRO_STEPS_HOLD_1) * 3];
            scaleY = scaleTable2[(gTitleZoomCounter - INTRO_STEPS_HOLD_1) * 3 + 1];
            scaleZ = scaleTable2[(gTitleZoomCounter - INTRO_STEPS_HOLD_1) * 3 + 2];
        } else {
            scaleX = 0.0f;
            scaleY = 0.0f;
            scaleZ = 0.0f;
        }
        Vec3f scaleCurr = { scaleX, scaleY, scaleZ };
        Vec3f scaleMid;
        if (gGlobalTimer == sIntroScaleTimestamp + 1) {
            interpolate_vectors(scaleMid, sIntroScale, scaleCurr);
        } else {
            vec3f_copy(scaleMid, scaleCurr);
        }
        vec3f_copy(sIntroScale, scaleCurr);
        sIntroScaleTimestamp = gGlobalTimer;

        Mat4 scaleMtx = {
            { scaleX, 0.0f,   0.0f,   0.0f },
            { 0.0f,   scaleY, 0.0f,   0.0f },
            { 0.0f,   0.0f,   scaleZ, 0.0f },
            { 0.0f,   0.0f,   0.0f,   1.0f },
        };
        Mat4 scaleMtxMid = {
            { scaleMid[0], 0.0f,        0.0f,        0.0f },
            { 0.0f,        scaleMid[1], 0.0f,        0.0f },
            { 0.0f,        0.0f,        scaleMid[2], 0.0f },
            { 0.0f,        0.0f,        0.0f,        1.0f },
        };
        Mat4 model, modelMid;
        if (context) {
            mtxf_mul(model, scaleMtx, (Vec4f *)context);
            mtxf_mul(modelMid, scaleMtxMid, gMatStackMid[gMatStackIndex]);
        } else {
            mtxf_copy(model, scaleMtx);
            mtxf_copy(modelMid, scaleMtxMid);
        }
        rq_push_static_mesh_pair(&intro_seg7_dl_0700B3A0, modelMid, model, true, 1);
        gTitleZoomCounter++;
    }
    return displayList;
}

Gfx *geo_fade_transition(s32 sp40, struct GraphNode *sp44, UNUSED void *context) {
    struct GraphNode *graphNode = sp44; // sp3c
    Gfx *displayList = NULL;            // sp38
    static s32 sPrevTitleFade = 0;
    static u32 sPrevTitleFadeTimestamp = 0;
    if (sp40 != 1) {
        gTitleFadeCounter = 0; // D_801B985C
        sPrevTitleFade = 0;
        sPrevTitleFadeTimestamp = 0;
    } else if (sp40 == 1) {
        if (gTitleFadeCounter == 255) {
            extern void set_warp_transition_rgb(u8 red, u8 green, u8 blue);
            graphNode->flags = (graphNode->flags & 0xFF) | 0x100;
            set_warp_transition_rgb(255, 255, 255);
        } else {
            graphNode->flags = (graphNode->flags & 0xFF) | 0x500;
        }
        s32 midFade = (gGlobalTimer == sPrevTitleFadeTimestamp + 1)
                          ? ((sPrevTitleFade + gTitleFadeCounter) / 2)
                          : gTitleFadeCounter;
        sPrevTitleFade = gTitleFadeCounter;
        sPrevTitleFadeTimestamp = gGlobalTimer;

        float id_mat[4][4];
        rq_2d_mtx_identity();
        rq_2d_mtx_top(id_mat);
        rq_set_target_mask(RQ_TARGET_MID);
        rq_2d_set_env_color(255, 255, 255, (uint8_t)midFade);
        rq_push_mesh_2d(&intro_seg7_dl_0700C6A0, id_mat);
        rq_set_target_mask(RQ_TARGET_CURR);
        rq_2d_set_env_color(255, 255, 255, (uint8_t)gTitleFadeCounter);
        rq_push_mesh_2d(&intro_seg7_dl_0700C6A0, id_mat);
        rq_set_target_mask(RQ_TARGET_BOTH);
        rq_2d_set_env_color(255, 255, 255, 255);
        if (gTitleZoomCounter >= 0x13) {
            extern void set_warp_transition_rgb(u8 red, u8 green, u8 blue);
            gTitleFadeCounter += 0x1a;
            if (gTitleFadeCounter >= 0x100) {
                gTitleFadeCounter = 0xFF;
                set_warp_transition_rgb(255, 255, 255);
            }
        }
    }
    return displayList;
}

static void intro_backdrop_one_image_gl33(s32 index, s8 *backgroundTable) {
    const u8 *const *vIntroBgTable = segmented_to_virtual(introBackgroundTextureType[backgroundTable[0]]);
    f32 aspect = GFX_DIMENSIONS_ASPECT_RATIO;
    int num_tiles_h = (((aspect * SCREEN_HEIGHT) + 79) / 80);
    float x_ofs = (SCREEN_WIDTH / 2) - (aspect * SCREEN_HEIGHT / 2);
    float tile_x = ((index % num_tiles_h) * 80) + x_ofs;
    float tile_y = (index / num_tiles_h) * 80;

    float half_w = 120.0f * aspect;
    float x0 = (tile_x - 160.0f) / half_w;
    float x1 = ((tile_x + 80.0f) - 160.0f) / half_w;

    StaticMaterial mat;
    memset(&mat, 0, sizeof(mat));
    const Gfx cc = gsDPSetCombineMode(G_CC_DECALRGB, G_CC_DECALRGB);
    mat.cc_w0 = (uint32_t)cc.words.w0;
    mat.cc_w1 = (uint32_t)cc.words.w1;
    mat.geometry_mode = G_SHADE | G_SHADING_SMOOTH;
    mat.other_mode_l = ALPHA_CVG_SEL;

    for (s32 i = 0; i < 4; ++i) {
        float y_top = ((tile_y + 80.0f - i * 20.0f) / 120.0f) - 1.0f;
        float y_bot = ((tile_y + 60.0f - i * 20.0f) / 120.0f) - 1.0f;
        RenderVertex quad[6] = {
            {{x0, y_bot, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, { 0.0f, 19.0f}},
            {{x1, y_bot, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {79.0f, 19.0f}},
            {{x1, y_top, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {79.0f,  0.0f}},
            {{x0, y_bot, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, { 0.0f, 19.0f}},
            {{x1, y_top, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {79.0f,  0.0f}},
            {{x0, y_top, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, { 0.0f,  0.0f}},
        };
        rq_push_dynamic_tris_layered(quad, 6, &mat, NULL,
                                     segmented_to_virtual((void *)vIntroBgTable[i]),
                                     G_IM_FMT_RGBA, G_IM_SIZ_16b, 80, 20,
                                     G_TX_CLAMP, G_TX_CLAMP, true, 0);
    }
}

Gfx *geo_intro_backdrop(s32 sp48, struct GraphNode *sp4c, UNUSED void *context) {
    struct GraphNodeMore *graphNode; // sp44
    s32 index;                       // sp40
    s8 *backgroundTable;             // sp3c
    Gfx *displayList;                // sp38
    s32 i;                           // sp30
    graphNode = (struct GraphNodeMore *) sp4c;
    index = graphNode->unk18 & 0xff; // TODO: word at offset 0x18 of struct GraphNode
    backgroundTable = introBackgroundTables[index];
    displayList = NULL;
    f32 aspect = GFX_DIMENSIONS_ASPECT_RATIO;
	int num_tiles_h = (((aspect*SCREEN_HEIGHT)+79)/80);
	
    if (sp48 == 1) {
        graphNode->node.flags = (graphNode->node.flags & 0xFF) | 0x100;
        for (i = 0; i < num_tiles_h * 3; ++i) {
            intro_backdrop_one_image_gl33(i, backgroundTable);
        }
    }
    return displayList;
}

Gfx *geo_game_over_tile(s32 sp40, struct GraphNode *sp44, UNUSED void *context) {
    struct GraphNode *graphNode; // sp3c
    Gfx *displayList;            // sp38
    s32 j;                       // sp30
    s32 i;                       // sp2c
    graphNode = sp44;
    displayList = NULL;
    f32 aspect = GFX_DIMENSIONS_ASPECT_RATIO;
	int num_tiles_h = (((aspect*SCREEN_HEIGHT)+79)/80);
	
    if (sp40 != 1) {
        gGameOverFrameCounter = 0;
        gGameOverTableIndex = -2;
        for (i = 0; i < (s32) sizeof(gameOverBackgroundTable); ++i) {
            gameOverBackgroundTable[i] = INTRO_BACKGROUND_GAME_OVER;
        }
    } else {
        if (gGameOverTableIndex == -2) {
            if (gGameOverFrameCounter == 180) {
                gGameOverTableIndex++;
                gGameOverFrameCounter = 0;
            }
        } else {
            // transition tile from "Game Over" to "Super Mario 64"
            if (gGameOverTableIndex != 11 && !(gGameOverFrameCounter & 0x1)) {
                gGameOverTableIndex++;
                gameOverBackgroundTable[gameOverBackgroundFlipOrder[gGameOverTableIndex]] =
                    INTRO_BACKGROUND_SUPER_MARIO;
            }
        }
        if (gGameOverTableIndex != 11) {
            gGameOverFrameCounter++;
        }
        graphNode->flags = (graphNode->flags & 0xFF) | 0x100;
        for (j = 0; j < (s32) num_tiles_h * 3; ++j) {
            intro_backdrop_one_image_gl33(j, gameOverBackgroundTable);
        }
    }
    return displayList;
}
