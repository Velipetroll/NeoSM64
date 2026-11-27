#include <ultra64.h>
#include <stdarg.h>
#include <stdio.h>

#ifndef VERSION_EU
#include "prevent_bss_reordering.h"
#endif
#include "debug_utils.h"
#include "draw_objects.h"
#include "dynlist_proc.h"
#include "dynlists/dynlists.h"
#include "gd_macros.h"
#include "gd_main.h"
#include "gd_math.h"
#include "gd_memory.h"
#include "gd_types.h"
#include "macros.h"
#include "objects.h"
#include "renderer.h"
#include "sfx.h"
#include "shape_helper.h"
#include "skin.h"

#include "config.h"
#include "gfx_dimensions.h"

#include <string.h>
#include <math.h>
#include "pc/gfx/gfx.h"

#define MAX_GD_DLS 1000
#define OS_MESG_SI_COMPLETE 0x33333333

#define GD_VIRTUAL_TO_PHYSICAL(addr) (addr)
#define GD_LOWER_24(addr) ((uintptr_t)(addr))
#define GD_LOWER_29(addr) (((uintptr_t)(addr)))

#define MTX_INTPART_PACK(w1, w2) (((w1) &0xFFFF0000) | (((w2) >> 16) & 0xFFFF))
#define MTX_FRACPART_PACK(w1, w2) ((((w1) << 16) & 0xFFFF0000) | ((w2) &0xFFFF))
#define LOOKAT_PACK(c) ((s32) MIN(((c) * (128.0)), 127.0) & 0xff)

// structs
struct GdDisplayList {
    /* Vertices */
    /*0x00*/ s32 curVtxIdx;
    /*0x04*/ s32 totalVtx;
    /*0x08*/ Vtx *vtx;
    /* Matrices */
    /*0x0C*/ s32 curMtxIdx;
    /*0x10*/ s32 totalMtx;
    /*0x14*/ Mtx *mtx;
    /* Lights */
    /*0x18*/ s32 curLightIdx;
    /*0x1C*/ s32 totalLights;
    /*0x20*/ Lights4 *light;
    /* Gfx-es */
    /*0x24*/ s32 curGfxIdx;
    /*0x28*/ s32 totalGfx;
    /*0x2C*/ Gfx *gfx;    // active position in DL
    /*0x30*/ Gfx **dlptr; // pointer to list/array of display lists?
                          /* Viewports */
    /*0x34*/ s32 curVpIdx;
    /*0x38*/ s32 totalVp;
    /*0x3C*/ Vp *vp;
    /* GD DL Info */
    /*0x40*/ u32 id;     // user specified
    /*0x44*/ u32 number; // count
    /*0x48*/ u8 pad48[4];
    /*0x4C*/ struct GdDisplayList *parent; // not quite sure?
};                                         /* sizeof = 0x50 */
// accessor macros for gd dl
#define DL_CURRENT_VTX(dl) ((dl)->vtx[(dl)->curVtxIdx])
#define DL_CURRENT_MTX(dl) ((dl)->mtx[(dl)->curMtxIdx])
#define DL_CURRENT_LIGHT(dl) ((dl)->light[(dl)->curLightIdx])
#define DL_LIGHT_IDX(dl, idx) ((dl)->unk20[(idx)])
#define DL_CURRENT_GFX(dl) ((dl)->gfx[(dl)->curGfxIdx])
#define DL_CURRENT_VP(dl) ((dl)->vp[(dl)->curVpIdx])

struct LightDirVec {
    s32 x, y, z;
};

enum DynListBankFlag { TABLE_END = -1, STD_LIST_BANK = 3 };

struct DynListBankInfo {
    /* 0x00 */ enum DynListBankFlag flag;
    /* 0x04 */ struct DynList *list;
};

// bss
#ifdef VERSION_EU
static OSMesgQueue D_801BE830; // controller msg queue
static UNUSED OSMesg D_801BE848[10];
u8 EUpad1[0x40];
static UNUSED OSMesgQueue D_801BE8B0;
static UNUSED OSMesgQueue sGdDMAQueue; // @ 801BE8C8
// static u32 unref_801be870[16];
// static u32 unref_801be8e0[25];
// static u32 unref_801be948[13];
u8 EUpad2[0x64];
static UNUSED OSMesg sGdMesgBuf[1]; // @ 801BE944
u8 EUpad3[0x34];
static UNUSED OSMesg D_801BE97C; // msg buf for D_801BE8B0 queue
static OSIoMesg D_801BE980;
static struct ObjView *D_801BE994; // store if View flag 0x40 set

u8 EUpad4[0x88];
#endif

static OSContStatus D_801BAE60[4];
static OSContPad sGdContPads[4];    // @ 801BAE70
static OSContPad sPrevFrameCont[4]; // @ 801BAE88
static u8 D_801BAEA0;
static struct ObjGadget *sTimerGadgets[GD_NUM_TIMERS]; // @ 801BAEA8
static u32 D_801BAF28;                                 // RAM addr offset?
static s16 D_801BAF30[13][8];                          // [[s16; 8]; 13]? vert indices?
static u32 unref_801bb000[3];
static u8 *sMemBlockPoolBase; // @ 801BB00C
static u32 sAllocMemory;      // @ 801BB010; malloc-ed bytes
static u32 unref_801bb014;
static s32 D_801BB018;
static s32 D_801BB01C;
static void *D_801BB020[0x10];          // texture pointers
static s32 D_801BB060[0x10];            // gd_dl indices
static s16 sVtxCvrtTCBuf[2];            // @ 801BB0A0
static s32 sCarGdDlNum;                 // @ 801BB0A4
static struct ObjGroup *sYoshiSceneGrp; // @ 801BB0A8
static s32 D_801BB0AC;                  // unused DL number
static struct ObjGroup *sMarioSceneGrp; // @ 801BB0B0
static s32 D_801BB0B4;                  // second offset into D_801BAF30
static struct ObjGroup *sCarSceneGrp;   // @ 801BB0B8
static s32 D_801BB0BC; // vtx's to load into RPD? Vtx len in GD Dl and in the lower bank (AF30)
static struct ObjView *sYoshiSceneView; // @ 801BB0C0
static s32 D_801BB0C4;                  // first offset into D_801BAF30
static struct ObjView *sMSceneView;     // @ 801BB0C8; Mario scene view
static s32 D_801BB0CC;                  // Vtx start in GD Dl
static struct ObjView *sCarSceneView;   // @ 801BB0D0
static s32 sUpdateYoshiScene;           // @ 801BB0D4; update dl Vtx from ObjVertex?
static s32 sUpdateMarioScene;           // @ 801BB0D8; update dl Vtx from ObjVertex?
static u32 unref_801bb0dc;
static s32 sUpdateCarScene; // @ 801BB0E0; guess, not really used
static u32 unref_801bb0e4;
static struct GdVec3f D_801BB0E8;
static u32 unref_801bb0f8[2];
static Mtx sIdnMtx;           // @ 801BB100
static Mat4f sInitIdnMat4;    // @ 801BB140
static s8 sVtxCvrtNormBuf[3]; // @ 801BB180
static s16 D_801BB184;
static s32 sNumLights;
static struct GdColour sAmbScaleColour;       // @ 801BB190
static struct GdColour sLightScaleColours[2]; // @ 801BB1A0
static struct LightDirVec sLightDirections[2];
static s32 sLightId;
static Hilite sHilites[600];
static struct GdVec3f D_801BD758;
static struct GdVec3f D_801BD768; // had to migrate earlier
static u32 D_801BD774;
static struct GdObj *sMenuGadgets[9]; // @ 801BD778; d_obj ptr storage? menu?
static struct ObjView *D_801BD7A0[2];
static struct GdDisplayList *sStaticDl;     // @ 801BD7A8
static struct GdDisplayList *sDynDlSet1[2]; // @ 801BD7B0
static struct GdDisplayList *sGdDlStash;    // @ 801BD7B8
static struct GdDisplayList
    *sMHeadMainDls[2]; // @ 801BD7C0; seem to be basic dls that branch to actual lists?
static struct GdDisplayList *D_801BD7C8[3][2];       // I guess? 801BD7C8 -> 801BD7E0?
static struct GdDisplayList *sGdDLArray[MAX_GD_DLS]; // @ 801BD7E0; indexed by dl number (gddl+0x44)
static s32 sPickBufLen;                              // @ 801BE780
static s32 sPickBufPosition;                         // @ 801BE784
static s16 *sPickBuf;                                // @ 801BE788
static LookAt D_801BE790[2];
static LookAt D_801BE7D0[3];
#ifndef VERSION_EU
static OSMesgQueue D_801BE830; // controller msg queue
static UNUSED OSMesg D_801BE848[10];
static u32 unref_801be870[16];
static UNUSED OSMesgQueue D_801BE8B0;
static UNUSED OSMesgQueue sGdDMAQueue; // @ 801BE8C8
static u32 unref_801be8e0[25];
static UNUSED OSMesg sGdMesgBuf[1]; // @ 801BE944
static u32 unref_801be948[13];
static UNUSED OSMesg D_801BE97C; // msg buf for D_801BE8B0 queue
static OSIoMesg D_801BE980;
static struct ObjView *D_801BE994; // store if View flag 0x40 set
#endif

// data
static u32 unref_801a8670 = 0;
static s32 D_801A8674 = 0;
static u32 unref_801a8678 = 0;
static s32 D_801A867C = 0;
static s32 D_801A8680 = 0;
static f32 sTracked1FrameTime = 0.0f; // @ 801A8684
static f32 sDynamicsTime = 0.0f;      // @ 801A8688
static f32 sDLGenTime = 0.0f;         // @ 801A868C
static f32 sRCPTime = 0.0f;           // @ 801A8690
static f32 sTimeScaleFactor = 1.0f;   // @ D_801A8694
static u32 sMemBlockPoolSize = 1;     // @ 801A8698
static s32 sMemBlockPoolUsed = 0;     // @ 801A869C
static s32 D_801A86A0 = 0;
static struct GdTimer *D_801A86A4 = NULL; // timer for dlgen, dynamics, or rcp
static struct GdTimer *D_801A86A8 = NULL; // timer for dlgen, dynamics, or rcp
static struct GdTimer *D_801A86AC = NULL; // timer for dlgen, dynamics, or rcp
s32 gGdFrameBuf = 0;                      // @ 801A86B0
static u32 unref_801a86B4 = 0;
static struct ObjShape *sHandShape = NULL; // @ 801A86B8
static s32 D_801A86BC = 1;
static s32 D_801A86C0 = 0; // gd_dl id for something?
static u32 unref_801a86C4 = 10;
static s32 sMtxParamType = G_MTX_PROJECTION;
static struct GdVec3f D_801A86CC = { 1.0f, 1.0f, 1.0f };
static struct ObjView *sActiveView = NULL;  // @ 801A86D8 current view? used when drawing dl
static struct ObjView *sScreenView2 = NULL; // @ 801A86DC
static struct ObjView *D_801A86E0 = NULL;
static struct ObjView *sHandView = NULL; // @ 801A86E4
static struct ObjView *sMenuView = NULL; // @ 801A86E8
static u32 sItemsInMenu = 0;             // @ 801A86EC
static s32 D_801A86F0 = 0;               // frame buffer idx into D_801BD7A0?
static s32 sNewZPresses = 0;             // @ 801A86F4; timing activate cool down counter?
static u32 unref_801a86F8 = 0;
static struct GdDisplayList *sCurrentGdDl = NULL; // @ 801A86FC
static u32 sGdDlCount = 0;                        // @ 801A8700
static struct DynListBankInfo sDynLists[] = {     // @ 801A8704
    { STD_LIST_BANK, dynlist_test_cube },
    { STD_LIST_BANK, dynlist_unused },
    { STD_LIST_BANK, dynlist_mario_master },
    { TABLE_END, NULL }
};

// textures and display list data
static Gfx gd_texture1_dummy_aligner1[] = { // @ 801A8728
    gsSPEndDisplayList(),
};

ALIGNED8 static u8 gd_texture_hand_open[] = {
#include "textures/intro_raw/hand_open.rgba16.inc.c"
};

static Gfx gd_texture2_dummy_aligner1[] = {
    gsSPEndDisplayList()
};

ALIGNED8 static u8 gd_texture_hand_closed[] = {
#include "textures/intro_raw/hand_closed.rgba16.inc.c"
};

ALIGNED8 static u8 gd_texture_red_star_0[] = {
#include "textures/intro_raw/red_star_0.rgba16.inc.c"
};

ALIGNED8 static u8 gd_texture_red_star_1[] = {
#include "textures/intro_raw/red_star_1.rgba16.inc.c"
};

ALIGNED8 static u8 gd_texture_red_star_2[] = {
#include "textures/intro_raw/red_star_2.rgba16.inc.c"
};

ALIGNED8 static u8 gd_texture_red_star_3[] = {
#include "textures/intro_raw/red_star_3.rgba16.inc.c"
};

ALIGNED8 static u8 gd_texture_red_star_4[] = {
#include "textures/intro_raw/red_star_4.rgba16.inc.c"
};

ALIGNED8 static u8 gd_texture_red_star_5[] = {
#include "textures/intro_raw/red_star_5.rgba16.inc.c"
};

ALIGNED8 static u8 gd_texture_red_star_6[] = {
#include "textures/intro_raw/red_star_6.rgba16.inc.c"
};

ALIGNED8 static u8 gd_texture_red_star_7[] = {
#include "textures/intro_raw/red_star_7.rgba16.inc.c"
};

ALIGNED8 static u8 gd_texture_white_star_0[] = {
#include "textures/intro_raw/white_star_0.rgba16.inc.c"
};

ALIGNED8 static u8 gd_texture_white_star_1[] = {
#include "textures/intro_raw/white_star_1.rgba16.inc.c"
};

ALIGNED8 static u8 gd_texture_white_star_2[] = {
#include "textures/intro_raw/white_star_2.rgba16.inc.c"
};

ALIGNED8 static u8 gd_texture_white_star_3[] = {
#include "textures/intro_raw/white_star_3.rgba16.inc.c"
};

ALIGNED8 static u8 gd_texture_white_star_4[] = {
#include "textures/intro_raw/white_star_4.rgba16.inc.c"
};

ALIGNED8 static u8 gd_texture_white_star_5[] = {
#include "textures/intro_raw/white_star_5.rgba16.inc.c"
};

ALIGNED8 static u8 gd_texture_white_star_6[] = {
#include "textures/intro_raw/white_star_6.rgba16.inc.c"
};

ALIGNED8 static u8 gd_texture_white_star_7[] = {
#include "textures/intro_raw/white_star_7.rgba16.inc.c"
};

static Vtx_t gd_vertex_star[] = {
    {{-64,   0, 0}, 0, {  0, 992}, {0x00, 0x00, 0x7F}},
    {{ 64,   0, 0}, 0, {992, 992}, {0x00, 0x00, 0x7F}},
    {{ 64, 128, 0}, 0, {992,   0}, {0x00, 0x00, 0x7F}},
    {{-64, 128, 0}, 0, {  0,   0}, {0x00, 0x00, 0x7F}},
};

//! no references to these vertices
UNUSED static Vtx_t gd_unused_vertex[] = {
    {{16384, 0,     0}, 0, {0, 16384}, {0x00, 0x00, 0x00}},
    {{    0, 0, 16384}, 0, {0,     0}, {0x00, 0x00, 0x40}},
    {{    0, 0,     0}, 0, {0,     0}, {0x00, 0x00, 0x00}},
    {{    0, 0,     0}, 0, {0,     0}, {0x00, 0x00, 0x00}},
};

static Gfx gd_dl_star[] = {
    gsDPSetCombineMode(G_CC_DECALRGBA, G_CC_DECALRGBA),
    gsSPClearGeometryMode(G_TEXTURE_GEN | G_TEXTURE_GEN_LINEAR),
    gsDPSetRenderMode(G_RM_AA_ZB_TEX_EDGE, G_RM_NOOP2),
    gsSPTexture(0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON),
    gsDPSetTile(G_IM_FMT_RGBA, G_IM_SIZ_16b, 0, 0, G_TX_LOADTILE, 0, G_TX_CLAMP, 5, G_TX_NOLOD, G_TX_CLAMP, 5, G_TX_NOLOD),
    gsDPLoadSync(),
    gsDPLoadBlock(G_TX_LOADTILE, 0, 0, 32 * 32 - 1, CALC_DXT(32, G_IM_SIZ_16b_BYTES)),
    gsDPSetTile(G_IM_FMT_RGBA, G_IM_SIZ_16b, 8, 0, G_TX_RENDERTILE, 0, G_TX_CLAMP, 5, G_TX_NOLOD, G_TX_CLAMP, 5, G_TX_NOLOD),
    gsDPSetTileSize(0, 0, 0, (32 - 1) << G_TEXTURE_IMAGE_FRAC, (32 - 1) << G_TEXTURE_IMAGE_FRAC),
    gsSPVertex(gd_vertex_star, 4, 0),
    gsSP2Triangles( 0,  1,  2, 0x0,  0,  2,  3, 0x0),
    gsSPTexture(0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_OFF),
    gsDPSetCombineMode(G_CC_SHADE, G_CC_SHADE),
    gsDPSetRenderMode(G_RM_AA_ZB_OPA_INTER, G_RM_NOOP2),
    gsSPEndDisplayList(),
};

static Gfx gd_dl_red_star_0[] = {
    gsDPPipeSync(),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_red_star_0),
    gsSPBranchList(gd_dl_star),
};

static Gfx gd_dl_red_star_1[] = {
    gsDPPipeSync(),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_red_star_1),
    gsSPBranchList(gd_dl_star),
};

static Gfx gd_dl_red_star_2[] = {
    gsDPPipeSync(),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_red_star_2),
    gsSPBranchList(gd_dl_star),
};

static Gfx gd_dl_red_star_3[] = {
    gsDPPipeSync(),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_red_star_3),
    gsSPBranchList(gd_dl_star),
};

static Gfx gd_dl_red_star_4[] = {
    gsDPPipeSync(),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_red_star_4),
    gsSPBranchList(gd_dl_star),
};

static Gfx gd_dl_red_star_5[] = {
    gsDPPipeSync(),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_red_star_5),
    gsSPBranchList(gd_dl_star),
};

static Gfx gd_dl_red_star_6[] = {
    gsDPPipeSync(),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_red_star_6),
    gsSPBranchList(gd_dl_star),
};

static Gfx gd_dl_red_star_7[] = {
    gsDPPipeSync(),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_red_star_7),
    gsSPBranchList(gd_dl_star),
};

static Gfx gd_dl_silver_star_0[] = {
    gsDPPipeSync(),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_white_star_0),
    gsSPBranchList(gd_dl_star),
};

static Gfx gd_dl_silver_star_1[] = {
    gsDPPipeSync(),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_white_star_1),
    gsSPBranchList(gd_dl_star),
};

static Gfx gd_dl_silver_star_2[] = {
    gsDPPipeSync(),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_white_star_2),
    gsSPBranchList(gd_dl_star),
};

static Gfx gd_dl_silver_star_3[] = {
    gsDPPipeSync(),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_white_star_3),
    gsSPBranchList(gd_dl_star),
};

static Gfx gd_dl_silver_star_4[] = {
    gsDPPipeSync(),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_white_star_4),
    gsSPBranchList(gd_dl_star),
};

static Gfx gd_dl_silver_star_5[] = {
    gsDPPipeSync(),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_white_star_5),
    gsSPBranchList(gd_dl_star),
};

static Gfx gd_dl_silver_star_6[] = {
    gsDPPipeSync(),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_white_star_6),
    gsSPBranchList(gd_dl_star),
};

static Gfx gd_dl_silver_star_7[] = {
    gsDPPipeSync(),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_white_star_7),
    gsSPBranchList(gd_dl_star),
};

static Gfx *gd_red_star_dl_array[] = {
    gd_dl_red_star_0,
    gd_dl_red_star_0,
    gd_dl_red_star_1,
    gd_dl_red_star_1,
    gd_dl_red_star_2,
    gd_dl_red_star_2,
    gd_dl_red_star_3,
    gd_dl_red_star_3,
    gd_dl_red_star_4,
    gd_dl_red_star_4,
    gd_dl_red_star_5,
    gd_dl_red_star_5,
    gd_dl_red_star_6,
    gd_dl_red_star_6,
    gd_dl_red_star_7,
    gd_dl_red_star_7,
};

static Gfx *gd_silver_star_dl_array[] = {
    gd_dl_silver_star_0,
    gd_dl_silver_star_0,
    gd_dl_silver_star_1,
    gd_dl_silver_star_1,
    gd_dl_silver_star_2,
    gd_dl_silver_star_2,
    gd_dl_silver_star_3,
    gd_dl_silver_star_3,
    gd_dl_silver_star_4,
    gd_dl_silver_star_4,
    gd_dl_silver_star_5,
    gd_dl_silver_star_5,
    gd_dl_silver_star_6,
    gd_dl_silver_star_6,
    gd_dl_silver_star_7,
    gd_dl_silver_star_7,
};

ALIGNED8 static u8 gd_texture_sparkle_0[] = {
#include "textures/intro_raw/sparkle_0.rgba16.inc.c"
};

ALIGNED8 static u8 gd_texture_sparkle_1[] = {
#include "textures/intro_raw/sparkle_1.rgba16.inc.c"
};

ALIGNED8 static u8 gd_texture_sparkle_2[] = {
#include "textures/intro_raw/sparkle_2.rgba16.inc.c"
};

ALIGNED8 static u8 gd_texture_sparkle_3[] = {
#include "textures/intro_raw/sparkle_3.rgba16.inc.c"
};

ALIGNED8 static u8 gd_texture_sparkle_4[] = {
#include "textures/intro_raw/sparkle_4.rgba16.inc.c"
};

//! No reference to this texture. Two DL's uses the same previous texture
//  instead of using this texture.
// Fixed via setting TEXTURE_FIX to 1.
ALIGNED8 static u8 gd_texture_sparkle_5[] = {
#include "textures/intro_raw/sparkle_5.rgba16.inc.c"
};

static Vtx_t gd_vertex_sparkle[] = {
    {{   -32,      0,      0}, 0, {      0,   1984}, {  0x00, 0x00, 0x7F, 0x00}},
    {{    32,      0,      0}, 0, {   1984,   1984}, {  0x00, 0x00, 0x7F, 0x00}},
    {{    32,     64,      0}, 0, {   1984,      0}, {  0x00, 0x00, 0x7F, 0x00}},
    {{   -32,     64,      0}, 0, {      0,      0}, {  0x00, 0x00, 0x7F, 0x00}},
};

static Gfx gd_dl_sparkle[] = {
    gsDPSetCombineMode(G_CC_MODULATERGBA_PRIM, G_CC_MODULATERGBA_PRIM),
    gsSPClearGeometryMode(G_TEXTURE_GEN | G_TEXTURE_GEN_LINEAR),
    gsDPSetRenderMode(G_RM_AA_ZB_TEX_EDGE, G_RM_NOOP2),
    gsSPTexture(0x8000, 0x8000, 0, G_TX_RENDERTILE, G_ON),
    gsDPSetTile(G_IM_FMT_RGBA, G_IM_SIZ_16b, 0, 0, G_TX_LOADTILE, 0, G_TX_WRAP | G_TX_NOMIRROR, G_TX_NOMASK, G_TX_NOLOD, 
                G_TX_WRAP | G_TX_NOMIRROR, G_TX_NOMASK, G_TX_NOLOD),
    gsDPLoadSync(),
    gsDPLoadBlock(G_TX_LOADTILE, 0, 0, 32 * 32 - 1, CALC_DXT(32, G_IM_SIZ_16b_BYTES)),
    gsDPSetTile(G_IM_FMT_RGBA, G_IM_SIZ_16b, 8, 0, G_TX_RENDERTILE, 0, G_TX_WRAP | G_TX_NOMIRROR, G_TX_NOMASK, G_TX_NOLOD, 
                G_TX_WRAP | G_TX_NOMIRROR, G_TX_NOMASK, G_TX_NOLOD),
    gsDPSetTileSize(0, 0, 0, (32 - 1) << G_TEXTURE_IMAGE_FRAC, (32 - 1) << G_TEXTURE_IMAGE_FRAC),
    gsSPVertex(gd_vertex_sparkle, 4, 0),
    gsSP2Triangles(0,  1,  2, 0x0,  0,  2,  3, 0x0),
    gsSPTexture(0x0001, 0x0001, 0, G_TX_RENDERTILE, G_OFF),
    gsDPSetCombineMode(G_CC_SHADE, G_CC_SHADE),
    gsDPSetRenderMode(G_RM_AA_ZB_OPA_INTER, G_RM_NOOP2),
    gsSPEndDisplayList(),
};

static Gfx gd_dl_sparkle_red_color[] = {
    gsDPSetPrimColor(0, 0, 255, 0, 0, 255),
    gsSPEndDisplayList(),
};

static Gfx gd_dl_sparkle_white_color[] = {
    gsDPSetPrimColor(0, 0, 255, 255, 255, 255),
    gsSPEndDisplayList(),
};

static Gfx gd_dl_red_sparkle_0[] = {
    gsDPPipeSync(),
    gsSPDisplayList(gd_dl_sparkle_red_color),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_sparkle_0),
    gsSPBranchList(gd_dl_sparkle),
};

static Gfx gd_dl_red_sparkle_1[] = {
    gsDPPipeSync(),
    gsSPDisplayList(gd_dl_sparkle_red_color),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_sparkle_1),
    gsSPBranchList(gd_dl_sparkle),
};

static Gfx gd_dl_red_sparkle_2[] = {
    gsDPPipeSync(),
    gsSPDisplayList(gd_dl_sparkle_red_color),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_sparkle_2),
    gsSPBranchList(gd_dl_sparkle),
};

static Gfx gd_dl_red_sparkle_3[] = {
    gsDPPipeSync(),
    gsSPDisplayList(gd_dl_sparkle_red_color),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_sparkle_3),
    gsSPBranchList(gd_dl_sparkle),
};

static Gfx gd_dl_red_sparkle_4[] = {
    gsDPPipeSync(),
    gsSPDisplayList(gd_dl_sparkle_red_color),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_sparkle_4),
    gsSPBranchList(gd_dl_sparkle),
};

#ifndef TEXTURE_FIX
static Gfx gd_dl_red_sparkle_4_dup[] ={
    gsDPPipeSync(),
    gsSPDisplayList(gd_dl_sparkle_red_color),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_sparkle_4), // 4 again, correct texture would be 5
    gsSPBranchList(gd_dl_sparkle),
};

#else
static Gfx gd_dl_red_sparkle_5[] ={
    gsDPPipeSync(),
    gsSPDisplayList(gd_dl_sparkle_red_color),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_sparkle_5),
    gsSPBranchList(gd_dl_sparkle),
};
#endif

static Gfx gd_dl_silver_sparkle_0[] = {
    gsDPPipeSync(),
    gsSPDisplayList(gd_dl_sparkle_white_color),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_sparkle_0),
    gsSPBranchList(gd_dl_sparkle),
};

static Gfx gd_dl_silver_sparkle_1[] = {
    gsDPPipeSync(),
    gsSPDisplayList(gd_dl_sparkle_white_color),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_sparkle_1),
    gsSPBranchList(gd_dl_sparkle),
};

static Gfx gd_dl_silver_sparkle_2[] = {
    gsDPPipeSync(),
    gsSPDisplayList(gd_dl_sparkle_white_color),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_sparkle_2),
    gsSPBranchList(gd_dl_sparkle),
};

static Gfx gd_dl_silver_sparkle_3[] = {
    gsDPPipeSync(),
    gsSPDisplayList(gd_dl_sparkle_white_color),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_sparkle_3),
    gsSPBranchList(gd_dl_sparkle),
};

static Gfx gd_dl_silver_sparkle_4[] = {
    gsDPPipeSync(),
    gsSPDisplayList(gd_dl_sparkle_white_color),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_sparkle_4),
    gsSPBranchList(gd_dl_sparkle),
};

#ifndef TEXTURE_FIX
static Gfx gd_dl_silver_sparkle_4_dup[] = {
    gsDPPipeSync(),
    gsSPDisplayList(gd_dl_sparkle_white_color),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_sparkle_4), // 4 again, correct texture would be 5
    gsSPBranchList(gd_dl_sparkle),
};

#else
static Gfx gd_dl_silver_sparkle_5[] = {
    gsDPPipeSync(),
    gsSPDisplayList(gd_dl_sparkle_white_color),
    gsDPSetTextureImage(G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, gd_texture_sparkle_5),
    gsSPBranchList(gd_dl_sparkle),
};
#endif

static Gfx *gd_red_sparkle_dl_array[] = {
    gd_dl_red_sparkle_4,
    gd_dl_red_sparkle_4,
    gd_dl_red_sparkle_3,
    gd_dl_red_sparkle_3,
    gd_dl_red_sparkle_2,
    gd_dl_red_sparkle_2,
    gd_dl_red_sparkle_1,
    gd_dl_red_sparkle_1,
    gd_dl_red_sparkle_0,
    gd_dl_red_sparkle_0,
#ifndef TEXTURE_FIX
    gd_dl_red_sparkle_4_dup,
    gd_dl_red_sparkle_4_dup,
#else
    gd_dl_red_sparkle_5,
    gd_dl_red_sparkle_5,
#endif
};

static Gfx *gd_silver_sparkle_dl_array[] = {
    gd_dl_silver_sparkle_4,
    gd_dl_silver_sparkle_4,
    gd_dl_silver_sparkle_3,
    gd_dl_silver_sparkle_3,
    gd_dl_silver_sparkle_2,
    gd_dl_silver_sparkle_2,
    gd_dl_silver_sparkle_1,
    gd_dl_silver_sparkle_1,
    gd_dl_silver_sparkle_0,
    gd_dl_silver_sparkle_0,
#ifndef TEXTURE_FIX
    gd_dl_silver_sparkle_4_dup,
    gd_dl_silver_sparkle_4_dup,
#else
    gd_dl_silver_sparkle_5,
    gd_dl_silver_sparkle_5,
#endif
};

static Gfx gd_texture3_dummy_aligner1[] = {
    gsSPEndDisplayList(),
};

ALIGNED8 static u8 gd_texture_mario_face_shine[] = {
#include "textures/intro_raw/mario_face_shine.ia8.inc.c"
};

static Gfx gd_dl_mario_face_shine[] = {
    gsSPSetGeometryMode(G_TEXTURE_GEN),
    gsSPTexture(0x07C0, 0x07C0, 0, G_TX_RENDERTILE, G_ON),
    gsDPSetTexturePersp(G_TP_PERSP),
    gsDPSetTextureFilter(G_TF_BILERP),
    gsDPSetCombineMode(G_CC_HILITERGBA, G_CC_HILITERGBA),
    gsDPLoadTextureBlock(gd_texture_mario_face_shine, G_IM_FMT_IA, G_IM_SIZ_8b, 32, 32, 0, 
                        G_TX_WRAP | G_TX_NOMIRROR, G_TX_WRAP | G_TX_NOMIRROR, 5, 5, G_TX_NOLOD, G_TX_NOLOD),
    gsDPPipeSync(),
    gsSPEndDisplayList(),
};

static Gfx gd_dl_rsp_init[] = {
    gsSPClearGeometryMode(0xFFFFFFFF),
    gsSPSetGeometryMode(G_SHADING_SMOOTH | G_SHADE),
    gsSPEndDisplayList(),
};

static Gfx gd_dl_rdp_init[] = {
    gsDPPipeSync(),
    gsDPSetCombineMode(G_CC_SHADE, G_CC_SHADE),
    gsDPSetCycleType(G_CYC_1CYCLE),
    gsDPSetTextureLOD(G_TL_TILE),
    gsDPSetTextureLUT(G_TT_NONE),
    gsDPSetTextureDetail(G_TD_CLAMP),
    gsDPSetTexturePersp(G_TP_PERSP),
    gsDPSetTextureFilter(G_TF_BILERP),
    gsDPSetTextureConvert(G_TC_FILT),
    gsDPSetCombineKey(G_CK_NONE),
    gsDPSetAlphaCompare(G_AC_NONE),
    gsDPSetRenderMode(G_RM_OPA_SURF, G_RM_OPA_SURF2),
    gsDPNoOp(),
    gsDPSetColorDither(G_CD_MAGICSQ),
    gsDPPipeSync(),
    gsSPEndDisplayList(),
};

static u32 gd_unused_pad1 = 0;

float sGdPerspTimer = 1.0;

static u32 gd_unused_pad2 = 0;

static Gfx gd_texture4_dummy_aligner1[] = {
    gsDPPipeSync(),
    gsSPEndDisplayList(),
};

static Vtx_t gd_unused_mesh_vertex_group1[] = {
    {{-8,  8,  0}, 0, {  0,  0}, {  0x00, 0x00, 0x00, 0xFF}},
    {{ 8, -2,  0}, 0, {  0,  0}, {  0x00, 0x00, 0x00, 0xFF}},
    {{ 2, -8,  0}, 0, {  0,  0}, {  0x00, 0x00, 0x00, 0xFF}},
};

static Vtx_t gd_unused_mesh_vertex_group2[] = {
    {{-6,  6,  0}, 0, {  0,  0}, {  0xFF, 0xFF, 0xFF, 0xFF}},
    {{ 7, -3,  0}, 0, {  0,  0}, {  0xFF, 0x00, 0x00, 0xFF}},
    {{ 3, -7,  0}, 0, {  0,  0}, {  0xFF, 0x00, 0x00, 0xFF}},
};

static Gfx gd_dl_unused_mesh[] = {
    gsDPPipeSync(),
    gsDPSetRenderMode(G_RM_OPA_SURF, G_RM_OPA_SURF2),
    gsSPClearGeometryMode(0xFFFFFFFF),
    gsSPSetGeometryMode(G_SHADING_SMOOTH | G_SHADE),
    gsDPPipeSync(),
    gsSPVertex(gd_unused_mesh_vertex_group1, 3, 0),
    gsSP1Triangle(0,  1,  2, 0x0),
    gsSPVertex(gd_unused_mesh_vertex_group2, 3, 0),
    gsSP1Triangle(0,  1,  2, 0x0),
    gsSPEndDisplayList(),
};

static Gfx gd_dl_sprite_start_tex_block[] = {
    gsDPPipeSync(),
    gsDPSetCycleType(G_CYC_1CYCLE),
    gsSPTexture(0x8000, 0x8000, 0, G_TX_RENDERTILE, G_ON),
    gsDPSetAlphaCompare(G_AC_THRESHOLD),
    gsDPSetBlendColor(0, 0, 0, 1),
    gsDPSetRenderMode(G_RM_AA_ZB_TEX_EDGE, G_RM_NOOP2),
    gsDPSetCombineMode(G_CC_DECALRGBA, G_CC_DECALRGBA),
    gsDPSetTextureFilter(G_TF_BILERP),
    gsDPSetTexturePersp(G_TP_NONE),
    gsSPEndDisplayList(),
};

// linker (ROM addresses)
extern u8 _gd_dynlistsSegmentRomStart[];
extern u8 _gd_dynlistsSegmentRomEnd[];

// forward declarations
u32 new_gddl_from(Gfx *, s32);
void gd_setup_cursor(struct ObjGroup *);
void parse_p1_controller(void);
void update_cursor(void);
void update_view_and_dl(struct ObjView *);
void func_801A1A00(void);
void gddl_is_loading_shine_dl(s32);
void func_801A3370(f32, f32, f32);
void gd_put_sprite(u16 *, s32, s32, s32, s32);
void reset_cur_dl_indices(void);

typedef enum {
    GD_GL33_KIND_NONE = 0,
    GD_GL33_KIND_MATERIAL,
    GD_GL33_KIND_RED_STAR,
    GD_GL33_KIND_SILVER_STAR,
    GD_GL33_KIND_RED_SPARK,
    GD_GL33_KIND_SILVER_SPARK,
    GD_GL33_KIND_CURSOR
} GdGL33MtlKind;

typedef struct {
    GdGL33MtlKind kind;
    bool is_shine;
    bool is_stub;
    RenderLights lights;
    uint8_t prim_col[4];
    float hilite_dir[3];
} GdGL33Mtl;

static GdGL33Mtl sGdGL33Mtls[MAX_GD_DLS];
static float sGdHiliteDir[3] = {0.0f, 0.5f, 0.866f};
static s32 sGdEmitActive = FALSE;
static u8 sGdRenderLayer = 0;
static float sGdViewMtx[4][4];
static float sGdProjMtx[4][4];
static float sGdModelMtxStack[32][4][4];
static int sGdModelSP = 0;
static u32 sGdGeomMode = G_ZBUFFER | G_SHADE | G_CULL_BACK | G_LIGHTING | G_SHADING_SMOOTH;
static bool sGdShineActive = false;
static uint8_t sGdPrimCol[4] = {255, 255, 255, 255};
static float sGdNormFloat[3] = {0.0f, 0.0f, 1.0f};
static float sGdTCFloat[2] = {0.0f, 0.0f};
static RenderLights sGdActiveLights;
static bool sGdLightsDirty = true;
static const void *sGdCursorTex = NULL;
static f32 sGdCursorX = 100.0f, sGdCursorY = 100.0f;
static RenderVertex sGdBatchVerts[512];
static int sGdBatchCount = 0;

static const u8 * const sGdRedStarTexs[8] = {
    gd_texture_red_star_0, gd_texture_red_star_1, gd_texture_red_star_2, gd_texture_red_star_3,
    gd_texture_red_star_4, gd_texture_red_star_5, gd_texture_red_star_6, gd_texture_red_star_7,
};
static const u8 * const sGdWhiteStarTexs[8] = {
    gd_texture_white_star_0, gd_texture_white_star_1, gd_texture_white_star_2, gd_texture_white_star_3,
    gd_texture_white_star_4, gd_texture_white_star_5, gd_texture_white_star_6, gd_texture_white_star_7,
};
static const u8 * const sGdSparkleTexs[6] = {
    gd_texture_sparkle_4, gd_texture_sparkle_3, gd_texture_sparkle_2,
    gd_texture_sparkle_1, gd_texture_sparkle_0,
#ifndef TEXTURE_FIX
    gd_texture_sparkle_4,
#else
    gd_texture_sparkle_5,
#endif
};

static void gd_gl33_mat4_ident(float m[4][4]) {
    memset(m, 0, sizeof(float) * 16);
    m[0][0] = m[1][1] = m[2][2] = m[3][3] = 1.0f;
}

static void gd_gl33_mat4_mul(float res[4][4], const float a[4][4], const float b[4][4]) {
    float tmp[4][4];
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            tmp[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j] + a[i][3] * b[3][j];
        }
    }
    memcpy(res, tmp, sizeof(tmp));
}

static inline s32 gd_clamp_s32(s32 v, s32 lo, s32 hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static void gd_gl33_ortho(float m[4][4], float l, float r, float b, float t, float n, float f) {
    gd_gl33_mat4_ident(m);
    m[0][0] = 2.0f / (r - l);
    m[1][1] = 2.0f / (t - b);
    m[2][2] = -2.0f / (f - n);
    m[3][0] = -(r + l) / (r - l);
    m[3][1] = -(t + b) / (t - b);
    m[3][2] = -(f + n) / (f - n);
}

s32 gd_gl33_emit_active(void) {
    return sGdEmitActive;
}

void gd_gl33_flush_batch(void) {
    if (!sGdEmitActive || sGdBatchCount <= 0) {
        sGdBatchCount = 0;
        return;
    }
    if (sGdLightsDirty) {
        RenderLights viewLights = sGdActiveLights;
        for (int i = 0; i < 2; i++) {
            float wx = sGdActiveLights.dirs[i][0];
            float wy = sGdActiveLights.dirs[i][1];
            float wz = sGdActiveLights.dirs[i][2];
            float vx = wx * sGdViewMtx[0][0] + wy * sGdViewMtx[1][0] + wz * sGdViewMtx[2][0];
            float vy = wx * sGdViewMtx[0][1] + wy * sGdViewMtx[1][1] + wz * sGdViewMtx[2][1];
            float vz = wx * sGdViewMtx[0][2] + wy * sGdViewMtx[1][2] + wz * sGdViewMtx[2][2];
            float vlen = sqrtf(vx * vx + vy * vy + vz * vz);
            if (vlen > 1e-6f) {
                viewLights.dirs[i][0] = vx / vlen;
                viewLights.dirs[i][1] = vy / vlen;
                viewLights.dirs[i][2] = vz / vlen;
            }
        }
        rq_push_lights_layered(&viewLights, sGdRenderLayer);
        sGdLightsDirty = false;
    }

    StaticMaterial mat;
    memset(&mat, 0, sizeof(mat));
    mat.geometry_mode = sGdGeomMode;
    bool has_zbuf = (sActiveView == NULL) || ((sActiveView->flags & VIEW_ALLOC_ZBUF) != 0);
    if (D_801BB184 != 0xff) {
        mat.other_mode_l = has_zbuf ? (G_RM_AA_ZB_XLU_SURF | G_RM_AA_ZB_XLU_SURF2)
                                    : (G_RM_AA_XLU_SURF | G_RM_AA_XLU_SURF2);
    } else {
        mat.other_mode_l = G_RM_AA_ZB_OPA_INTER | G_RM_NOOP2;
    }

    if (sGdShineActive) {
        /* Transform world-space Phong light direction into camera (view) space, then compute
         * N64-style specular highlight UVs around half-vector H = normalize(L_view + V_view). */
        float wlx = sGdHiliteDir[0], wly = sGdHiliteDir[1], wlz = sGdHiliteDir[2];
        float lx = wlx * sGdViewMtx[0][0] + wly * sGdViewMtx[1][0] + wlz * sGdViewMtx[2][0];
        float ly = wlx * sGdViewMtx[0][1] + wly * sGdViewMtx[1][1] + wlz * sGdViewMtx[2][1];
        float lz = wlx * sGdViewMtx[0][2] + wly * sGdViewMtx[1][2] + wlz * sGdViewMtx[2][2];
        float llen = sqrtf(lx * lx + ly * ly + lz * lz);
        if (llen > 1e-6f) { lx /= llen; ly /= llen; lz /= llen; }
        else { lx = 0.0f; ly = 0.5f; lz = 0.866f; }

        float hx = lx, hy = ly, hz = lz + 1.0f;
        float hlen = sqrtf(hx * hx + hy * hy + hz * hz);
        if (hlen > 1e-6f) { hx /= hlen; hy /= hlen; hz /= hlen; }
        else { hx = 0.0f; hy = 0.0f; hz = 1.0f; }

        /* Right-handed orthonormal basis (R, U, H) around H */
        float rx = hz, ry = 0.0f, rz = -hx;
        float rlen = sqrtf(rx * rx + rz * rz);
        if (rlen > 1e-6f) { rx /= rlen; rz /= rlen; }
        else { rx = 1.0f; ry = 0.0f; rz = 0.0f; }
        float ux = hy * rz - hz * ry;
        float uy = hz * rx - hx * rz;
        float uz = hx * ry - hy * rx;

        /* Row-vector MV = Model * View */
        float mv[3][3];
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 3; c++) {
                mv[r][c] = sGdModelMtxStack[sGdModelSP][r][0] * sGdViewMtx[0][c]
                         + sGdModelMtxStack[sGdModelSP][r][1] * sGdViewMtx[1][c]
                         + sGdModelMtxStack[sGdModelSP][r][2] * sGdViewMtx[2][c];
            }
        }
        for (int i = 0; i < sGdBatchCount; i++) {
            float nx = sGdBatchVerts[i].color_or_normal[0];
            float ny = sGdBatchVerts[i].color_or_normal[1];
            float nz = sGdBatchVerts[i].color_or_normal[2];
            float vx = nx * mv[0][0] + ny * mv[1][0] + nz * mv[2][0];
            float vy = nx * mv[0][1] + ny * mv[1][1] + nz * mv[2][1];
            float vz = nx * mv[0][2] + ny * mv[1][2] + nz * mv[2][2];
            float vlen = sqrtf(vx * vx + vy * vy + vz * vz);
            if (vlen > 1e-6f) { vx /= vlen; vy /= vlen; vz /= vlen; }

            float dz = vx * hx + vy * hy + vz * hz;
            if (dz <= 0.0f) {
                sGdBatchVerts[i].uv[0] = 0.5f;
                sGdBatchVerts[i].uv[1] = 0.5f;
            } else {
                float dx = vx * rx + vy * ry + vz * rz;
                float dy = vx * ux + vy * uy + vz * uz;
                float u = 16.0f + dx * 15.5f;
                float v = 16.0f - dy * 15.5f;
                if (u < 0.5f) u = 0.5f; else if (u > 31.5f) u = 31.5f;
                if (v < 0.5f) v = 0.5f; else if (v > 31.5f) v = 31.5f;
                sGdBatchVerts[i].uv[0] = u;
                sGdBatchVerts[i].uv[1] = v;
            }
        }

        const Gfx cc = gsDPSetCombineMode(G_CC_HILITERGBA, G_CC_HILITERGBA);
        mat.cc_w0 = cc.words.w0;
        mat.cc_w1 = cc.words.w1;
        mat.tex_on = true;
        mat.tex_scale_s = 0x07C0;
        mat.tex_scale_t = 0x07C0;
        memcpy(mat.prim_color, sGdPrimCol, 4);
        rq_push_dynamic_tris_layered(sGdBatchVerts, (size_t)sGdBatchCount, &mat,
                                     sGdModelMtxStack[sGdModelSP],
                                     gd_texture_mario_face_shine, G_IM_FMT_IA, G_IM_SIZ_8b,
                                     32, 32, G_TX_CLAMP, G_TX_CLAMP,
                                     true, sGdRenderLayer);
    } else {
        const Gfx cc = gsDPSetCombineMode(G_CC_SHADE, G_CC_SHADE);
        mat.cc_w0 = cc.words.w0;
        mat.cc_w1 = cc.words.w1;
        rq_push_dynamic_tris_layered(sGdBatchVerts, (size_t)sGdBatchCount, &mat,
                                     sGdModelMtxStack[sGdModelSP],
                                     NULL, 0, 0, 0, 0, 0, 0, false, sGdRenderLayer);
    }
    sGdBatchCount = 0;
}

// TODO: make a gddl_num_t?

u32 get_alloc_mem_amt(void) {
    return sAllocMemory;
}

s32 gd_get_ostime(void) {
    return osGetTime();
}

f32 get_time_scale(void) {
    return sTimeScaleFactor;
}

void dump_disp_list(void) {
    gd_printf("%d\n", sCurrentGdDl->id);
    gd_printf("Vtx=%d/%d, Mtx=%d/%d, Light=%d/%d, Gfx=%d/%d\n", sCurrentGdDl->curVtxIdx,
              sCurrentGdDl->totalVtx, sCurrentGdDl->curMtxIdx, sCurrentGdDl->totalMtx,
              sCurrentGdDl->curLightIdx, sCurrentGdDl->totalLights, sCurrentGdDl->curGfxIdx,
              sCurrentGdDl->totalGfx);
}

Gfx *next_gfx(void) {
    if (sCurrentGdDl->curGfxIdx >= sCurrentGdDl->totalGfx) {
        dump_disp_list();
        fatal_printf("Gfx list overflow");
    }

    return &sCurrentGdDl->gfx[sCurrentGdDl->curGfxIdx++];
}

Lights4 *next_light(void) {
    if (sCurrentGdDl->curLightIdx >= sCurrentGdDl->totalLights) {
        dump_disp_list();
        fatal_printf("Light list overflow");
    }

    return &sCurrentGdDl->light[sCurrentGdDl->curLightIdx++];
}

Mtx *next_mtx(void) {
    if (sCurrentGdDl->curMtxIdx >= sCurrentGdDl->totalMtx) {
        dump_disp_list();
        fatal_printf("Mtx list overflow");
    }

    return &sCurrentGdDl->mtx[sCurrentGdDl->curMtxIdx++];
}

Vtx *next_vtx(void) {
    if (sCurrentGdDl->curVtxIdx >= sCurrentGdDl->totalVtx) {
        dump_disp_list();
        fatal_printf("Vtx list overflow");
    }

    return &sCurrentGdDl->vtx[sCurrentGdDl->curVtxIdx++];
}

/* 249A20 -> 249AAC */
Vp *next_vp(void) {
    if (sCurrentGdDl->curVpIdx >= sCurrentGdDl->totalVp) {
        dump_disp_list();
        fatal_printf("Vp list overflow");
    }

    return &sCurrentGdDl->vp[sCurrentGdDl->curVpIdx++];
}

/* 249AAC -> 249AEC */
f64 gd_sin_d(f64 x) {
    return sinf(x);
}

/* 249AEC -> 249B2C */
f64 gd_cos_d(f64 x) {
    return cosf(x);
}

/* 249B2C -> 249BA4 */
f64 gd_sqrt_d(f64 x) {
    if (x < 1.0e-7) {
        return 0.0;
    }
    return sqrtf(x);
}

/* 249BA4 -> 249BCC */
f64 Unknown8019B3D4(UNUSED f64 x) {
    return 0.0;
}

/* 249BCC -> 24A19C */
void gd_printf(const char *format, ...) {
    s32 i; // 15c
    UNUSED u32 pad158;
    char c; // 157
    char f; // 156
    UNUSED u32 pad150;
    char buf[0x100]; // 50
    char *csr = buf; // 4c
    char spec[8];    // 44; goddard specifier string
    UNUSED u32 pad40;
    union PrintVal val; // 38;
    va_list args;       // 34

    *csr = '\0';
    va_start(args, format);
    while ((c = *format++)) {
        switch (c) {
            case '%':
                f = *format++;
                i = 0;
                // handle f32 precision formatter (N.Mf)
                if (f >= '0' && f <= '9') {
                    for (i = 0; i < 3; i++) {
                        if ((f >= '0' && f <= '9') || f == '.') {
                            spec[i] = f;
                        } else {
                            break;
                        }

                        f = *format++;
                    }
                }

                spec[i] = f;
                i++;
                spec[i] = '\0';

                switch ((c = spec[0])) {
                    case 'd':
                        val.i = va_arg(args, s32);
                        csr = sprint_val_withspecifiers(csr, val, spec);
                        break;
                    case 'x':
                        val.i = va_arg(args, u32);
                        csr = sprint_val_withspecifiers(csr, val, spec);
                        break;
                    case '%':
                        *csr = '%';
                        csr++;
                        *csr = '\0';
                        break;
                        break; // needed to match
                    case 'f':
                        val.f = (f32) va_arg(args, double);
                        csr = sprint_val_withspecifiers(csr, val, spec);
                        break;
                    case 's':
                        csr = gd_strcat(csr, va_arg(args, char *));
                        break;
                    case 'c':
                        //! @bug formatter 'c' uses `s32` for va_arg instead of `char`
                        *csr = va_arg(args, s32);
                        csr++;
                        *csr = '\0';
                        break;
                    default:
                        if (spec[3] == 'f') {
                            val.f = (f32) va_arg(args, double);
                            csr = sprint_val_withspecifiers(csr, val, spec);
                        }
                        break;
                }
                break;
            case '\\':
                *csr = '\\';
                csr++;
                *csr = '\0';
                break;
            case '\n':
                *csr = '\n';
                csr++;
                *csr = '\0';
                break;
            default:
                *csr = c;
                csr++;
                *csr = '\0';
                break;
        }
    }
    va_end(args);

    *csr = '\0';
    if (csr - buf >= ARRAY_COUNT(buf) - 1) {
        fatal_printf("printf too long");
    }
}

/* 24A19C -> 24A1D4 */
void gd_exit(UNUSED s32 code) {
    gd_printf("exit\n");
    while (TRUE) {
    }
}

/* 24A1D4 -> 24A220; orig name: func_8019BA04 */
void gd_free(void *ptr) {
    sAllocMemory -= gd_free_mem(ptr);
}

/* 24A220 -> 24A318 */
void *gd_allocblock(u32 size) {
    void *block; // 1c

    size = ALIGN(size, 8);
    if ((sMemBlockPoolUsed + size) > sMemBlockPoolSize) {
        gd_printf("gd_allocblock(): Failed request: %dk (%d bytes)\n", size / 1024, size);
        gd_printf("gd_allocblock(): Heap usage: %dk (%d bytes) \n", sMemBlockPoolUsed / 1024,
                  sMemBlockPoolUsed);
        print_all_memtrackers();
        mem_stats();
        fatal_printf("exit");
    }

    block = sMemBlockPoolBase + sMemBlockPoolUsed;
    sMemBlockPoolUsed += size;
    return block;
}

/* 24A318 -> 24A3E8 */
void *gd_malloc(u32 size, u8 perm) {
    void *ptr; // 1c
    size = ALIGN(size, 8);
    ptr = gd_request_mem(size, perm);

    if (ptr == NULL) {
        gd_printf("gd_malloc(): Failed request: %dk (%d bytes)\n", size / 1024, size);
        gd_printf("gd_malloc(): Heap usage: %dk (%d bytes) \n", sAllocMemory / 1024, sAllocMemory);
        print_all_memtrackers();
        mem_stats();
        return NULL;
    }

    sAllocMemory += size;

    return ptr;
}

/* 24A3E8 -> 24A420; orig name: func_8019BC18 */
void *gd_malloc_perm(u32 size) {
    return gd_malloc(size, PERM_G_MEM_BLOCK);
}

/* 24A420 -> 24A458; orig name: func_8019BC50 */
void *gd_malloc_temp(u32 size) {
    return gd_malloc(size, TEMP_G_MEM_BLOCK);
}

/* 24A458 -> 24A4A4 */
void *Unknown8019BC88(u32 size, u32 count) {
    return gd_malloc_perm(size * count);
}

/* 24A4A4 -> 24A4DC */
void *Unknown8019BCD4(u32 size) {
    return gd_malloc_perm(size);
}

/* 24A4DC -> 24A598 */
void func_8019BD0C(s32 dlNum, s32 gfxIdx) {
    if (!sGdEmitActive || dlNum <= 0 || dlNum >= MAX_GD_DLS) return;
    gd_gl33_flush_batch();

    GdGL33Mtl *m = &sGdGL33Mtls[dlNum];
    if (m->kind == GD_GL33_KIND_CURSOR) {
        if (sGdCursorTex != NULL) {
            static const float white[4] = {1.0f, 1.0f, 1.0f, 1.0f};
            rq_push_quad_2d(sGdCursorX, sGdCursorY, 32.0f, 32.0f, sGdCursorTex,
                            G_IM_FMT_RGBA, G_IM_SIZ_16b, 32, 32, white);
        }
        return;
    }

    const u8 *tex = NULL;
    const Vtx_t *src_vtx = NULL;
    StaticMaterial mat;
    memset(&mat, 0, sizeof(mat));
    mat.geometry_mode = G_ZBUFFER | G_SHADE | G_SHADING_SMOOTH;
    mat.other_mode_l = G_RM_AA_ZB_TEX_EDGE | G_RM_NOOP2;
    mat.tex_on = true;
    uint8_t wrap = G_TX_CLAMP;
    float uv_div = 32.0f;

    int idx = (gfxIdx > 0) ? (gfxIdx - 1) : 0;
    if (m->kind == GD_GL33_KIND_RED_STAR || m->kind == GD_GL33_KIND_SILVER_STAR) {
        if (idx > 15) idx = 15;
        tex = (m->kind == GD_GL33_KIND_RED_STAR) ? sGdRedStarTexs[idx / 2] : sGdWhiteStarTexs[idx / 2];
        src_vtx = gd_vertex_star;
        const Gfx cc = gsDPSetCombineMode(G_CC_DECALRGBA, G_CC_DECALRGBA);
        mat.cc_w0 = cc.words.w0;
        mat.cc_w1 = cc.words.w1;
        wrap = G_TX_CLAMP;
        uv_div = 32.0f;
    } else if (m->kind == GD_GL33_KIND_RED_SPARK || m->kind == GD_GL33_KIND_SILVER_SPARK) {
        if (idx > 11) idx = 11;
        tex = sGdSparkleTexs[idx / 2];
        src_vtx = gd_vertex_sparkle;
        const Gfx cc = gsDPSetCombineMode(G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
        mat.cc_w0 = cc.words.w0;
        mat.cc_w1 = cc.words.w1;
        mat.prim_color[0] = 255;
        mat.prim_color[1] = (m->kind == GD_GL33_KIND_RED_SPARK) ? 0 : 255;
        mat.prim_color[2] = (m->kind == GD_GL33_KIND_RED_SPARK) ? 0 : 255;
        mat.prim_color[3] = 255;
        wrap = G_TX_WRAP | G_TX_NOMIRROR;
        uv_div = 64.0f; // gsSPTexture(0x8000, 0x8000) halves UVs
    } else {
        return;
    }

    static const int tri_idx[6] = {0, 1, 2, 0, 2, 3};
    RenderVertex verts[6];
    for (int i = 0; i < 6; i++) {
        const Vtx_t *sv = &src_vtx[tri_idx[i]];
        verts[i].pos[0] = (float)sv->ob[0];
        verts[i].pos[1] = (float)sv->ob[1];
        verts[i].pos[2] = (float)sv->ob[2];
        verts[i].uv[0] = (float)sv->tc[0] / uv_div + 0.5f;
        verts[i].uv[1] = (float)sv->tc[1] / uv_div + 0.5f;
        verts[i].color_or_normal[0] = 1.0f;
        verts[i].color_or_normal[1] = 1.0f;
        verts[i].color_or_normal[2] = 1.0f;
        verts[i].color_or_normal[3] = 1.0f;
    }
    rq_push_dynamic_tris_layered(verts, 6, &mat, sGdModelMtxStack[sGdModelSP],
                                 tex, G_IM_FMT_RGBA, G_IM_SIZ_16b, 32, 32,
                                 wrap, wrap, true, sGdRenderLayer);
}

/* 24A598 -> 24A610; orig name: func_8019BDC8 */
void branch_cur_dl_to_num(s32 dlNum) {
    if (!sGdEmitActive || dlNum <= 0 || dlNum >= MAX_GD_DLS) return;
    GdGL33Mtl *m = &sGdGL33Mtls[dlNum];
    if (m->kind != GD_GL33_KIND_MATERIAL) return;
    gd_gl33_flush_batch();
    sGdShineActive = m->is_shine;
    memcpy(sGdPrimCol, m->prim_col, 4);
    memcpy(sGdHiliteDir, m->hilite_dir, sizeof(sGdHiliteDir));
    sGdActiveLights = m->lights;
    sGdLightsDirty = true;
}

/* 24A610 -> 24A640 */
Gfx *Unknown8019BE40(s32 num) {
    return sGdDLArray[num]->gfx;
}

/* 24A640 -> 24A8D0; orig name: func_8019BE70 */
void setup_stars(void) {
    gShapeRedStar = make_shape(0, "redstar");
    gShapeRedStar->gdDls[0] = new_gddl_from(NULL, 0);
    gShapeRedStar->gdDls[1] = gShapeRedStar->gdDls[0];
    sGdDLArray[gShapeRedStar->gdDls[0]]->dlptr = gd_red_star_dl_array;
    sGdDLArray[gShapeRedStar->gdDls[1]]->dlptr = gd_red_star_dl_array;

    gShapeSilverStar = make_shape(0, "silverstar");
    gShapeSilverStar->gdDls[0] = new_gddl_from(NULL, 0);
    gShapeSilverStar->gdDls[1] = gShapeSilverStar->gdDls[0];
    sGdDLArray[gShapeSilverStar->gdDls[0]]->dlptr = gd_silver_star_dl_array;
    sGdDLArray[gShapeSilverStar->gdDls[1]]->dlptr = gd_silver_star_dl_array;

    // make_shape names of the dl array they call are misnamed (swapped)
    // "sspark" calls red sparkles and "rspark" calls silver sparkles
    gShapeRedSpark = make_shape(0, "sspark");
    gShapeRedSpark->gdDls[0] = new_gddl_from(NULL, 0);
    gShapeRedSpark->gdDls[1] = gShapeRedSpark->gdDls[0];
    sGdDLArray[gShapeRedSpark->gdDls[0]]->dlptr = gd_red_sparkle_dl_array;
    sGdDLArray[gShapeRedSpark->gdDls[1]]->dlptr = gd_red_sparkle_dl_array;

    gShapeSilverSpark = make_shape(0, "rspark");
    gShapeSilverSpark->gdDls[0] = new_gddl_from(NULL, 0);
    gShapeSilverSpark->gdDls[1] = gShapeSilverSpark->gdDls[0];
    sGdDLArray[gShapeSilverSpark->gdDls[0]]->dlptr = gd_silver_sparkle_dl_array;
    sGdDLArray[gShapeSilverSpark->gdDls[1]]->dlptr = gd_silver_sparkle_dl_array;
    sGdGL33Mtls[gShapeRedStar->gdDls[0]].kind = GD_GL33_KIND_RED_STAR;
    sGdGL33Mtls[gShapeSilverStar->gdDls[0]].kind = GD_GL33_KIND_SILVER_STAR;
    sGdGL33Mtls[gShapeRedSpark->gdDls[0]].kind = GD_GL33_KIND_RED_SPARK;
    sGdGL33Mtls[gShapeSilverSpark->gdDls[0]].kind = GD_GL33_KIND_SILVER_SPARK;
}

/* 24A8D0 -> 24AA40 */
void setup_timers(void) {
    start_timer("updateshaders");
    stop_timer("updateshaders");
    start_timer("childpos");
    stop_timer("childpos");
    start_timer("netupd");
    stop_timer("netupd");
    start_timer("drawshape2d");
    stop_timer("drawshape2d");

    start_timer("drawshape");
    start_timer("drawobj");
    start_timer("drawscene");
    start_timer("camsearch");
    start_timer("move_animators");
    start_timer("move_nets");
    stop_timer("move_animators");
    stop_timer("move_nets");
    stop_timer("drawshape");
    stop_timer("drawobj");
    stop_timer("drawscene");
    stop_timer("camsearch");

    start_timer("move_bones");
    stop_timer("move_bones");
    start_timer("move_skin");
    stop_timer("move_skin");
    start_timer("draw1");
    stop_timer("draw1");
    start_timer("dynamics");
    stop_timer("dynamics");
}

/* 24AA40 -> 24AA58 */
void Unknown8019C270(u8 *buf) {
    gGdStreamBuffer = buf;
}

/* 24AA58 -> 24AAA8 */
void Unknown8019C288(s32 stickX, s32 stickY) {
    struct GdControl *ctrl = &gGdCtrl; // 4

    ctrl->stickXf = (f32) stickX;
    ctrl->stickYf = (f32)(stickY / 2);
}

/* 24AAA8 -> 24AAE0; orig name: func_8019C2D8 */
void gd_add_to_heap(void *addr, u32 size) {
    // TODO: is this `1` for permanence special?
    gd_add_mem_to_heap(size, addr, 1);
}

/* 24AAE0 -> 24AB7C */
void gdm_init(void *blockpool, u32 size) {
    UNUSED u32 pad;

    add_to_stacktrace("gdm_init");
    // Align downwards?
    size = (size - 8) & ~7;
    // Align to next double word boundry?
    blockpool = (void *) (((uintptr_t) blockpool + 8) & ~7);
    sMemBlockPoolBase = blockpool;
    sMemBlockPoolSize = size;
    sMemBlockPoolUsed = 0;
    sAllocMemory = 0;
    init_mem_block_lists();
    gd_reset_sfx();
    imout();
}

/* 24AB7C -> 24AC18 */
void gdm_setup(void) {
    UNUSED u32 pad;

    add_to_stacktrace("gdm_setup");
    sYoshiSceneGrp = NULL;
    sMarioSceneGrp = NULL;
    sUpdateYoshiScene = FALSE;
    sUpdateMarioScene = FALSE;
    sCarGdDlNum = 0;
    gd_init();
    load_shapes2();
    reset_cur_dl_indices();
    setup_stars();
    imout();
}

/* 24AC18 -> 24AC2C */
void Unknown8019C448(UNUSED u32 a0) {
}

/* 24AC2C -> 24AC80; not called; orig name: Unknown8019C45C */
void print_gdm_stats(void) {
    stop_memtracker("total");
    gd_printf("\ngdm stats:\n");
    print_all_memtrackers();
    mem_stats();
    start_memtracker("total");
}

/* 24AC80 -> 24AD14; orig name: func_8019C4B0 */
struct ObjView *make_view_withgrp(char *name, struct ObjGroup *grp) {
    struct ObjView *view;            // 2c
    UNUSED struct ObjGroup *viewgrp; // 28

    view = make_view(name, (VIEW_DRAW | VIEW_ALLOC_ZBUF | VIEW_MOVEMENT), 1, 0, 0, 320, 240, grp);
    viewgrp = make_group(2, grp, view);
    view->lights = gGdLightGroup;

    return view;
}

/* 24AD14 -> 24AEB8 */
void gdm_maketestdl(s32 id) {
    UNUSED u32 pad[3];

    add_to_stacktrace("gdm_maketestdl");
    switch (id) {
        case 0:
            sYoshiSceneView = make_view_withgrp("yoshi_scene", sYoshiSceneGrp);
            break;
        case 1:
            reset_nets_and_gadgets(sYoshiSceneGrp);
            break;
        case 2: // normal Mario head
            if (sMarioSceneGrp == NULL) {
                load_mario_head(animate_mario_head_normal);
                sMarioSceneGrp = gMarioFaceGrp; // gMarioFaceGrp set by load_mario_head
                gd_setup_cursor(NULL);
            }
            sMSceneView = make_view_withgrp("mscene", sMarioSceneGrp);
            break;
        case 3: // game over Mario head
            if (sMarioSceneGrp == NULL) {
                load_mario_head(animate_mario_head_gameover);
                sMarioSceneGrp = gMarioFaceGrp;
                gd_setup_cursor(NULL);
            }
            sMSceneView = make_view_withgrp("mscene", sMarioSceneGrp);
            break;
        case 4:
            sCarSceneView = make_view_withgrp("car_scene", sCarSceneGrp);
            break;
        case 5:
            reset_nets_and_gadgets(sCarSceneGrp);
            break;
        default:
            fatal_printf("gdm_maketestdl(): unknown dl");
    }
    imout();
}

/* 24AEB8 -> 24AED0 */
void set_time_scale(f32 factor) {
    sTimeScaleFactor = factor;
}

/* 24AED0 -> 24AF04 */
void Unknown8019C840(void) {
    gd_printf("\n");
    print_all_timers();
}

/* 24AF04 -> 24AFC0; orig name: Proc8019C734 */
void gd_vblank(void) {
    gd_sfx_played();
    if (sUpdateYoshiScene) {
        apply_to_obj_types_in_group(OBJ_TYPE_NETS, (applyproc_t) convert_net_verts, sYoshiSceneGrp);
    }
    if (sUpdateMarioScene) {
        apply_to_obj_types_in_group(OBJ_TYPE_NETS, (applyproc_t) convert_net_verts, sMarioSceneGrp);
    }
    sUpdateYoshiScene = FALSE;
    sUpdateMarioScene = FALSE;
    gGdFrameBuf ^= 1;
    reset_cur_dl_indices();
    parse_p1_controller();
    update_cursor();
}

/* 24AFC0 -> 24B058; orig name: func_8019C7F0 */
void gd_copy_p1_contpad(OSContPad *p1cont) {
    u32 i;                                    // 24
    u8 *contdata = (u8 *) p1cont;             // 20
    u8 *gd_contdata = (u8 *) &sGdContPads[0]; // 1c

    for (i = 0; i < sizeof(OSContPad); i++) {
        gd_contdata[i] = contdata[i];
    }

    if (p1cont->button & Z_TRIG) {
        print_all_timers();
    }
}

/* 24B058 -> 24B088; orig name: gd_sfx_to_play */
s32 gd_sfx_to_play(void) {
    return gd_new_sfx_to_play();
}

void gdm_gettestdl_gl33(s32 id, u8 layer) {
    start_timer("dlgen");
    sGdEmitActive = TRUE;
    sGdRenderLayer = layer;
    sGdBatchCount = 0;
    sGdShineActive = false;
    sGdLightsDirty = true;
    memset(&sGdActiveLights, 0, sizeof(sGdActiveLights));
    sGdGeomMode = G_ZBUFFER | G_SHADE | G_CULL_BACK | G_LIGHTING | G_SHADING_SMOOTH;
    gd_gl33_mat4_ident(sGdViewMtx);
    gd_gl33_mat4_ident(sGdProjMtx);
    sGdModelSP = 0;
    gd_gl33_mat4_ident(sGdModelMtxStack[0]);

    switch (id) {
        case 2:
        case 3:
            setup_timers();
            update_view_and_dl(sMSceneView);
            if (sHandView != NULL) {
                update_view_and_dl(sHandView);
            }
            gd_gl33_flush_batch();
            sUpdateMarioScene = TRUE;
            break;
        default:
            fatal_printf("gdm_gettestdl_gl33(): %d out of range", id);
    }

    sGdEmitActive = FALSE;
    stop_timer("dlgen");
}

/* 24B418 -> 24B4CC; not called */
void gdm_getpos(s32 id, struct GdVec3f *dst) {
    struct GdObj *dobj; // 1c
    switch (id) {
        case 5:
            set_gd_mtx_parameters(G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_PUSH);
            dobj = d_use_obj("testnet2");
            dst->x = ((struct ObjNet *) dobj)->unk14.x;
            dst->y = ((struct ObjNet *) dobj)->unk14.y;
            dst->z = ((struct ObjNet *) dobj)->unk14.z;
            break;
        default:
            fatal_printf("gdm_getpos(): %d out of range", id);
    }
    return;
}

/* 24B4CC -> 24B5A8; orig name: func_8019CCFC */
void bound_on_active_view(f32 *x, f32 *y) {
    struct ObjView *view = sActiveView;

    if (*x < 0.0f) {
        *x = 0.0f;
    } else if (*x > view->lowerRight.x) {
        *x = view->lowerRight.x;
    }

    if (*y < 0.0f) {
        *y = 0.0f;
    } else if (*y > view->lowerRight.y) {
        *y = view->lowerRight.y;
    }
}

/* 24B5A8 -> 24B5D4; orig name: func_8019CDD8 */
void fatal_no_dl_mem(void) {
    fatal_printf("Out of DL mem\n");
}

/* 24B5D4 -> 24B6AC */
struct GdDisplayList *alloc_displaylist(u32 id) {
    struct GdDisplayList *gdDl;

    gdDl = gd_malloc_perm(sizeof(struct GdDisplayList));
    if (gdDl == NULL) {
        fatal_no_dl_mem();
    }

    gdDl->number = sGdDlCount++;
    if (sGdDlCount >= MAX_GD_DLS) {
        fatal_printf("alloc_displaylist() too many display lists %d (MAX %d)", sGdDlCount + 1,
                     MAX_GD_DLS);
    }
    sGdDLArray[gdDl->number] = gdDl;
    gdDl->id = id;
    return gdDl;
}

/* 24B6AC -> 24B7A0; orig name: func_8019CEDC */
void cpy_remaining_gddl(struct GdDisplayList *dst, struct GdDisplayList *src) {
    dst->vtx = &DL_CURRENT_VTX(src);
    dst->mtx = &DL_CURRENT_MTX(src);
    dst->light = &DL_CURRENT_LIGHT(src);
    dst->gfx = &DL_CURRENT_GFX(src);
    dst->vp = &DL_CURRENT_VP(src);
    dst->totalVtx = src->totalVtx - src->curVtxIdx;
    dst->totalMtx = src->totalMtx - src->curMtxIdx;
    dst->totalLights = src->totalLights - src->curLightIdx;
    dst->totalGfx = src->totalGfx - src->curGfxIdx;
    dst->totalVp = src->totalVp - src->curVpIdx;
    dst->curVtxIdx = 0;
    dst->curMtxIdx = 0;
    dst->curLightIdx = 0;
    dst->curGfxIdx = 0;
    dst->curVpIdx = 0;
}

/* 24B7A0 -> 24B7F8; orig name: func_8019CFD0 */
struct GdDisplayList *create_child_gdl(s32 id, struct GdDisplayList *srcDl) {
    struct GdDisplayList *newDl;

    newDl = alloc_displaylist(id);
    newDl->parent = srcDl;
    cpy_remaining_gddl(newDl, srcDl);
//! @bug No return statement, despite return value being used.
//!      Goddard lucked out that `v0` return from alloc_displaylist()
//!      is not overwriten, as that pointer is what should be returned
#ifdef AVOID_UB
    return newDl;
#endif
}

/* 24B7F8 -> 24BA48; orig name: func_8019D028 */
struct GdDisplayList *new_gd_dl(s32 id, s32 gfxs, s32 verts, s32 mtxs, s32 lights, s32 vps) {
    struct GdDisplayList *dl; // 24

    dl = alloc_displaylist(id);
    dl->parent = NULL;
    if (verts == 0) {
        verts = 1;
    }
    dl->curVtxIdx = 0;
    dl->totalVtx = verts;
    if ((dl->vtx = gd_malloc_perm(verts * sizeof(Vtx))) == NULL) {
        fatal_no_dl_mem();
    }

    if (mtxs == 0) {
        mtxs = 1;
    }
    dl->curMtxIdx = 0;
    dl->totalMtx = mtxs;
    if ((dl->mtx = gd_malloc_perm(mtxs * sizeof(Mtx))) == NULL) {
        fatal_no_dl_mem();
    }

    if (lights == 0) {
        lights = 1;
    }
    dl->curLightIdx = 0;
    dl->totalLights = lights;
    if ((dl->light = gd_malloc_perm(lights * sizeof(Lights4))) == NULL) {
        fatal_no_dl_mem();
    }

    if (gfxs == 0) {
        gfxs = 1;
    }
    dl->curGfxIdx = 0;
    dl->totalGfx = gfxs;
    if ((dl->gfx = gd_malloc_perm(gfxs * sizeof(Gfx))) == NULL) {
        fatal_no_dl_mem();
    }

    if (vps == 0) {
        vps = 1;
    }
    dl->curVpIdx = 0;
    dl->totalVp = vps;
    if ((dl->vp = gd_malloc_perm(vps * sizeof(Vp))) == NULL) {
        fatal_no_dl_mem();
    }

    dl->dlptr = NULL;
    return dl;
}


/* 24BB30 -> 24BED8; orig name: func_8019D360 */
void gd_draw_rect(f32 ulx, f32 uly, f32 lrx, f32 lry) {
    UNUSED f32 _ulx = ulx, _uly = uly, _lrx = lrx, _lry = lry;
}

/* 24BED8 -> 24CAC8; orig name: func_8019D708 */
void gd_draw_border_rect(f32 ulx, f32 uly, f32 lrx, f32 lry) {
    UNUSED f32 _ulx = ulx, _uly = uly, _lrx = lrx, _lry = lry;
}

/* 24CAC8 -> 24CDB4; orig name: func_8019E2F8 */
void gd_set_fill(struct GdColour *colour) {
    UNUSED struct GdColour *c = colour;
}

/* 24CDB4 -> 24CE10; orig name: func_8019E5E4 */
void gd_set_zb_area(void) {
}

/* 24CE10 -> 24CF2C; orig name: func_8019E640 */
void gd_set_color_fb(void) {
}

/* 24CF2C -> 24CFCC; orig name: func_8019E75C */
void reset_cur_dl_indices(void) {
    sMHeadMainDls[gGdFrameBuf]->curGfxIdx = 0;
    sCurrentGdDl = sDynDlSet1[gGdFrameBuf];
    sCurrentGdDl->curVtxIdx = 0;
    sCurrentGdDl->curMtxIdx = 0;
    sCurrentGdDl->curLightIdx = 0;
    sCurrentGdDl->curGfxIdx = 0;
    sCurrentGdDl->curVpIdx = 0;
}

/* 24CFCC -> 24D044; orig name: func_8019E7FC */
void reset_dlnum_indices(s32 num) {
    sCurrentGdDl = sGdDLArray[num];
    sCurrentGdDl->curVtxIdx = 0;
    sCurrentGdDl->curMtxIdx = 0;
    sCurrentGdDl->curLightIdx = 0;
    sCurrentGdDl->curGfxIdx = 0;
    sCurrentGdDl->curVpIdx = 0;
}

/* 24D044 -> 24D064; orig name: func_8019E874 */
void stash_current_gddl(void) {
    sGdDlStash = sCurrentGdDl;
}

/* 24D064 -> 24D084; orig name: func_8019E894 */
void pop_gddl_stash(void) {
    sCurrentGdDl = sGdDlStash;
}

/* 24D084 -> 24D1D4 */
s32 gd_startdisplist(s32 memarea) {
    D_801BB018 = 0;
    D_801BB01C = 1;

    switch (memarea) {
        case 7:
            sCurrentGdDl = create_child_gdl(0, sStaticDl);
            break;
        case 8:
            if (sActiveView->id > 2) {
                fatal_printf("gd_startdisplist(): Too many views to display");
            }

            sCurrentGdDl = D_801BD7C8[sActiveView->id][gGdFrameBuf];
            cpy_remaining_gddl(sCurrentGdDl, sCurrentGdDl->parent);
            break;
        default:
            fatal_printf("gd_startdisplist(): Unknown memory area");
            break;
    }

    return sCurrentGdDl->number;
}

/* 24D1D4 -> 24D23C */
void gd_enddlsplist(void) {
    gd_gl33_flush_batch();
}

/* 24D23C -> 24D39C; orig name: func_8019EA6C */
s32 gd_enddlsplist_parent(void) {
    gd_gl33_flush_batch();
    return 0;
}

/* 24D39C -> 24D3D8 */
void Unknown8019EBCC(s32 num, uintptr_t gfxptr) {
    sGdDLArray[num]->gfx = (Gfx *) (GD_LOWER_24(gfxptr) + D_801BAF28);
}

/* 24D3D8 -> 24D458; orig name: func_8019EC08 */
u32 new_gddl_from(Gfx *dl, UNUSED s32 arg1) {
    struct GdDisplayList *gddl;

    gddl = new_gd_dl(0, 0, 0, 0, 0, 0);
    gddl->gfx = (Gfx *) (GD_LOWER_24((uintptr_t) dl) + D_801BAF28);
    return gddl->number;
}

/* 24D458 -> 24D4C4 */
u32 Unknown8019EC88(Gfx *dl, UNUSED s32 arg1) {
    struct GdDisplayList *gddl;

    gddl = new_gd_dl(0, 0, 0, 0, 0, 0);
    gddl->gfx = dl;
    return gddl->number;
}

/* 24D4C4 -> 24D63C; orig name: func_8019ECF4 */
void mat4_to_mtx(Mat4f *src, Mtx *dst) {
    memcpy(dst->m, *src, sizeof(Mtx));
}

/* 24D63C -> 24D6E4; orig name: func_8019EE6C */
void add_mat4_to_dl(Mat4f *mtx) {
    if (!sGdEmitActive) return;
    gd_gl33_flush_batch();
    if (sMtxParamType == G_MTX_MODELVIEW) {
        gd_gl33_mat4_mul(sGdModelMtxStack[sGdModelSP], *mtx, sGdModelMtxStack[sGdModelSP]);
    } else {
        gd_gl33_mat4_mul(sGdProjMtx, *mtx, sGdProjMtx);
    }
}

/* 24D6E4 -> 24D790; orig name: func_8019EF14 */
void add_mat4_load_to_dl(Mat4f *mtx) {
    if (!sGdEmitActive) return;
    gd_gl33_flush_batch();
    if (sMtxParamType == G_MTX_MODELVIEW) {
        memcpy(sGdModelMtxStack[sGdModelSP], *mtx, sizeof(float) * 16);
    } else {
        memcpy(sGdProjMtx, *mtx, sizeof(float) * 16);
    }
}

/* 24D790 -> 24D7FC */
void idn_mtx_load_gddl(void) {
    if (!sGdEmitActive) return;
    gd_gl33_flush_batch();
    if (sMtxParamType == G_MTX_MODELVIEW) {
        gd_gl33_mat4_ident(sGdModelMtxStack[sGdModelSP]);
    } else {
        gd_gl33_mat4_ident(sGdProjMtx);
    }
}

/* 24D7FC -> 24D868; orig name: func_8019F02C */
void idn_mtx_push_gddl(void) {
    if (!sGdEmitActive) return;
    gd_gl33_flush_batch();
    if (sMtxParamType == G_MTX_MODELVIEW && sGdModelSP + 1 < 32) {
        memcpy(sGdModelMtxStack[sGdModelSP + 1], sGdModelMtxStack[sGdModelSP], sizeof(float) * 16);
        sGdModelSP++;
    }
}

/* 24D868 -> 24D8B4; orig name: func_8019F098 */
void pop_mtx_gddl(void) {
    if (!sGdEmitActive) return;
    gd_gl33_flush_batch();
    if (sMtxParamType == G_MTX_MODELVIEW && sGdModelSP > 0) {
        sGdModelSP--;
    }
}

/* 24D8B4 -> 24D96C; orig name: func_8019F0E4 */
void translate_mtx_gddl(f32 x, f32 y, f32 z) {
    if (!sGdEmitActive) return;
    gd_gl33_flush_batch();
    float m[4][4];
    gd_gl33_mat4_ident(m);
    m[3][0] = x; m[3][1] = y; m[3][2] = z;
    if (sMtxParamType == G_MTX_MODELVIEW) {
        gd_gl33_mat4_mul(sGdModelMtxStack[sGdModelSP], m, sGdModelMtxStack[sGdModelSP]);
    } else {
        gd_gl33_mat4_mul(sGdViewMtx, m, sGdViewMtx);
        rq_push_camera_layered(sGdViewMtx, sGdProjMtx, sGdRenderLayer);
    }
}

/* 24D96C -> 24DA28; orig name: func_8019F19C */
void translate_load_mtx_gddl(f32 x, f32 y, f32 z) {
    if (!sGdEmitActive) return;
    gd_gl33_flush_batch();
    float m[4][4];
    gd_gl33_mat4_ident(m);
    m[3][0] = x; m[3][1] = y; m[3][2] = z;
    if (sMtxParamType == G_MTX_MODELVIEW) {
        memcpy(sGdModelMtxStack[sGdModelSP], m, sizeof(float) * 16);
    } else {
        memcpy(sGdViewMtx, m, sizeof(float) * 16);
        rq_push_camera_layered(sGdViewMtx, sGdProjMtx, sGdRenderLayer);
    }
}

/* 24DA28 -> 24DA94 */
void func_8019F258(f32 x, f32 y, f32 z) {
    Mat4f mtx;          // 28
    struct GdVec3f vec; // 1c

    vec.x = x;
    vec.y = y;
    vec.z = z;
    gd_set_identity_mat4(&mtx);
    gd_scale_mat4f_by_vec3f(&mtx, &vec);
    add_mat4_to_dl(&mtx);
}

/* 24DA94 -> 24DAE8 */
void func_8019F2C4(f32 arg0, s8 arg1) {
    Mat4f mtx; // 18

    gd_set_identity_mat4(&mtx);
    gd_absrot_mat4(&mtx, arg1 - 120, -arg0);
    add_mat4_to_dl(&mtx);
}

/* 24DAE8 -> 24E1A8 */
void func_8019F318(struct ObjCamera *cam, f32 arg1, f32 arg2, f32 arg3, f32 arg4, f32 arg5, f32 arg6, f32 arg7) {
    arg7 *= RAD_PER_DEG;

    gd_mat4f_lookat(&cam->unkE8, arg1, arg2, arg3, arg4, arg5, arg6, gd_sin_d(arg7), gd_cos_d(arg7),
                  0.0f);
    if (sGdEmitActive) {
        gd_gl33_flush_batch();
        memcpy(sGdViewMtx, cam->unkE8, sizeof(float) * 16);
        rq_push_camera_layered(sGdViewMtx, sGdProjMtx, sGdRenderLayer);
        sGdLightsDirty = true;
    }
}

/* 24E1A8 -> 24E230; orig name: func_8019F9D8 */
void check_tri_display(s32 vtxcount) {
    if (vtxcount != 3) {
        fatal_printf("cant display no tris\n");
    }
    if (sGdEmitActive && sGdBatchCount + 3 > 512) {
        gd_gl33_flush_batch();
    }
}

/* 24E230 -> 24E6C0; orig name: func_8019FA60 */
Vtx *make_vtx_if_new(f32 x, f32 y, f32 z, f32 alpha) {
    if (!sGdEmitActive || sGdBatchCount >= 512) {
        return NULL;
    }
    RenderVertex *rv = &sGdBatchVerts[sGdBatchCount++];
    rv->pos[0] = x;
    rv->pos[1] = y;
    rv->pos[2] = z;
    rv->uv[0] = sGdTCFloat[0];
    rv->uv[1] = sGdTCFloat[1];
    rv->color_or_normal[0] = sGdNormFloat[0];
    rv->color_or_normal[1] = sGdNormFloat[1];
    rv->color_or_normal[2] = sGdNormFloat[2];
    rv->color_or_normal[3] = alpha;
    return NULL;
}

/* 24E6C0 -> 24E724 */
void func_8019FEF0(void) {
}

/* 24E724 -> 24E808; orig name: func_8019FF54 */
void add_tri_to_dl(f32 x1, f32 y1, f32 z1, f32 x2, f32 y2, f32 z2, f32 x3, f32 y3, f32 z3) {
    check_tri_display(3);
    make_vtx_if_new(x1, y1, z1, 1.0f);
    make_vtx_if_new(x2, y2, z2, 1.0f);
    make_vtx_if_new(x3, y3, z3, 1.0f);
    gd_gl33_flush_batch();
}

/* 24E808 -> 24E840 */
void func_801A0038(void) {
}

/* 24E840 -> 24E9BC */
void func_801A0070(void) {
    gd_gl33_flush_batch();
}

/* 24E9BC -> 24EA2C */
void func_801A01EC(void) {
}

/* 24EA2C -> 24EA88 */
void func_801A025C(void) {
    gGdFrameBuf ^= 1;
}

/* 24EA88 -> 24EAF4 */
void func_801A02B8(f32 arg0) {
    D_801BB184 = arg0 * 255.0f;
    func_801A1A00();
}

/* 24EAF4 -> 24EB0C */
// light id?
void set_light_id(s32 index) {
    sLightId = index;
}

/* 24EB0C -> 24EB24; orig name: func_801A033C */
void set_light_num(s32 n) {
    sNumLights = n;
}

/* 24EB24 -> 24EC18 */
s32 create_mtl_gddl(UNUSED s32 mtlType) {
    s32 dlnum;            // 24
    struct GdColour blue; // 18

    blue.r = 0.0f;
    blue.g = 0.0f;
    blue.b = 1.0f;
    dlnum = gd_startdisplist(7);
    func_801A086C(dlnum, &blue, GD_MTL_TEX_OFF);
    gd_enddlsplist_parent();
    sCurrentGdDl->totalVtx = sCurrentGdDl->curVtxIdx;
    sCurrentGdDl->totalMtx = sCurrentGdDl->curMtxIdx;
    sCurrentGdDl->totalLights = sCurrentGdDl->curLightIdx;
    sCurrentGdDl->totalGfx = sCurrentGdDl->curGfxIdx;
    sCurrentGdDl->totalVp = sCurrentGdDl->curVpIdx;
    return dlnum;
}

/* 24EC18 -> 24EC48; orig name: func_801A0448 */
void branch_to_gddl(s32 dlNum) {
    branch_cur_dl_to_num(dlNum);
}

/* 24EC48 -> 24F03C */
// phong shading function?
void func_801A0478(s32 idx, // material GdDl number; offsets into hilite array
                   struct ObjCamera *cam, UNUSED struct GdVec3f *arg2, UNUSED struct GdVec3f *arg3,
                   struct GdVec3f *arg4,   // vector to light source?
                   struct GdColour *colour // light color
) {
    UNUSED struct ObjCamera *unused_cam = cam;
    if (idx > 0 && idx < MAX_GD_DLS) {
        s32 r = (s32)(colour->r * 255.0f);
        s32 g = (s32)(colour->g * 255.0f);
        s32 b = (s32)(colour->b * 255.0f);
        sGdGL33Mtls[idx].prim_col[0] = (uint8_t)gd_clamp_s32(r, 0, 255);
        sGdGL33Mtls[idx].prim_col[1] = (uint8_t)gd_clamp_s32(g, 0, 255);
        sGdGL33Mtls[idx].prim_col[2] = (uint8_t)gd_clamp_s32(b, 0, 255);
        sGdGL33Mtls[idx].prim_col[3] = 255;
        if (arg4 != NULL) {
            sGdGL33Mtls[idx].hilite_dir[0] = arg4->x;
            sGdGL33Mtls[idx].hilite_dir[1] = arg4->y;
            sGdGL33Mtls[idx].hilite_dir[2] = arg4->z;
        }
    }
}

/* 24F03C -> 24FDB8 */
s32 func_801A086C(s32 id, struct GdColour *colour, s32 material) {
    s32 i;
    s32 numLights = sNumLights;
    RenderLights rl;
    memset(&rl, 0, sizeof(rl));
    bool is_shine = false;
    bool is_stub = false;
    bool default_lights = false;

    switch (material) {
        case GD_MTL_TEX_OFF:
            numLights = NUMLIGHTS_2;
            break;
        case GD_MTL_STUB_DL:
            is_stub = true;
            break;
        case GD_MTL_SHINE_DL:
            is_shine = true;
            break;
        case GD_MTL_BREAK:
            break;
        default:
            default_lights = true;
            rl.num_lights = 1;
            rl.ambient[0] = gd_clamp_s32((s32)(colour->r * 255.0f), 0, 255) / 255.0f;
            rl.ambient[1] = gd_clamp_s32((s32)(colour->g * 255.0f), 0, 255) / 255.0f;
            rl.ambient[2] = gd_clamp_s32((s32)(colour->b * 255.0f), 0, 255) / 255.0f;
            break;
    }

    if (!default_lights) {
        if (numLights > 2) numLights = 2;
        if (numLights < 0) numLights = 0;
        rl.num_lights = (uint8_t)numLights;
        rl.ambient[0] = gd_clamp_s32((s32)(colour->r * sAmbScaleColour.r * 255.0f), 0, 255) / 255.0f;
        rl.ambient[1] = gd_clamp_s32((s32)(colour->g * sAmbScaleColour.g * 255.0f), 0, 255) / 255.0f;
        rl.ambient[2] = gd_clamp_s32((s32)(colour->b * sAmbScaleColour.b * 255.0f), 0, 255) / 255.0f;
        for (i = 0; i < numLights; i++) {
            rl.cols[i][0] = gd_clamp_s32((s32)(colour->r * sLightScaleColours[i].r * 255.0f), 0, 255) / 255.0f;
            rl.cols[i][1] = gd_clamp_s32((s32)(colour->g * sLightScaleColours[i].g * 255.0f), 0, 255) / 255.0f;
            rl.cols[i][2] = gd_clamp_s32((s32)(colour->b * sLightScaleColours[i].b * 255.0f), 0, 255) / 255.0f;
            float dx = (float)gd_clamp_s32((s32)sLightDirections[i].x, -127, 127);
            float dy = (float)gd_clamp_s32((s32)sLightDirections[i].y, -127, 127);
            float dz = (float)gd_clamp_s32((s32)sLightDirections[i].z, -127, 127);
            float len = sqrtf(dx * dx + dy * dy + dz * dz);
            if (len > 0.0f) {
                rl.dirs[i][0] = dx / len;
                rl.dirs[i][1] = dy / len;
                rl.dirs[i][2] = dz / len;
            }
        }
    }

    if (id > 0 && id < MAX_GD_DLS) {
        sGdGL33Mtls[id].kind = GD_GL33_KIND_MATERIAL;
        sGdGL33Mtls[id].is_shine = is_shine;
        sGdGL33Mtls[id].is_stub = is_stub;
        sGdGL33Mtls[id].lights = rl;
    } else if (sGdEmitActive) {
        gd_gl33_flush_batch();
        sGdActiveLights = rl;
        sGdLightsDirty = true;
        sGdShineActive = is_shine;
    }
    return 0;
}

/* 24FDB8 -> 24FE94; orig name: func_801A15E8; only from faces? */
void set_Vtx_norm_buf_1(struct GdVec3f *norm) {
    sGdNormFloat[0] = norm->x;
    sGdNormFloat[1] = norm->y;
    sGdNormFloat[2] = norm->z;
}

/* 24FE94 -> 24FF80; orig name: func_801A16C4; only from verts? */
void set_Vtx_norm_buf_2(struct GdVec3f *norm) {
    sGdNormFloat[0] = norm->x;
    sGdNormFloat[1] = norm->y;
    sGdNormFloat[2] = norm->z;
}

/* 24FF80 -> 24FFDC; orig name: func_801A17B0 */
void set_gd_mtx_parameters(s32 params) {
    switch (params) {
        case G_MTX_PROJECTION | G_MTX_MUL | G_MTX_PUSH:
            sMtxParamType = G_MTX_PROJECTION;
            break;
        case G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_PUSH:
            sMtxParamType = G_MTX_MODELVIEW;
            break;
    }
}

/* 24FFDC -> 2501D0 */
void func_801A180C(void) {
}

/* 2501D0 -> 250300 */
void func_801A1A00(void) {
}


/* 250AE0 -> 250B30; orig name: func_801A2310 */
void gd_set_one_cycle(void) {
}

/* 250B30 -> 250B44 */
void Unknown801A2360(void) {
    UNUSED u32 pad[4];
}

/* 250B44 -> 250B58 */
void gddl_is_loading_stub_dl(UNUSED s32 dlLoad) {
}

/* 250B58 -> 250C18 */
void gddl_is_loading_shine_dl(s32 dlLoad) {
    gd_gl33_flush_batch();
    sGdShineActive = (dlLoad != 0);
}

/* 250C18 -> 251014; orig name: func_801A2448 */
void start_view_dl(struct ObjView *view) {
    f32 ulx; // 3c
    f32 uly; // 38
    f32 lrx; // 34
    f32 lry; // 30

    if (view->upperLeft.x < view->parent->upperLeft.x) {
        ulx = view->parent->upperLeft.x;
    } else {
        ulx = view->upperLeft.x;
    }

    if (view->upperLeft.x + view->lowerRight.x
        > view->parent->upperLeft.x + view->parent->lowerRight.x) {
        lrx = view->parent->upperLeft.x + view->parent->lowerRight.x;
    } else {
        lrx = view->upperLeft.x + view->lowerRight.x;
    }

    if (view->upperLeft.y < view->parent->upperLeft.y) {
        uly = view->parent->upperLeft.y;
    } else {
        uly = view->upperLeft.y;
    }

    if (view->upperLeft.y + view->lowerRight.y
        > view->parent->upperLeft.y + view->parent->lowerRight.y) {
        lry = view->parent->upperLeft.y + view->parent->lowerRight.y;
    } else {
        lry = view->upperLeft.y + view->lowerRight.y;
    }

    if (ulx >= lrx) {
        ulx = lrx - 1.0f;
    }
    if (uly >= lry) {
        uly = lry - 1.0f;
    }

    // gDPSetScissor(next_gfx(), G_SC_NON_INTERLACE, ulx, uly, lrx, lry); // N64 only
    gd_gl33_flush_batch();
    sGdGeomMode = G_LIGHTING | G_CULL_BACK | G_SHADING_SMOOTH | G_SHADE;
    if (view->flags & VIEW_ALLOC_ZBUF) {
        sGdGeomMode |= G_ZBUFFER;
    }
    sGdShineActive = false;
}

/* 251014 -> 251A1C; orig name: func_801A2844 */
void parse_p1_controller(void) {
    u32 i;                    // 3c
    struct GdControl *gdctrl; // 38
    OSContPad *p1cont;        // 34
    OSContPad *p1contPrev;    // 30
    u8 *gdCtrlBytes;          // 2C
    u8 *prevGdCtrlBytes;      // 28
    f32 aspect = GFX_DIMENSIONS_ASPECT_RATIO;
    aspect *= 0.75;
	
    gdctrl = &gGdCtrl;
    gdCtrlBytes = (u8 *) gdctrl;
    prevGdCtrlBytes = (u8 *) gdctrl->prevFrame;

    for (i = 0; i < sizeof(struct GdControl); i++) {
        *prevGdCtrlBytes++ = *gdCtrlBytes++;
    }

    gdctrl->unk50 = gdctrl->unk4C = gdctrl->dup = gdctrl->ddown = 0;

    p1cont = &sGdContPads[0];
    p1contPrev = &sPrevFrameCont[0];
    // stick values
    gdctrl->stickXf = (f32) p1cont->stick_x;
    gdctrl->stickYf = (f32) p1cont->stick_y;
    gdctrl->stickDeltaX = gdctrl->stickX;
    gdctrl->stickDeltaY = gdctrl->stickY;
    gdctrl->stickX = (s32) p1cont->stick_x;
    gdctrl->stickY = (s32) p1cont->stick_y;
    gdctrl->stickDeltaX -= gdctrl->stickX;
    gdctrl->stickDeltaY -= gdctrl->stickY;
    // button values (as bools)
    gdctrl->trgL = (p1cont->button & L_TRIG) > 0u;
    gdctrl->trgR = (p1cont->button & R_TRIG) > 0u;
    gdctrl->btnA = (p1cont->button & A_BUTTON) > 0u;
    gdctrl->btnB = (p1cont->button & B_BUTTON) > 0u;
    gdctrl->cleft = (p1cont->button & L_CBUTTONS) > 0u;
    gdctrl->cright = (p1cont->button & R_CBUTTONS) > 0u;
    gdctrl->cup = (p1cont->button & U_CBUTTONS) > 0u;
    gdctrl->cdown = (p1cont->button & D_CBUTTONS) > 0u;
    // but not these buttons??
    gdctrl->dleft = p1cont->button & L_JPAD;
    gdctrl->dright = p1cont->button & R_JPAD;
    gdctrl->dup = p1cont->button & U_JPAD;
    gdctrl->ddown = p1cont->button & D_JPAD;

    if (gdctrl->btnA && !gdctrl->btnApressed) {
        gdctrl->btnAnewPress = TRUE;
    } else {
        gdctrl->btnAnewPress = FALSE;
    }
    // toggle if A is pressed? or is this just some seed for an rng?
    gdctrl->btnApressed = gdctrl->btnA;
    gdctrl->unkD8b20 = gdctrl->unkD8b40 = FALSE;
    gdctrl->AbtnPressWait = FALSE;

    if (gdctrl->btnAnewPress) {
        gdctrl->csrXatApress = gdctrl->csrX;
        gdctrl->csrYatApress = gdctrl->csrY;

        if (gdctrl->frameCount - gdctrl->frameAbtnPressed < 10) {
            gdctrl->AbtnPressWait = TRUE;
        }
    }

    if (gdctrl->btnApressed) {
        gdctrl->frameAbtnPressed = gdctrl->frameCount;
    }
    gdctrl->frameCount++;

    if (p1cont->button & START_BUTTON && !(p1contPrev->button & START_BUTTON)) {
        gdctrl->newStartPress ^= 1;
    }

    if (p1cont->button & Z_TRIG && !(p1contPrev->button & Z_TRIG)) {
        sNewZPresses++;
    }

    if (sNewZPresses > D_801A86F0) {
        sNewZPresses = 0;
    } else if (sNewZPresses < 0) {
        sNewZPresses = D_801A86F0;
    }

    if (sNewZPresses) {
        deactivate_timing();
    } else {
        activate_timing();
    }

    for (i = 0; ((s32) i) < D_801A86F0; i++) {
        D_801BD7A0[i]->flags &= ~VIEW_UPDATE;
    }

    if (sNewZPresses) {
        D_801BD7A0[sNewZPresses - 1]->flags |= VIEW_UPDATE;
    }
    // deadzone checks?
    if (ABS(gdctrl->stickX) >= 6) {
        gdctrl->csrX += gdctrl->stickX * 0.1; //? 0.1f
    }

    if (ABS(gdctrl->stickY) >= 6) {
        gdctrl->csrY -= gdctrl->stickY * 0.1; //? 0.1f
    }
    // border checks? is this for the cursor finger movement?
    if ((f32) gdctrl->csrX < (sScreenView2->parent->upperLeft.x + (16.0f/aspect))) {
        gdctrl->csrX = (s32)(sScreenView2->parent->upperLeft.x + (16.0f/aspect));
    }

    if ((f32) gdctrl->csrX
        > (sScreenView2->parent->upperLeft.x + sScreenView2->parent->lowerRight.x - (48.0/aspect))) {
        gdctrl->csrX =
            (s32)(sScreenView2->parent->upperLeft.x + sScreenView2->parent->lowerRight.x - (48.0/aspect));
    }

    if ((f32) gdctrl->csrY < (sScreenView2->parent->upperLeft.y + 16.0f)) {
        gdctrl->csrY = (s32)(sScreenView2->parent->upperLeft.y + 16.0f);
    }

    if ((f32) gdctrl->csrY
        > (sScreenView2->parent->upperLeft.y + sScreenView2->parent->lowerRight.y - 32.0f)) {
        gdctrl->csrY =
            (s32)(sScreenView2->parent->upperLeft.y + sScreenView2->parent->lowerRight.y - 32.0f);
    }

    for (i = 0; i < sizeof(OSContPad); i++) {
        ((u8 *) p1contPrev)[i] = ((u8 *) p1cont)[i];
    }
}

/* 251A1C -> 251AC4 */
void Unknown801A324C(f32 arg0) {
    return;

    if (D_801BD768.x * D_801A86CC.x + arg0 * 2.0f > 160.0) //? 160.0f
    {
        func_801A3370(D_801BD758.x - D_801BD768.x, -20.0f, 0.0f);
        D_801BD768.x = D_801BD758.x;
    }
}

/* 251AC4 -> 251AF4 */
void Unknown801A32F4(s32 arg0) {
    D_801BD774 = GD_LOWER_24(arg0) + D_801BAF28;
}

/* 251AF4 -> 251B40 */
void func_801A3324(f32 x, f32 y, f32 z) {
    D_801BD768.x = x;
    D_801BD768.y = y;
    D_801BD768.z = z;
    D_801BD758.x = x;
    D_801BD758.y = y;
    D_801BD758.z = z;
}

/* 251B40 -> 251BC8 */
void func_801A3370(f32 x, f32 y, f32 z) {
    translate_mtx_gddl(x, y, z);
    D_801BD768.x += x;
    D_801BD768.y += y;
    D_801BD768.z += z;
}

/* 251BC8 -> 251C4C */
void Unknown801A33F8(f32 x, f32 y, f32 z) {
    translate_mtx_gddl(x - D_801BD768.x, y - D_801BD768.y, z - D_801BD768.z);

    D_801BD768.x = x;
    D_801BD768.y = y;
    D_801BD768.z = z;
}

/* 251C4C -> 251CB0 */
void Unknown801A347C(f32 x, f32 y, f32 z) {
    D_801A86CC.x = x;
    D_801A86CC.y = y;
    D_801A86CC.z = z;
    func_8019F258(x, y, z);
}

/* 251CB0 -> 251D44; orig name: func_801A34E0 */
void border_active_view(void) {
    if (sActiveView->flags & VIEW_BORDERED) {
        gd_set_fill(gd_get_colour(1));
        gd_draw_border_rect(0.0f, 0.0f, (sActiveView->lowerRight.x - 1.0f),
                            (sActiveView->lowerRight.y - 1.0f));
    }
}

/* 251D44 -> 251DAC */
void gd_shading(s32 model) {
    switch (model) {
        case 9:
            break;
        case 10:
            break;
        default:
            fatal_printf("gd_shading(): Unknown shading model");
    }
}

/* 251DAC -> 251E18 */
s32 gd_getproperty(s32 prop, UNUSED void *arg1) {
    s32 got = FALSE;

    switch (prop) {
        case 3:
            got = TRUE;
            break;
        default:
            fatal_printf("gd_getproperty(): Unkown property");
    }

    return got;
}

/* 251E18 -> 2522B0 */
void gd_setproperty(enum GdProperty prop, f32 f1, f32 f2, f32 f3) {
    UNUSED f32 sp3C = 1.0f;
    s32 parm; // 38

    switch (prop) {
        case GD_PROP_LIGHTING:
            parm = (s32) f1;
            gd_gl33_flush_batch();
            if (parm == 1) {
                sGdGeomMode |= G_LIGHTING;
            } else if (parm == 0) {
                sGdGeomMode &= ~G_LIGHTING;
            }
            break;
        case GD_PROP_AMB_COLOUR:
            sAmbScaleColour.r = f1;
            sAmbScaleColour.g = f2;
            sAmbScaleColour.b = f3;
            break;
        case GD_PROP_LIGHT_DIR:
            sLightDirections[sLightId].x = (s32)(f1 * 120.f);
            sLightDirections[sLightId].y = (s32)(f2 * 120.f);
            sLightDirections[sLightId].z = (s32)(f3 * 120.f);
            break;
        case GD_PROP_DIFUSE_COLOUR:
            sLightScaleColours[sLightId].r = f1;
            sLightScaleColours[sLightId].g = f2;
            sLightScaleColours[sLightId].b = f3;
            break;
        case GD_PROP_CULLING:
            parm = (s32) f1;
            gd_gl33_flush_batch();
            if (parm == 1) {
                sGdGeomMode |= G_CULL_BACK;
            } else if (parm == 0) {
                sGdGeomMode &= ~G_CULL_BACK;
            }
            break;
        case GD_PROP_OVERLAY:
            parm = (s32) f1;
            switch (parm) {
                case 1:
                    break;
                case 0:
                    break;
                default:
                    fatal_printf("Bad GD_OVERLAY parm");
            }
            break;
        case GD_PROP_ZBUF_FN:
            parm = (s32) f1;
            switch (parm) {
                case 23:
                    break;
                case 24:
                    break;
                case 25:
                    break;
                default:
                    fatal_printf("Bad zbuf function");
            }
            //? no break?
        case GD_PROP_STUB17:
            break;
        case GD_PROP_STUB18:
            break;
        case GD_PROP_STUB19:
            break;
        case GD_PROP_STUB20:
            break;
        case GD_PROP_STUB21:
            break;
        default:
            fatal_printf("gd_setproperty(): Unkown property");
    }
}

/* 2522B0 -> 2522C0 */
void stub_801A3AE0(void) {
}

/* 2522C0 -> 25245C */
void gd_create_ortho_matrix(f32 l, f32 r, f32 b, f32 t, f32 n, f32 f) {
    if (sGdEmitActive) {
        gd_gl33_flush_batch();
        gd_gl33_ortho(sGdProjMtx, l, r, b, t, n, f);
        gd_gl33_mat4_ident(sGdViewMtx);
        sGdModelSP = 0;
        gd_gl33_mat4_ident(sGdModelMtxStack[0]);
        rq_push_camera_layered(sGdViewMtx, sGdProjMtx, sGdRenderLayer);
    }
    func_801A3324(0.0f, 0.0f, 0.0f);
}

/* 25245C -> 25262C */
extern void mtxf_perspective(float mtx[4][4], float fovy, float aspect, float near, float far);

void gd_create_perspective_matrix(f32 fovy, f32 aspect, f32 near, f32 far) {
    sGdPerspTimer += 0.1;
    if (sGdEmitActive) {
        gd_gl33_flush_batch();
        mtxf_perspective(sGdProjMtx, fovy, aspect, near, far);
        gd_gl33_mat4_ident(sGdViewMtx);
        sGdModelSP = 0;
        gd_gl33_mat4_ident(sGdModelMtxStack[0]);
        rq_push_camera_layered(sGdViewMtx, sGdProjMtx, sGdRenderLayer);
    }
    func_801A3324(0.0f, 0.0f, 0.0f);
}

/* 25262C -> 252AF8 */
s32 setup_view_buffers(const char *name, struct ObjView *view, UNUSED s32 ulx, UNUSED s32 uly,
                       UNUSED s32 lrx, UNUSED s32 lry) {
    char buf[0x100]; // 18; memtracker name buffer

    if (view->flags & (VIEW_Z_BUF | VIEW_COLOUR_BUF) && !(view->flags & VIEW_UNK_1000)) {
        if (view->flags & VIEW_COLOUR_BUF) {
            sprintf(buf, "%s CBuf", name);
            start_memtracker(buf);
            view->colourBufs[0] =
                gd_malloc((u32)(2.0f * view->lowerRight.x * view->lowerRight.y + 64.0f), 0x20);

            if (view->flags & VIEW_2_COL_BUF) {
                view->colourBufs[1] =
                    gd_malloc((u32)(2.0f * view->lowerRight.x * view->lowerRight.y + 64.0f), 0x20);
            } else {
                view->colourBufs[1] = view->colourBufs[0];
            }

            view->colourBufs[0] = (void *) ALIGN((uintptr_t) view->colourBufs[0], 64);
            view->colourBufs[1] = (void *) ALIGN((uintptr_t) view->colourBufs[1], 64);
            stop_memtracker(buf);

            if (view->colourBufs[0] == NULL || view->colourBufs[1] == NULL) {
                fatal_printf("Not enough DRAM for colour buffers\n");
            }
            view->parent = view;
        } else {
            view->parent = sScreenView2;
        }

        if (view->flags & VIEW_Z_BUF) {
            sprintf(buf, "%s ZBuf", name);
            start_memtracker(buf);
            if (view->flags & VIEW_ALLOC_ZBUF) {
                view->zbuf =
                    gd_malloc((u32)(2.0f * view->lowerRight.x * view->lowerRight.y + 64.0f), 0x40);
                if (view->zbuf == NULL) {
                    fatal_printf("Not enough DRAM for Z buffer\n");
                }
                view->zbuf = (void *) ALIGN((uintptr_t) view->zbuf, 64);
            }
            stop_memtracker(buf);
        } else {
            view->zbuf = sScreenView2->zbuf;
        }
    } else {
        view->parent = sScreenView2;
    }

    view->gdDlNum = 0;
    view->unk74 = 0;

    if (view->flags & VIEW_DEFAULT_PARENT) {
        view->parent = D_801A86E0;
    }

//! @bug No actual return, but the return value is used.
//!      There is no obvious value to return. Since the function
//!      doesn't use four of its parameters, this function may have
//!      had a fair amount of its code commented out. In game, the
//!      returned value is always 0, so the fix returns that value
#ifdef AVOID_UB
    return 0;
#endif
}

/* 252AF8 -> 252BAC; orig name: _InitControllers */
void gd_init_controllers(void) {
    OSContPad *p1cont = &sPrevFrameCont[0]; // 1c
    u32 i;                                  // 18

    osContInit(&D_801BE830, &D_801BAEA0, D_801BAE60);
    osContStartReadData(&D_801BE830);

    for (i = 0; i < sizeof(OSContPad); i++) {
        ((u8 *) p1cont)[i] = 0;
    }
}

/* 252BAC -> 252BC0 */
void func_801A43DC(UNUSED struct GdObj *obj) {
}

/* 252BC0 -> 252BE0 */
void *func_801A43F0(UNUSED const char *menufmt, ...) {
    //! @bug no return; function was stubbed
}

/* 252BE0 -> 252BF0 */
void func_801A4410(UNUSED void *arg0) {
}

/* 252BF0 -> 252C08 */
void func_801A4424(UNUSED void *arg0) {
}

/* 252C08 -> 252C70 */
void func_801A4438(f32 x, f32 y, f32 z) {
    D_801BB0E8.x = x - (sActiveView->lowerRight.x / 2.0f);
    D_801BB0E8.y = (sActiveView->lowerRight.y / 2.0f) - y;
    D_801BB0E8.z = z;
}

/* 252C70 -> 252DB4 */
s32 gd_gentexture(void *texture, s32 fmt, s32 size, UNUSED u32 arg3, UNUSED u32 arg4) {
    UNUSED s32 sp2C;
    UNUSED s32 sp28 = 1;
    s32 dl; // 24

    switch (fmt) {
        case 29:
            fmt = 0;
            break;
        case 31:
            fmt = 3;
            break;
        default:
            fatal_printf("gd_gentexture(): bad format");
    }

    switch (size) {
        case 33:
            size = 2;
            sp2C = 16;
            break;
        default:
            fatal_printf("gd_gentexture(): bad size");
    }

    D_801BB020[++D_801A86A0] = texture;
    dl = gd_startdisplist(7);

    if (dl == 0) {
        fatal_printf("Cant generate DL for texture");
    }
    gd_enddlsplist_parent();
    D_801BB060[D_801A86A0] = dl;

    return dl;
}

/* 252DB4 -> 252F88 */
void *Unknown801A45E4(const char *file, s32 fmt, s32 size, u32 arg3, u32 arg4) {
    struct GdFile *txFile; // 3c
    void *texture;         // 38
    u32 txSize;            // 34
    u32 i;                 // 30
    u16 *txHalf;           // 2C
    u8 buf[3];             // 28
    u8 alpha;              // 27
    s32 dl;                // 20

    txFile = gd_fopen(file, "r");
    if (txFile == NULL) {
        fatal_print("Cant load texture");
    }
    txSize = gd_get_file_size(txFile);
    texture = gd_malloc_perm(txSize / 3 * 2);
    if (texture == NULL) {
        fatal_printf("Cant allocate memory for texture");
    }
    txHalf = (u16 *) texture;
    for (i = 0; i < txSize / 3; i++) {
        gd_fread((s8 *) buf, 3, 1, txFile);
        alpha = 0xFF;
        *txHalf = ((buf[2] >> 3) << 11) | ((buf[1] >> 3) << 6) | ((buf[0] >> 3) << 1) | (alpha >> 7);
        txHalf++;
    }
    gd_printf("Loaded texture '%s' (%d bytes)\n", file, txSize);
    gd_fclose(txFile);
    dl = gd_gentexture(texture, fmt, size, arg3, arg4);
    gd_printf("Generated '%s' (%d) display list ok.\n", file, dl);

    return texture;
}

/* 252F88 -> 252FAC */
void Unknown801A47B8(struct ObjView *v) {
    if (v->flags & VIEW_SAVE_TO_GLOBAL) {
        D_801BE994 = v;
    }
}

void stub_801A47DC(void) {
}

/* 252FC4 -> 252FD8 */
void Unknown801A47F4(UNUSED u32 arg0) {
}

/* 252FD8 -> 253018 */
void func_801A4808(void) {
    while (D_801A8674 != 0) {
        ;
    }

    return;
}

/* 253018 -> 253084 */
void func_801A4848(s32 linkDl) {
    struct GdDisplayList *curDl;

    curDl = sCurrentGdDl;
    sCurrentGdDl = sMHeadMainDls[gGdFrameBuf];
    branch_cur_dl_to_num(linkDl);
    sCurrentGdDl = curDl;
}

/* 253084 -> 253094 */
void func_801A48B4(void) {
}

/* 253094 -> 2530A8 */
void func_801A48C4(UNUSED u32 arg0) {
}

/* 2530A8 -> 2530C0 */
void func_801A48D8(UNUSED char *s) {
    UNUSED u32 pad2;
    UNUSED char *save = s;
    UNUSED u8 pad[0x18];
}

/* 2530C0 -> 2530D8; orig name: func_801A48F0 */
void set_active_view(struct ObjView *v) {
    sActiveView = v;
}

void stub_801A4908(void) {
}

/* 2530E8 -> 2532D4 */
void func_801A4918(void) {
    f32 x;     // c
    f32 y;     // 8
    u32 ydiff; // 4

    if (sHandView == NULL || sMenuView == NULL) {
        return;
    }

    x = sHandView->upperLeft.x;
    y = sHandView->upperLeft.y;

    if (!(x > sMenuView->upperLeft.x && x < sMenuView->upperLeft.x + sMenuView->lowerRight.x
          && y > sMenuView->upperLeft.y && y < sMenuView->upperLeft.y + sMenuView->lowerRight.y)) {
        return;
    }
    ydiff = (y - sMenuView->upperLeft.y) / 25.0f;

    if (ydiff < sItemsInMenu) {
        sMenuGadgets[ydiff]->drawFlags |= OBJ_USE_ENV_COLOUR;
    }
}

/* 2532D4 -> 2533DC */
void Unknown801A4B04(void) {
    if (D_801A86AC != NULL) {
        D_801A86AC->prevScaledTotal = 20.0f;
    }
    if (D_801A86A4 != NULL) {
        D_801A86A4->prevScaledTotal = (f32)((sDLGenTime * 50.0f) + 20.0f);
    }
    if (D_801A86A8 != NULL) {
        D_801A86A8->prevScaledTotal = (f32)((sDLGenTime * 50.0f) + 20.0f);
    }
    sDLGenTime = get_scaled_timer_total("dlgen");
    sRCPTime = get_scaled_timer_total("rcp");
    sDynamicsTime = get_scaled_timer_total("dynamics");
}

/* 2533DC -> 253728; orig name: func_801A4C0C */
void update_cursor(void) {
    if (sHandView == NULL) {
        return;
    }

    if (gGdCtrl.frameCount - gGdCtrl.frameAbtnPressed < 300) {
        sHandView->flags |= VIEW_UPDATE;
        // by playing the sfx every frame, it will only play once as it
        // never leaves the "sfx played last frame" buffer
        gd_play_sfx(GD_SFX_HAND_APPEAR);
    } else {
        sHandView->flags &= ~VIEW_UPDATE;
        gd_play_sfx(GD_SFX_HAND_DISAPPEAR);
    }

    sHandView->upperLeft.x = (f32) gGdCtrl.csrX;
    sHandView->upperLeft.y = (f32) gGdCtrl.csrY;

    reset_dlnum_indices(sHandShape->gdDls[gGdFrameBuf]);

    if (gGdCtrl.btnApressed) {
        gd_put_sprite((u16 *) gd_texture_hand_closed, sHandView->upperLeft.x, sHandView->upperLeft.y, 32, 32);
    } else {
        gd_put_sprite((u16 *) gd_texture_hand_open, sHandView->upperLeft.x, sHandView->upperLeft.y, 32, 32);
    }
    gd_enddlsplist_parent();

    if (sHandView->upperLeft.x < sHandView->parent->upperLeft.x) {
        sHandView->upperLeft.x = sHandView->parent->upperLeft.x;
    }
    if (sHandView->upperLeft.x > (sHandView->parent->upperLeft.x + sHandView->parent->lowerRight.x)) {
        sHandView->upperLeft.x = sHandView->parent->upperLeft.x + sHandView->parent->lowerRight.x;
    }

    if (sHandView->upperLeft.y < sHandView->parent->upperLeft.y) {
        sHandView->upperLeft.y = sHandView->parent->upperLeft.y;
    }
    if (sHandView->upperLeft.y > (sHandView->parent->upperLeft.y + sHandView->parent->lowerRight.y)) {
        sHandView->upperLeft.y = sHandView->parent->upperLeft.y + sHandView->parent->lowerRight.y;
    }
}

/* 253728 -> 2538E0 */
void Unknown801A4F58(void) {
    register s16 *cbufOff; // a0
    register s16 *cbufOn;  // a1
    register u16 *zbuf;    // a2
    register s16 colour;   // a3
    register s16 r;        // t0
    register s16 g;        // t1
    register s16 b;        // t2
    register s32 i;        // t3

    cbufOff = sScreenView2->colourBufs[gGdFrameBuf ^ 1];
    cbufOn = sScreenView2->colourBufs[gGdFrameBuf];
    zbuf = sScreenView2->zbuf;

    for (i = 0; i < (320 * 240); i++) { // L801A4FCC
        colour = cbufOff[i];
        if (colour) {
            r = (s16)(colour >> 11 & 0x1F);
            g = (s16)(colour >> 6 & 0x1F);
            b = (s16)(colour >> 1 & 0x1F);
            if ((r -= 1) < 0) {
                r = 0;
            }
            if ((g -= 1) < 0) {
                g = 0;
            }
            if ((b -= 1) < 0) {
                b = 0;
            }

            colour = (s16)(r << 11 | g << 6 | b << 1);
            cbufOff[i] = colour;
            cbufOn[i] = colour;
        } else { // L801A50D8
            zbuf[i] = 0xFFFC;
        }
    }
}

/* 2538E0 -> 253938 */
void Proc801A5110(struct ObjView *view) {
    if (view->flags & VIEW_UPDATE) {
        apply_to_obj_types_in_group(OBJ_TYPE_NETS, (applyproc_t) convert_net_verts, view->components);
    }
}

/* 253938 -> 2539DC; orig name: func_801A5168 */
void update_view_and_dl(struct ObjView *view) {
    UNUSED u32 pad;
    s32 prevFlags; // 18

    prevFlags = view->flags;
    update_view(view);
    if (prevFlags & VIEW_UPDATE) {
        sCurrentGdDl = sMHeadMainDls[gGdFrameBuf];
        if (view->gdDlNum != 0) {
            func_801A4848(view->gdDlNum);
        }
    }
}

/* 2539DC -> 253B14 */
void func_801A520C(void) {
    UNUSED u32 pad[2];

    start_timer("1frame");
    start_timer("cpu");
    func_801A48B4();
    reset_cur_dl_indices();
    parse_p1_controller();
    setup_timers();
    start_timer("dlgen");
    apply_to_obj_types_in_group(OBJ_TYPE_VIEWS, (applyproc_t) update_view_and_dl, gGdViewsGroup);
    stop_timer("dlgen");
    restart_timer("netupd");
    if (!gGdCtrl.newStartPress) {
        apply_to_obj_types_in_group(OBJ_TYPE_VIEWS, (applyproc_t) Proc801A5110, gGdViewsGroup);
    }
    split_timer("netupd");
    split_timer("cpu");
    func_801A4808();
    restart_timer("cpu");
    func_801A025C();
    update_cursor();
    func_801A4918();
    stop_timer("1frame");
    sTracked1FrameTime = get_scaled_timer_total("1frame");
    split_timer("cpu");
    func_801A01EC();
}

/* 253B14 -> 253BC4 */
void Unknown801A5344(void) {
    if ((sActiveView = sScreenView2) == NULL) {
        return;
    }

    reset_cur_dl_indices();
    sScreenView2->gdDlNum = gd_startdisplist(8);
    start_view_dl(sScreenView2);
    gd_set_one_cycle();
    gd_enddlsplist_parent();
    func_801A4848(sScreenView2->gdDlNum);
    func_801A48B4();
    func_801A4808();
    sScreenView2->gdDlNum = 0;
}

/* 253BC8 -> 2540E0 */
void gd_init(void) {
    s32 i; // 34
    UNUSED u32 pad30;
    s8 *data; // 2c

    add_to_stacktrace("gd_init");
    i = (u32)(sMemBlockPoolSize - DOUBLE_SIZE_ON_64_BIT(0x3E800));
    data = gd_allocblock(i);
    gd_add_mem_to_heap(i, data, 0x10);
    D_801BB184 = (u16) 0xff;
    D_801A867C = 0;
    D_801A8680 = 0;
    D_801A86A0 = 0;
    gGdFrameBuf = 0;
    D_801A86BC = 1;
    sItemsInMenu = 0;
    D_801A86F0 = 0;
    sNewZPresses = 0;
    sGdDlCount = 0;
    D_801A8674 = 0;
    sLightId = 0;
    sAmbScaleColour.r = 0.0f;
    sAmbScaleColour.g = 0.0f;
    sAmbScaleColour.b = 0.0f;

    for (i = 0; i < ARRAY_COUNT(sLightScaleColours); i++) {
        sLightScaleColours[i].r = 1.0f;
        sLightScaleColours[i].g = 0.0f;
        sLightScaleColours[i].b = 0.0f;
        sLightDirections[i].x = 0;
        sLightDirections[i].y = 120;
        sLightDirections[i].z = 0;
    }

    sNumLights = NUMLIGHTS_2;
    gd_set_identity_mat4(&sInitIdnMat4);
    mat4_to_mtx(&sInitIdnMat4, &sIdnMtx);
    remove_all_memtrackers();
    null_obj_lists();
    start_memtracker("total");
    remove_all_timers();

    start_memtracker("Static DL");
    sStaticDl = new_gd_dl(0, 1900, 4000, 1, 300, 8);
    stop_memtracker("Static DL");

    start_memtracker("Dynamic DLs");
    sDynDlSet1[0] = new_gd_dl(1, 600, 10, 200, 10, 3);
    sDynDlSet1[1] = new_gd_dl(1, 600, 10, 200, 10, 3);
    stop_memtracker("Dynamic DLs");
    sMHeadMainDls[0] = new_gd_dl(1, 100, 0, 0, 0, 0);
    sMHeadMainDls[1] = new_gd_dl(1, 100, 0, 0, 0, 0);

    for (i = 0; i < ARRAY_COUNT(D_801BD7C8); i++) {
        D_801BD7C8[i][0] = create_child_gdl(1, sDynDlSet1[0]);
        D_801BD7C8[i][1] = create_child_gdl(1, sDynDlSet1[1]);
    }

    sScreenView2 =
        make_view("screenview2", (VIEW_2_COL_BUF | VIEW_UNK_1000 | VIEW_COLOUR_BUF | VIEW_Z_BUF), 0, 0,
                  0, 320, 240, NULL);
    sScreenView2->colour.r = 0.0f;
    sScreenView2->colour.g = 0.0f;
    sScreenView2->colour.b = 0.0f;
    sScreenView2->parent = sScreenView2;
    sScreenView2->flags &= ~VIEW_UPDATE;
    sActiveView = sScreenView2;

    data = (s8 *) &gGdCtrl;
    for (i = 0; (u32) i < sizeof(struct GdControl); i++) {
        *data++ = 0;
    }
    // 801A5868
    gGdCtrl.unk88 = 1.0f;
    gGdCtrl.unkA0 = -45.0f;
    gGdCtrl.unkAC = 45.0f;
    gGdCtrl.unk00 = 2;
    gGdCtrl.newStartPress = FALSE;
    gGdCtrl.prevFrame = &gGdCtrlPrev;
    gGdCtrl.csrX = 160;
    gGdCtrl.csrY = 120;
    gGdCtrl.frameAbtnPressed = -1000;
    D_801BB0AC = create_mtl_gddl(4);
    imout();
}

/* 2540E0 -> 254168 */
void Unknown801A5910(char *arg0, s32 len) {
    char buf[100]; // 4
    s32 i;         // 0

    for (i = 0; i < len; i++) {
        buf[i] = arg0[len - i - 1];
    }

    for (i = 0; i < len; i++) {
        arg0[i] = buf[i];
    }
}

/* 254168 -> 25417C */
void func_801A5998(UNUSED s8 *arg0) {
}

/* 25417C -> 254190 */
void func_801A59AC(UNUSED void *arg0) {
}

/* 254190 -> 2541A4 */
void func_801A59C0(UNUSED s8 *arg0) {
}

// I wonder why the following three functions are in this file,
// instead of in the drawing file, where they are used...
/* 2541A4 -> 2541D4; orig name: func_801A59D4 */
void init_pick_buf(s16 *buf, s32 len) {
    buf[0] = 0;
    buf[1] = 0;
    sPickBufLen = len;
    sPickBuf = buf;
    sPickBufPosition = 0;
}

/* 2541D4 -> 25421C; orig name: func_801A5A04 */
void store_in_pickbuf(s16 data) {
    sPickBuf[sPickBufPosition++] = data;
}

/* 25421C -> 254250; orig name: func_801A5A4C
** Divides by 3, since in the final game, only thing stored
** in the pick buf is a tupple of three halves: (datasize, objtype, objnumber)
** (datasize is always 2) */
s32 get_cur_pickbuf_offset(UNUSED s16 *arg0) {
    return sPickBufPosition / 3;
}

/* 254250 -> 254264 */
void Unknown801A5A80(UNUSED u32 arg0) {
}

/* 254264 -> 254278 */
void Unknown801A5A94(UNUSED u32 arg0) {
}

/* 254278 -> 254288 */
void stub_801A5AA8(void) {
}

/* 254288 -> 2542B0 */
void *Unknown801A5AB8(s32 texnum) {
    return D_801BB020[texnum];
}

/* 2542B0 -> 254328 */
void Unknown801A5AE0(s32 arg0) {
    D_801BB018 = arg0;
    if (D_801BB01C != D_801BB018) {
        branch_cur_dl_to_num(D_801BB060[arg0]);
        D_801BB01C = D_801BB018;
    }
}

/* 254328 -> 2543B8; orig name: func_801A5B58 */
void set_vtx_tc_buf(f32 tcS, f32 tcT) {
    sGdTCFloat[0] = tcS * 16.0f;
    sGdTCFloat[1] = tcT * 16.0f;
}

/* 2543B8 -> 2543F4 */
void func_801A5BE8(struct ObjView *view) {
    D_801BD7A0[D_801A86F0++] = view;
}

/* 2543F4 -> 254450; orig name: Unknown801A5C24 */
union ObjVarVal *cvrt_val_to_kb(union ObjVarVal *dst, union ObjVarVal src) {
    union ObjVarVal temp;

    temp.f = src.f / 1024.0; //? 1024.0f
    return (*dst = temp, dst);
}

/* 254450 -> 254560 */
void Unknown801A5C80(struct ObjGroup *parentGroup) {
    struct ObjLabel *label;      // 3c
    struct ObjGroup *debugGroup; // 38

    d_start_group("debugg");
    label = (struct ObjLabel *) d_makeobj(D_LABEL, 0);
    d_set_rel_pos(10.0f, 230.0f, 0.0f);
    d_set_parm_ptr(PARM_PTR_CHAR, gd_strdup("FT %2.2f"));
    d_add_valptr(AsDynId(0), 0, OBJ_VALUE_FLOAT, (uintptr_t) &sTracked1FrameTime);
    label->unk30 = 3;
    d_end_group("debugg");

    debugGroup = (struct ObjGroup *) d_use_obj("debugg");
    make_view("debugview", (VIEW_2_COL_BUF | VIEW_ALLOC_ZBUF | VIEW_1_CYCLE | VIEW_DRAW), 2, 0, 0, 320,
              240, debugGroup);

    if (parentGroup != NULL) {
        addto_group(parentGroup, &debugGroup->header);
    }
}

/* 254560 -> 2547C8 */
void Unknown801A5D90(struct ObjGroup *arg0) {
    struct ObjLabel *mtLabel;  // 254
    struct ObjGroup *labelgrp; // 250
    struct ObjView *memview;   // 24c
    s32 sp248;                 // memtracker id and/or i
    s32 sp244;                 // label y position?
    s32 sp240;                 // done checking all memtrakcers
    s32 sp23C;                 // memtracker label made?
    char mtStatsFmt[0x100];    // 13c
    char groupId[0x100];       // 3c
    struct MemTracker *mt;     // 38

    sp240 = FALSE;
    sp248 = -1;

    while (!sp240) {
        sprintf(groupId, "memg%d\n", sp248);
        d_start_group(AsDynId(groupId));
        sp244 = 20;
        sp23C = FALSE;

        for (;;) {
            sp248 += 1;
            mt = get_memtracker_by_id(sp248);

            if (mt->name != NULL) {
                sprintf(mtStatsFmt, "%s  %%6.2fk", mt->name);
                mtLabel = (struct ObjLabel *) d_makeobj(D_LABEL, AsDynId(0));
                d_set_rel_pos(10.0f, sp244, 0.0f);
                d_set_parm_ptr(PARM_PTR_CHAR, gd_strdup(mtStatsFmt));
                d_add_valptr(AsDynId(0), 0, 2, (uintptr_t) &mt->total);
                mtLabel->unk30 = 3;
                d_add_valproc(cvrt_val_to_kb);
                sp23C = TRUE;
                sp244 += 14;
                if (sp244 > 200) {
                    break;
                }
            }

            if (sp248 >= GD_NUM_MEM_TRACKERS) {
                sp240 = TRUE;
                break;
            }
        }

        d_end_group(AsDynId(groupId));
        labelgrp = (struct ObjGroup *) d_use_obj(AsDynId(groupId));

        if (sp23C) {
            memview = make_view("memview",
                                (VIEW_2_COL_BUF | VIEW_ALLOC_ZBUF | VIEW_UNK_2000 | VIEW_UNK_4000
                                 | VIEW_1_CYCLE | VIEW_DRAW),
                                2, 0, 10, 320, 200, labelgrp);
            memview->colour.r = 0.0f;
            memview->colour.g = 0.0f;
            memview->colour.b = 0.0f;
            addto_group(arg0, &labelgrp->header);
            memview->flags &= ~VIEW_UPDATE;
            func_801A5BE8(memview);
        }
    }
}

/* 2547C8 -> 254AC0 */
void Unknown801A5FF8(struct ObjGroup *arg0) {
    struct ObjView *menuview;      // 3c
    UNUSED struct ObjLabel *label; // 38
    struct ObjGroup *menugrp;      // 34
    UNUSED u32 pad2C[2];

    d_start_group("menug");
    sMenuGadgets[0] = d_makeobj(D_GADGET, "menu0");
    d_set_obj_draw_flag(OBJ_IS_GRABBALE);
    d_set_world_pos(5.0f, 0.0f, 0.0f);
    d_set_scale(100.0f, 20.0f, 0.0f);
    d_set_type(6);
    d_set_colour_num(2);
    label = (struct ObjLabel *) d_makeobj(D_LABEL, AsDynId(0));
    d_set_rel_pos(5.0f, 18.0f, 0.0f);
    d_set_parm_ptr(PARM_PTR_CHAR, "ITEM 1");
    d_add_valptr("menu0", 0x40000, 0, (uintptr_t) NULL);

    sMenuGadgets[1] = d_makeobj(D_GADGET, "menu1");
    d_set_obj_draw_flag(OBJ_IS_GRABBALE);
    d_set_world_pos(5.0f, 25.0f, 0.0f);
    d_set_scale(100.0f, 20.0f, 0.0f);
    d_set_type(6);
    d_set_colour_num(4);
    label = (struct ObjLabel *) d_makeobj(D_LABEL, AsDynId(0));
    d_set_rel_pos(5.0f, 18.0f, 0.0f);
    d_set_parm_ptr(PARM_PTR_CHAR, "ITEM 2");
    d_add_valptr("menu1", 0x40000, 0, (uintptr_t) NULL);

    sMenuGadgets[2] = d_makeobj(D_GADGET, "menu2");
    d_set_obj_draw_flag(OBJ_IS_GRABBALE);
    d_set_world_pos(5.0f, 50.0f, 0.0f);
    d_set_scale(100.0f, 20.0f, 0.0f);
    d_set_type(6);
    d_set_colour_num(3);
    label = (struct ObjLabel *) d_makeobj(D_LABEL, AsDynId(0));
    d_set_rel_pos(5.0f, 18.0f, 0.0f);
    d_set_parm_ptr(PARM_PTR_CHAR, "ITEM 3");
    d_add_valptr("menu2", 0x40000, 0, (uintptr_t) NULL);
    sItemsInMenu = 3;
    d_end_group("menug");

    menugrp = (struct ObjGroup *) d_use_obj("menug");
    menuview = make_view(
        "menuview", (VIEW_2_COL_BUF | VIEW_ALLOC_ZBUF | VIEW_BORDERED | VIEW_UNK_2000 | VIEW_UNK_4000),
        2, 100, 20, 110, 150, menugrp);
    menuview->colour.r = 0.0f;
    menuview->colour.g = 0.0f;
    menuview->colour.b = 0.0f;
    addto_group(arg0, &menugrp->header);
    sMenuView = menuview;
}

/* 254AC0 -> 254DFC; orig name: PutSprite */
// thanks to gamemasterplc again for fixing this
void gd_put_sprite(u16 *sprite, s32 x, s32 y, s32 wx, s32 wy) {
    // Must be game screen aspect ratio, not GFX window aspect ratio
    f32 aspect = ((float) SCREEN_WIDTH) / ((float) SCREEN_HEIGHT ) * 0.75;
    UNUSED s32 _wx = wx, _wy = wy;
    sGdCursorTex = sprite;
    sGdCursorX = (f32)x * aspect;
    sGdCursorY = (f32)y;
}

/* 254DFC -> 254F94; orig name: proc_dyn_list */
void gd_setup_cursor(struct ObjGroup *parentgrp) {
    struct ObjView *mouseview; // 34
    struct ObjGroup *mousegrp; // 30
    UNUSED struct ObjNet *net; // 2c

    sHandShape = make_shape(0, "mouse");
    sHandShape->gdDls[0] = gd_startdisplist(7);
    gd_put_sprite((u16 *) gd_texture_hand_open, 100, 100, 32, 32);
    gd_enddlsplist_parent();
    sHandShape->gdDls[1] = gd_startdisplist(7);
    gd_put_sprite((u16 *) gd_texture_hand_open, 100, 100, 32, 32);
    gd_enddlsplist_parent();
    if (sHandShape->gdDls[0] > 0 && sHandShape->gdDls[0] < MAX_GD_DLS) {
        sGdGL33Mtls[sHandShape->gdDls[0]].kind = GD_GL33_KIND_CURSOR;
    }
    if (sHandShape->gdDls[1] > 0 && sHandShape->gdDls[1] < MAX_GD_DLS) {
        sGdGL33Mtls[sHandShape->gdDls[1]].kind = GD_GL33_KIND_CURSOR;
    }

    d_start_group("mouseg");
    net = (struct ObjNet *) d_makeobj(D_NET, AsDynId(0));
    d_set_init_pos(0.0f, 0.0f, 0.0f);
    d_set_type(3);
    d_set_shapeptrptr(&sHandShape);
    d_end_group("mouseg");

    mousegrp = (struct ObjGroup *) d_use_obj("mouseg");
    mouseview = make_view("mouseview",
                          (VIEW_2_COL_BUF | VIEW_ALLOC_ZBUF | VIEW_1_CYCLE | VIEW_MOVEMENT | VIEW_DRAW),
                          2, 0, 0, 32, 32, mousegrp);
    mouseview->flags &= ~VIEW_UPDATE;
    sHandView = mouseview;
    if (parentgrp != NULL) {
        addto_group(parentgrp, &mousegrp->header);
    }
}

/**
 * 254F94 -> 254FE4; orig name: Proc801A67C4
 * This prints all timers if the view was not updated for a frame
 **/
void view_proc_print_timers(struct ObjView *self) {
    if (self->flags & VIEW_WAS_UPDATED) {
        return;
    }

    print_all_timers();
}

/* 254FE4 -> 255600; not called; orig name: Unknown801A6814 */
void make_timer_gadgets(void) {
    struct ObjLabel *timerLabel; // 74
    struct ObjGroup *timerg;     // 70
    UNUSED u32 pad6C;
    struct ObjView *timersview; // 68
    struct ObjGadget *bar1;     // 64
    struct ObjGadget *bar2;     // 60
    struct ObjGadget *bar3;     // 5c
    struct ObjGadget *bar4;     // 58
    struct ObjGadget *bar5;     // 54
    struct ObjGadget *bar6;     // 50
    struct GdTimer *timer;      // 4c
    s32 i;                      // 48
    char timerNameBuf[0x20];    // 28

    d_start_group("timerg");
    d_makeobj(D_GADGET, "bar1");
    d_set_obj_draw_flag(OBJ_IS_GRABBALE);
    d_set_world_pos(20.0f, 5.0f, 0.0f);
    d_set_scale(50.0f, 5.0f, 0.0f);
    d_set_type(4);
    d_set_parm_f(PARM_F_RANGE_LEFT, 0);
    d_set_parm_f(PARM_F_RANGE_RIGHT, sTimeScaleFactor);
    d_add_valptr(AsDynId(0), 0, 2, (uintptr_t) &sTimeScaleFactor);
    bar1 = (struct ObjGadget *) d_use_obj("bar1");
    bar1->unk5C = 1;

    d_makeobj(D_GADGET, "bar2");
    d_set_obj_draw_flag(OBJ_IS_GRABBALE);
    d_set_world_pos(70.0f, 5.0f, 0.0f);
    d_set_scale(50.0f, 5.0f, 0.0f);
    d_set_type(4);
    d_set_parm_f(PARM_F_RANGE_LEFT, 0);
    d_set_parm_f(PARM_F_RANGE_RIGHT, sTimeScaleFactor);
    d_add_valptr(AsDynId(0), 0, 2, (uintptr_t) &sTimeScaleFactor);
    bar2 = (struct ObjGadget *) d_use_obj("bar2");
    bar2->unk5C = 9;

    d_makeobj(D_GADGET, "bar3");
    d_set_obj_draw_flag(OBJ_IS_GRABBALE);
    d_set_world_pos(120.0f, 5.0f, 0.0f);
    d_set_scale(50.0f, 5.0f, 0.0f);
    d_set_type(4);
    d_set_parm_f(PARM_F_RANGE_LEFT, 0);
    d_set_parm_f(PARM_F_RANGE_RIGHT, sTimeScaleFactor);
    d_add_valptr(AsDynId(0), 0, 2, (uintptr_t) &sTimeScaleFactor);
    bar3 = (struct ObjGadget *) d_use_obj("bar3");
    bar3->unk5C = 1;

    d_makeobj(D_GADGET, "bar4");
    d_set_obj_draw_flag(OBJ_IS_GRABBALE);
    d_set_world_pos(170.0f, 5.0f, 0.0f);
    d_set_scale(50.0f, 5.0f, 0.0f);
    d_set_type(4);
    d_set_parm_f(PARM_F_RANGE_LEFT, 0);
    d_set_parm_f(PARM_F_RANGE_RIGHT, sTimeScaleFactor);
    d_add_valptr(AsDynId(0), 0, 2, (uintptr_t) &sTimeScaleFactor);
    bar4 = (struct ObjGadget *) d_use_obj("bar4");
    bar4->unk5C = 9;

    d_makeobj(D_GADGET, "bar5");
    d_set_obj_draw_flag(OBJ_IS_GRABBALE);
    d_set_world_pos(220.0f, 5.0f, 0.0f);
    d_set_scale(50.0f, 5.0f, 0.0f);
    d_set_type(4);
    d_set_parm_f(PARM_F_RANGE_LEFT, 0);
    d_set_parm_f(PARM_F_RANGE_RIGHT, sTimeScaleFactor);
    d_add_valptr(AsDynId(0), 0, 2, (uintptr_t) &sTimeScaleFactor);
    bar5 = (struct ObjGadget *) d_use_obj("bar5");
    bar5->unk5C = 1;

    d_makeobj(D_GADGET, "bar6");
    d_set_obj_draw_flag(OBJ_IS_GRABBALE);
    d_set_world_pos(270.0f, 5.0f, 0.0f);
    d_set_scale(50.0f, 5.0f, 0.0f);
    d_set_type(4);
    d_set_parm_f(PARM_F_RANGE_LEFT, 0);
    d_set_parm_f(PARM_F_RANGE_RIGHT, sTimeScaleFactor);
    d_add_valptr(AsDynId(0), 0, 2, (uintptr_t) &sTimeScaleFactor);
    bar6 = (struct ObjGadget *) d_use_obj("bar6");
    bar6->unk5C = 9;

    for (i = 0; i < GD_NUM_TIMERS; i++) {
        sprintf(timerNameBuf, "tim%d\n", i);
        timer = get_timernum(i);
        d_makeobj(D_GADGET, timerNameBuf);
        d_set_obj_draw_flag(OBJ_IS_GRABBALE);
        d_set_world_pos(20.0f, (f32)((i * 15) + 15), 0.0f);
        d_set_scale(50.0f, 14.0f, 0);
        d_set_type(4);
        d_set_parm_f(PARM_F_RANGE_LEFT, 0.0f);
        d_set_parm_f(PARM_F_RANGE_RIGHT, 1.0f);
        d_add_valptr(AsDynId(0), 0, 2, (uintptr_t) &timer->prevScaledTotal);
        sTimerGadgets[i] = (struct ObjGadget *) d_use_obj(timerNameBuf);
        sTimerGadgets[i]->unk5C = timer->unk1C;
        timerLabel = (struct ObjLabel *) d_makeobj(D_LABEL, AsDynId(0));
        d_set_rel_pos(5.0f, 14.0f, 0);
        d_set_parm_ptr(PARM_PTR_CHAR, (void *) timer->name);
        d_add_valptr(timerNameBuf, 0x40000, 0, (uintptr_t) NULL);
        timerLabel->unk30 = 3;
    }

    d_end_group("timerg");
    timerg = (struct ObjGroup *) d_use_obj("timerg");
    timersview = make_view(
        "timersview", (VIEW_2_COL_BUF | VIEW_ALLOC_ZBUF | VIEW_1_CYCLE | VIEW_MOVEMENT | VIEW_DRAW), 2,
        0, 10, 320, 270, timerg);
    timersview->colour.r = 0.0f;
    timersview->colour.g = 0.0f;
    timersview->colour.b = 0.0f;
    timersview->flags &= ~VIEW_UPDATE;
    timersview->proc = view_proc_print_timers;
    func_801A5BE8(timersview);

    return;
}

/* 255600 -> 255614 */
void Unknown801A6E30(UNUSED u32 a0) {
}

/* 255614 -> 255628 */
void Unknown801A6E44(UNUSED u32 a0) {
}

struct GdObj *load_dynlist(struct DynList *dynlist) {
    return proc_dynlist(dynlist);
}

/* 255988 -> 25599C */
void stub_801A71B8(UNUSED u32 a0) {
}

/* 25599C -> 255EB0; not called */
void func_801A71CC(struct ObjNet *net) {
    s32 i; // spB4
    s32 j; // spB0
    f32 spAC;
    f32 spA8;
    struct GdPlaneF sp90;
    UNUSED u32 pad8C;
    struct ObjZone *sp88;
    register struct Links *link;  // s0 (84)
    s32 sp80;                     // linked planes contained in zone?
    s32 sp7C;                     // linked planes in net count?
    register struct Links *link1; // s1 (78)
    register struct Links *link2; // s2 (74)
    register struct Links *link3; // s3 (70)
    struct GdVec3f sp64;
    UNUSED u32 pad60;
    struct ObjPlane *plane; // 5c
    UNUSED u32 pad58;
    struct ObjZone *linkedZone; // 54
    UNUSED u32 pad50;
    struct ObjPlane *planeL2; // 4c
    UNUSED u32 pad48;
    struct ObjPlane *planeL3; // 44

    if (net->unk21C == NULL) {
        net->unk21C = make_group(0);
    }

    gd_print_plane("making zones for net=", &net->unkBC);

    sp64.x = (ABS(net->unkBC.p0.x) + ABS(net->unkBC.p1.x)) / 16.0f;
    sp64.z = (ABS(net->unkBC.p0.z) + ABS(net->unkBC.p1.z)) / 16.0f;

    spA8 = net->unkBC.p0.z + sp64.z / 2.0f;

    for (i = 0; i < 16; i++) {
        spAC = net->unkBC.p0.x + sp64.x / 2.0f;

        for (j = 0; j < 16; j++) {
            sp90.p0.x = spAC - (sp64.x / 2.0f);
            sp90.p0.y = 0.0f;
            sp90.p0.z = spA8 - (sp64.z / 2.0f);

            sp90.p1.x = spAC + (sp64.x / 2.0f);
            sp90.p1.y = 0.0f;
            sp90.p1.z = spA8 + (sp64.z / 2.0f);

            sp88 = make_zone(NULL, &sp90, NULL);
            addto_group(net->unk21C, &sp88->header);
            sp88->unk2C = make_group(0);

            spAC += sp64.x;
        }
        spA8 += sp64.z;
    }

    for (link = net->unk1CC->link1C; link != NULL; link = link->next) {
        plane = (struct ObjPlane *) link->obj;
        plane->unk18 = FALSE;
    }

    i = 0; // acts as Zone N here... kinda
    for (link1 = net->unk21C->link1C; link1 != NULL; link1 = link1->next) {
        linkedZone = (struct ObjZone *) link1->obj;
        sp88 = linkedZone;
        sp7C = 0;
        sp80 = 0;

        for (link2 = net->unk1CC->link1C; link2 != NULL; link2 = link2->next) {
            planeL2 = (struct ObjPlane *) link2->obj;
            sp7C += 1;
            if (gd_plane_point_within(&planeL2->plane28, &sp88->unk14)) {
                planeL2->unk18 = TRUE;
                addto_group(sp88->unk2C, &planeL2->header);
                sp80 += 1;
            }
        }

        if (sp80 == 0) {
            func_8017BED0(net->unk21C, &linkedZone->header); // stubbed fatal function?
        } else {
            gd_printf("%d/%d planes in zone %d\n", sp80, sp7C, i++);
        }
    }

    for (link3 = net->unk1CC->link1C; link3 != NULL; link3 = link3->next) {
        planeL3 = (struct ObjPlane *) link3->obj;

        if (!planeL3->unk18) {
            gd_print_plane("plane=", &planeL3->plane28);
            fatal_printf("plane not in any zones\n");
        }
    }
}

/* 255EB0 -> 255EC0 */
void stub_801A76E0(void) {
}
