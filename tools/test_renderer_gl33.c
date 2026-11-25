#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <math.h>
#include <assert.h>

#define RAPI_GL33 1
#include <SDL2/SDL.h>
#include <SDL2/SDL_opengl.h>
#include <SDL2/SDL_opengl_glext.h>

#ifndef _LANGUAGE_C
# define _LANGUAGE_C
#endif
#include <types.h>
#include <PR/gbi.h>

#include "../src/pc/gfx/gfx.h"

#include "actors/blue_coin_switch/model.inc.c"
#include "actors/amp/model.inc.c"
#include "actors/bobomb/model.inc.c"
#include "actors/mario/model.inc.c"

void sys_fatal(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fprintf(stderr, "\n");
    exit(1);
}

static void make_identity(float m[4][4]) {
    memset(m, 0, 16 * sizeof(float));
    m[0][0] = m[1][1] = m[2][2] = m[3][3] = 1.0f;
}

static void make_perspective(float m[4][4], float fov_rad, float aspect, float zn, float zf) {
    memset(m, 0, 16 * sizeof(float));
    float f = 1.0f / tanf(fov_rad * 0.5f);
    m[0][0] = f / aspect;
    m[1][1] = f;
    m[2][2] = (zf + zn) / (zn - zf);
    m[2][3] = -1.0f;
    m[3][2] = (2.0f * zf * zn) / (zn - zf);
}

static void bench_push_tick(int tick, const RenderLights *lights,
                            const uint8_t *tex_rgba16, const uint8_t *tex_ia4) {
    static const void *k_dls[5] = {
        blue_coin_switch_seg8_dl_08000E08,
        bobomb_seg8_dl_08022B58,
        mario_butt,
        mario_torso,
        mario_left_arm,
    };
    float b_view[4][4], b_proj[4][4];
    make_identity(b_view);
    b_view[3][0] = sinf((float)tick * 0.1f) * 2.0f;
    b_view[3][1] = -10.0f;
    b_view[3][2] = -260.0f;
    make_perspective(b_proj, 0.785398f, 640.0f / 480.0f, 10.0f, 10000.0f);

    rq_push_camera(b_view, b_proj);
    rq_push_lights(lights);
    rq_ml_begin();

    for (int i = 0; i < 400; i++) {
        float m[4][4];
        make_identity(m);
        float gx = (float)((i % 20) - 10) * 12.0f;
        float gy = (float)(((i / 20) % 10) - 5) * 12.0f;
        float gz = (float)((i / 200) * 20 - 10);
        if ((i % 10) == 9) {
            gx = 3500.0f; /* ~10% outside frustum */
        } else if ((i % 3) == 0) {
            gx += sinf((float)tick * 0.25f + (float)i) * 4.0f;
            gy += cosf((float)tick * 0.20f + (float)i) * 3.0f;
        }
        m[3][0] = gx;
        m[3][1] = gy;
        m[3][2] = gz;
        rq_set_interp_scope(0x3000ULL + (uint64_t)i, 0x4000ULL + (uint64_t)(i % 5));
        rq_push_static_mesh(k_dls[i % 5], m, true, (uint8_t)(1 + (i % 4)));
    }

    static StaticMaterial dmat;
    static bool dmat_init = false;
    if (!dmat_init) {
        memset(&dmat, 0, sizeof(dmat));
        Gfx cc_mod = gsDPSetCombineMode(G_CC_MODULATERGBA, G_CC_MODULATERGBA);
        dmat.cc_w0 = (uint32_t)cc_mod.words.w0;
        dmat.cc_w1 = (uint32_t)cc_mod.words.w1;
        dmat.geometry_mode = G_ZBUFFER | G_SHADE | G_SHADING_SMOOTH;
        dmat.other_mode_l = Z_UPD | ALPHA_CVG_SEL;
        dmat.tex_scale_s = 0xFFFF;
        dmat.tex_scale_t = 0xFFFF;
        memset(dmat.env_color, 255, 4);
        dmat_init = true;
    }

    float dmodel[4][4];
    make_identity(dmodel);
    for (int i = 0; i < 60; i++) {
        float x0 = (float)((i % 12) - 6) * 14.0f;
        float y0 = (float)((i / 12) - 2) * 14.0f;
        if ((i & 1) == 0) {
            x0 += (float)(tick % 4) * 1.5f;
        }
        RenderVertex dv[6] = {
            {{x0,        y0,        0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, { 0.5f,  0.5f}},
            {{x0 + 8.0f, y0,        0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {15.5f,  0.5f}},
            {{x0 + 8.0f, y0 + 8.0f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {15.5f, 15.5f}},
            {{x0,        y0,        0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, { 0.5f,  0.5f}},
            {{x0 + 8.0f, y0 + 8.0f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {15.5f, 15.5f}},
            {{x0,        y0 + 8.0f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, { 0.5f, 15.5f}},
        };
        rq_set_interp_scope(0x5000ULL + (uint64_t)i, 1);
        rq_push_dynamic_tris_layered(dv, 6, &dmat, dmodel, tex_rgba16,
                                     G_IM_FMT_RGBA, G_IM_SIZ_16b, 16, 16,
                                     G_TX_CLAMP, G_TX_CLAMP, true, 5);
    }
    rq_ml_end();

    static StaticMaterial t2d_mat;
    static bool t2d_init = false;
    if (!t2d_init) {
        memset(&t2d_mat, 0, sizeof(t2d_mat));
        Gfx cc_fadea = gsDPSetCombineMode(G_CC_FADEA, G_CC_FADEA);
        t2d_mat.cc_w0 = (uint32_t)cc_fadea.words.w0;
        t2d_mat.cc_w1 = (uint32_t)cc_fadea.words.w1;
        t2d_mat.other_mode_l = G_RM_XLU_SURF;
        memset(t2d_mat.env_color, 255, 4);
        t2d_init = true;
    }

    const float qcol[4] = {1.0f, 0.9f, 0.7f, 0.9f};
    for (int i = 0; i < 60; i++) {
        float qx = 12.0f + (float)(i % 15) * 18.0f;
        float qy = 12.0f + (float)(i / 15) * 18.0f;
        if ((i & 3) == 0) qx += (float)(tick % 3);
        rq_set_interp_scope(0x6000ULL + (uint64_t)i, 1);
        rq_push_quad_2d(qx, qy, 12.0f, 12.0f, tex_rgba16, G_IM_FMT_RGBA, G_IM_SIZ_16b, 16, 16, qcol);
    }

    rq_2d_mtx_identity();
    for (int i = 0; i < 60; i++) {
        float gx = 10.0f + (float)(i % 20) * 14.0f;
        float gy = 180.0f + (float)(i / 20) * 14.0f;
        if ((i & 3) == 0) gy += (float)(tick % 3);
        RenderVertex tv[6] = {
            {{0.0f,  0.0f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, { 0.0f, 8.0f}},
            {{8.0f,  0.0f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, { 0.0f, 0.0f}},
            {{8.0f, 12.0f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {15.0f, 0.0f}},
            {{0.0f,  0.0f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, { 0.0f, 8.0f}},
            {{8.0f, 12.0f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {15.0f, 0.0f}},
            {{0.0f, 12.0f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {15.0f, 8.0f}},
        };
        rq_2d_mtx_identity();
        rq_2d_mtx_translate(false, gx, gy, 0.0f);
        rq_2d_set_env_color(255, 255, 255, 255);
        rq_set_interp_scope(0x7000ULL + (uint64_t)i, 1);
        rq_push_dynamic_tris_2d(tv, 6, &t2d_mat, NULL, tex_ia4,
                                G_IM_FMT_IA, G_IM_SIZ_4b, 16, 8, G_TX_CLAMP, G_TX_CLAMP, false);
    }

    rq_set_interp_scope(0, 0);
    rq_commit_frame();
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        printf("[SKIP] SDL_Init failed: %s\n", SDL_GetError());
        return 0;
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

    SDL_Window *wnd = SDL_CreateWindow("GL33 Test", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
                                       640, 480, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    if (!wnd) {
        printf("[SKIP] SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 0;
    }

    SDL_GLContext ctx = SDL_GL_CreateContext(wnd);
    if (!ctx) {
        printf("[FAIL] SDL_GL_CreateContext (3.3 Core) failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(wnd);
        SDL_Quit();
        return 1;
    }

    GLint major = 0, minor = 0, profile = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    glGetIntegerv(GL_CONTEXT_PROFILE_MASK, &profile);
    printf("[INFO] OpenGL context: %d.%d (Core=%s)\n", major, minor,
           (profile & GL_CONTEXT_CORE_PROFILE_BIT) ? "YES" : "NO");
    assert(major > 3 || (major == 3 && minor >= 3));
    assert((profile & GL_CONTEXT_CORE_PROFILE_BIT) != 0);

    r_init(640, 480);

    StaticMesh sm_switch, sm_amp, sm_bobomb;
    assert(dl2mesh_bake(blue_coin_switch_seg8_dl_08000E08, &sm_switch));
    assert(dl2mesh_bake(amp_seg8_dl_08002BA0, &sm_amp));
    assert(dl2mesh_bake(bobomb_seg8_dl_08022B58, &sm_bobomb));

    GPUMesh *gpu_switch = r_upload_static_mesh(&sm_switch);
    GPUMesh *gpu_amp    = r_upload_static_mesh(&sm_amp);
    GPUMesh *gpu_bobomb = r_upload_static_mesh(&sm_bobomb);
    assert(gpu_switch && gpu_amp && gpu_bobomb);

    float view[4][4], proj[4][4], model[4][4];
    make_identity(view);
    view[3][1] = -10.0f;
    view[3][2] = -120.0f;
    make_perspective(proj, 0.785398f, 640.0f / 480.0f, 10.0f, 10000.0f);
    make_identity(model);

    RenderLights lights;
    memset(&lights, 0, sizeof(lights));
    lights.num_lights = 2;
    lights.dirs[0][0] = 0.5f; lights.dirs[0][1] = 0.7f; lights.dirs[0][2] = 0.5f;
    lights.cols[0][0] = 1.0f; lights.cols[0][1] = 1.0f; lights.cols[0][2] = 1.0f;
    lights.ambient[0] = 0.3f; lights.ambient[1] = 0.3f; lights.ambient[2] = 0.3f;

    r_begin_frame(640, 480);
    r_set_camera(view, proj);
    r_set_lights(&lights);
    r_draw_static_mesh(gpu_switch, model);
    r_end_frame();

    // Check that the 3D blue_coin_switch actually rasterized into the center of the screen!
    glReadBuffer(GL_BACK);
    uint8_t px3d[4] = {0};
    glReadPixels(320, 240, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px3d);
    printf("[INFO] Readback 3D pixel at center (blue_coin_switch): R=%u G=%u B=%u A=%u\n",
           px3d[0], px3d[1], px3d[2], px3d[3]);
    assert(px3d[0] > 0 || px3d[1] > 0 || px3d[2] > 0);

    r_begin_frame(640, 480);
    r_set_camera(view, proj);
    r_set_lights(&lights);
    r_draw_static_mesh(gpu_amp, model);
    r_draw_static_mesh(gpu_bobomb, model);

    float quad_col[4] = {1.0f, 0.5f, 0.25f, 1.0f};
    r_draw_quad_2d(10.0f, 10.0f, 50.0f, 50.0f, 0.0f, 0.0f, 1.0f, 1.0f, NULL, quad_col);
    r_end_frame();

    GLenum err = glGetError();
    if (err != GL_NO_ERROR) {
        fprintf(stderr, "[FAIL] glGetError() = 0x%X\n", err);
        return 1;
    }

    // Verify 2D quad rendered to center of (10..60, 10..60) in 320x240 -> (20..120, 20..120) in 640x480
    // Center is (70, 70) top-down -> GL y = 480 - 70 = 410
    glReadBuffer(GL_BACK);
    uint8_t px[4] = {0};
    glReadPixels(70, 410, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    printf("[INFO] Readback pixel at quad center: R=%u G=%u B=%u A=%u\n", px[0], px[1], px[2], px[3]);
    assert(px[0] > 240 && px[1] > 110 && px[1] < 140 && px[2] > 50 && px[2] < 80);

    r_free_static_mesh(gpu_switch);
    r_free_static_mesh(gpu_amp);
    r_free_static_mesh(gpu_bobomb);
    dl2mesh_free(&sm_switch);
    dl2mesh_free(&sm_amp);
    dl2mesh_free(&sm_bobomb);

    // Phase 3 test: RenderQueue + MeshCache across 2 frames directly from static DLs
    mesh_cache_init();
    rq_reset();
    for (int frame = 0; frame < 2; frame++) {
        r_begin_frame(640, 480);
        rq_push_camera(view, proj);
        rq_push_lights(&lights);
        rq_push_static_mesh(blue_coin_switch_seg8_dl_08000E08, model, true, 1);
        rq_push_static_mesh(amp_seg8_dl_08002BA0, model, true, 1);
        rq_push_static_mesh(bobomb_seg8_dl_08022B58, model, true, 1);
        rq_execute();
        rq_reset();
        r_end_frame();
    }
    assert(mesh_cache_count() == 3);
    assert(glGetError() == GL_NO_ERROR);
    uint8_t px_rq[4] = {0};
    glReadPixels(320, 240, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_rq);
    printf("[INFO] RenderQueue+MeshCache cached=%u center=(%u,%u,%u)\n",
           mesh_cache_count(), px_rq[0], px_rq[1], px_rq[2]);
    assert(px_rq[0] > 0 || px_rq[1] > 0 || px_rq[2] > 0);

    // Phase 3 test 2: 2D textured quad via RenderQueue + MeshCache (RGBA16 N64 texture)
    static uint8_t rgba16_tex[16 * 16 * 2];
    for (int i = 0; i < 16 * 16; i++) {
        // Big-endian RGBA5551 green opaque pixel (R=0, G=31, B=0, A=1)
        rgba16_tex[i * 2 + 0] = 0x07;
        rgba16_tex[i * 2 + 1] = 0xC1;
    }
    r_begin_frame(640, 480);
    float white[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    rq_push_quad_2d(100.0f, 100.0f, 16.0f, 16.0f, rgba16_tex, G_IM_FMT_RGBA, G_IM_SIZ_16b, 16, 16, white);
    rq_execute_2d();
    rq_reset();
    r_end_frame();
    uint8_t px2d_tex[4] = {0};
    // (108, 108) in 320x240 -> (216, 216) top-down in 640x480 -> GL y = 480 - 216 = 264
    glReadPixels(216, 264, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px2d_tex);
    printf("[INFO] RenderQueue 2D RGBA16 tex pixel=(%u,%u,%u,%u)\n",
           px2d_tex[0], px2d_tex[1], px2d_tex[2], px2d_tex[3]);
    assert(px2d_tex[1] > 240 && px2d_tex[0] < 10 && px2d_tex[2] < 10);

    // Regression test A: translated 3D model + camera must project off-center, NOT collapse to (320, 240)
    float view_far[4][4], model_off[4][4];
    make_identity(view_far);
    view_far[3][2] = -300.0f;
    make_identity(model_off);
    model_off[3][0] = 95.0f;
    model_off[3][1] = 60.0f;
    r_begin_frame(640, 480);
    rq_push_camera(view_far, proj);
    rq_push_lights(&lights);
    rq_push_static_mesh(blue_coin_switch_seg8_dl_08000E08, model_off, true, 1);
    rq_execute();
    rq_reset();
    r_end_frame();
    assert(glGetError() == GL_NO_ERROR);
    uint8_t px_center[4] = {0}, px_off[4] = {0};
    glReadBuffer(GL_BACK);
    glReadPixels(320, 240, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_center);
    // Front face center (95, 60+13, 26) at view z=-300 -> view (95, 73, -274) -> pixel (521, 394)
    glReadPixels(521, 394, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_off);
    printf("[INFO] Off-center 3D test: center=(%u,%u,%u) target(521,394)=(%u,%u,%u)\n",
           px_center[0], px_center[1], px_center[2], px_off[0], px_off[1], px_off[2]);
    assert(px_center[0] == 0 && px_center[1] == 0 && px_center[2] == 0);
    assert(px_off[0] > 0 || px_off[1] > 0 || px_off[2] > 0);

    // Regression test B: off-center 2D static mesh via rq_push_mesh_2d + rq_2d_mtx_*
    static const Vtx test2d_vtx[3] = {
        {{{  0,   0, 0}, 0, {0, 0}, {0xff, 0x80, 0x20, 0xff}}},
        {{{ 40,   0, 0}, 0, {0, 0}, {0xff, 0x80, 0x20, 0xff}}},
        {{{ 20,  40, 0}, 0, {0, 0}, {0xff, 0x80, 0x20, 0xff}}},
    };
    static const Gfx test2d_dl[] = {
        gsDPPipeSync(),
        gsSPClearGeometryMode(G_LIGHTING | G_CULL_BOTH | G_ZBUFFER),
        gsDPSetCombineMode(G_CC_SHADE, G_CC_SHADE),
        gsSPVertex(test2d_vtx, 3, 0),
        gsSP1Triangle(0, 1, 2, 0),
        gsSPEndDisplayList(),
    };
    r_begin_frame(640, 480);
    rq_2d_mtx_identity();
    rq_2d_mtx_translate(false, 250.0f, 180.0f, 0.0f);
    rq_2d_mtx_scale(false, 0.5f, 0.5f, 1.0f);
    rq_push_mesh_2d(test2d_dl, NULL);
    rq_execute_2d();
    rq_reset();
    r_end_frame();
    assert(glGetError() == GL_NO_ERROR);
    uint8_t px2d_center[4] = {0}, px2d_mesh[4] = {0};
    glReadPixels(320, 240, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px2d_center);
    // Scaled (0..20, 0..20) + (250, 180) -> center (260, 190) in 320x240 -> (520, 380) in 640x480
    glReadPixels(520, 380, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px2d_mesh);
    printf("[INFO] Off-center 2D mesh test: center=(%u,%u,%u) target(520,380)=(%u,%u,%u)\n",
           px2d_center[0], px2d_center[1], px2d_center[2], px2d_mesh[0], px2d_mesh[1], px2d_mesh[2]);
    assert(px2d_center[0] == 0 && px2d_center[1] == 0 && px2d_center[2] == 0);
    assert(px2d_mesh[0] > 240 && px2d_mesh[1] > 110 && px2d_mesh[1] < 145 && px2d_mesh[2] > 20 && px2d_mesh[2] < 45);

    // Regression Test 8: Mario G_CC_SHADEFADEA opaque rendering + sibling DL state inheritance
    {
        float ortho[4][4], view_id[4][4];
        memset(ortho, 0, sizeof(ortho));
        ortho[0][0] = 1.0f / 80.0f;
        ortho[1][1] = 1.0f / 80.0f;
        ortho[2][2] = -1.0f / 200.0f;
        ortho[3][3] = 1.0f;
        make_identity(view_id);

        r_begin_frame(256, 256);

        float m_butt[4][4], m_arm[4][4], m_forearm[4][4];
        make_identity(m_butt);
        make_identity(m_arm);
        make_identity(m_forearm);
        m_butt[3][0] = 0.0f; m_butt[3][1] = 0.0f;
        m_arm[3][0] = 45.0f; m_arm[3][1] = 0.0f;
        m_forearm[3][0] = -45.0f; m_forearm[3][1] = 0.0f;

        rq_reset();
        rq_push_camera(view_id, ortho);
        rq_push_lights(&lights);
        rq_ml_begin();
        rq_push_static_mesh(mario_butt, m_butt, true, 1);
        rq_push_static_mesh(mario_left_arm, m_arm, true, 1);
        rq_push_static_mesh(mario_left_forearm_shared_dl, m_forearm, true, 1);
        rq_ml_end();
        rq_execute();
        r_end_frame();
        assert(glGetError() == GL_NO_ERROR);

        uint8_t px_butt[4] = {0}, px_forearm[4] = {0};
        glReadPixels(128, 128, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_butt);
        glReadPixels(56, 128, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_forearm);
        assert(px_butt[2] > 60 && px_butt[2] > px_butt[0]);       // blue overalls (visible, not env.a=0!)
        assert(px_forearm[0] > 60 && px_forearm[0] > px_forearm[2]); // inherited G_CC_SHADEFADEA + red sleeve lights
    }

    // Regression Test 9: Waterfall behind opaque castle wall stays depth-occluded after gsSPClearGeometryMode(G_LIGHTING)
    {
        float proj_z[4][4], view_id[4][4];
        memset(proj_z, 0, sizeof(proj_z));
        proj_z[0][0] = 1.0f;
        proj_z[1][1] = 1.0f;
        proj_z[2][2] = -0.1f;
        proj_z[3][3] = 1.0f;
        make_identity(view_id);

        r_begin_frame(256, 256);
        r_set_camera(view_id, proj_z);
        r_set_lights(&lights);

        Gfx cc_shade = gsDPSetCombineMode(G_CC_SHADE, G_CC_SHADE);
        Gfx clr_light = gsSPClearGeometryMode(G_LIGHTING);

        StaticMaterial wall_mat;
        memset(&wall_mat, 0, sizeof(wall_mat));
        wall_mat.cc_w0 = (uint32_t)cc_shade.words.w0;
        wall_mat.cc_w1 = (uint32_t)cc_shade.words.w1;
        wall_mat.geometry_mode = G_ZBUFFER | G_SHADE | G_SHADING_SMOOTH;
        wall_mat.other_mode_l = Z_CMP | Z_UPD | ALPHA_CVG_SEL;
        memset(wall_mat.env_color, 255, 4);

        StaticMaterial water_mat = wall_mat;
        uint32_t keep = (uint32_t)(clr_light.words.w0 & 0x00FFFFFFu);
        uint32_t set = (uint32_t)clr_light.words.w1;
        water_mat.geometry_mode = ((G_ZBUFFER | G_SHADE | G_LIGHTING) & keep) | set;
        assert((water_mat.geometry_mode & G_ZBUFFER) != 0);
        water_mat.other_mode_l = Z_CMP | FORCE_BL;

        RenderVertex wall_v[6];
        for (int i = 0; i < 6; i++) {
            memset(&wall_v[i], 0, sizeof(wall_v[i]));
            wall_v[i].color_or_normal[1] = 1.0f;
            wall_v[i].color_or_normal[3] = 1.0f;
            wall_v[i].pos[2] = -2.0f; // closer wall
        }
        wall_v[0].pos[0] = -0.5f; wall_v[0].pos[1] = -0.5f;
        wall_v[1].pos[0] =  0.5f; wall_v[1].pos[1] = -0.5f;
        wall_v[2].pos[0] =  0.5f; wall_v[2].pos[1] =  0.5f;
        wall_v[3].pos[0] = -0.5f; wall_v[3].pos[1] = -0.5f;
        wall_v[4].pos[0] =  0.5f; wall_v[4].pos[1] =  0.5f;
        wall_v[5].pos[0] = -0.5f; wall_v[5].pos[1] =  0.5f;

        RenderVertex water_v[6];
        for (int i = 0; i < 6; i++) {
            water_v[i] = wall_v[i];
            water_v[i].color_or_normal[1] = 0.0f;
            water_v[i].color_or_normal[2] = 1.0f;
            water_v[i].pos[2] = -6.0f; // farther waterfall behind wall
        }

        float m_id[4][4];
        make_identity(m_id);
        r_draw_dynamic_tris_tex(wall_v, 6, &wall_mat, NULL, m_id, false);
        r_draw_dynamic_tris_tex(water_v, 6, &water_mat, NULL, m_id, false);
        r_end_frame();
        assert(glGetError() == GL_NO_ERROR);

        uint8_t px_z[4] = {0};
        glReadPixels(128, 128, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_z);
        assert(px_z[1] > 240 && px_z[2] < 10); // Green wall occludes blue waterfall
    }

    // Regression Test 10: N64 Texture Filtering (Nearest=0 vs Bilinear=1 vs Original 3-Point=2 + G_TF_POINT)
    {
        // 2x2 RGBA16 checkerboard (big-endian): [black, white / white, black]
        static const uint8_t chk_rgba16[8] = {
            0x00, 0x01, 0xFF, 0xFF,
            0xFF, 0xFF, 0x00, 0x01,
        };
        GPUTexture *tex_filt = r_upload_texture_n64(chk_rgba16, G_IM_FMT_RGBA, G_IM_SIZ_16b,
                                                    2, 2, NULL, G_TX_CLAMP, G_TX_CLAMP, true);
        GPUTexture *tex_point = r_upload_texture_n64(chk_rgba16, G_IM_FMT_RGBA, G_IM_SIZ_16b,
                                                     2, 2, NULL, G_TX_CLAMP, G_TX_CLAMP, false);
        assert(tex_filt && tex_point);

        // Fullscreen 2D quad with constant UV=(0.75, 0.75)
        // Expected at (0.75, 0.75):
        //  - Nearest:  texel(0,0) = 0
        //  - Bilinear: 0.25*0.75*255 + 0.75*0.25*255 = ~96
        //  - 3-Point:  0 + 0.25*255 + 0.25*255 = ~128
        const float white[4] = {1.0f, 1.0f, 1.0f, 1.0f};
        uint8_t px_n[4] = {0}, px_b[4] = {0}, px_3[4] = {0}, px_pt[4] = {0};

        r_set_filter_mode(0);
        r_begin_frame(64, 64);
        r_draw_quad_2d(0, 0, 320, 240, 0.75f, 0.75f, 0.75f, 0.75f, tex_filt, white);
        r_end_frame();
        glReadPixels(32, 32, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_n);

        r_set_filter_mode(1);
        r_begin_frame(64, 64);
        r_draw_quad_2d(0, 0, 320, 240, 0.75f, 0.75f, 0.75f, 0.75f, tex_filt, white);
        r_end_frame();
        glReadPixels(32, 32, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_b);

        r_set_filter_mode(2);
        r_begin_frame(64, 64);
        r_draw_quad_2d(0, 0, 320, 240, 0.75f, 0.75f, 0.75f, 0.75f, tex_filt, white);
        r_end_frame();
        glReadPixels(32, 32, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_3);

        // G_TF_POINT texture must stay nearest even when filter_mode == 2
        r_begin_frame(64, 64);
        r_draw_quad_2d(0, 0, 320, 240, 0.75f, 0.75f, 0.75f, 0.75f, tex_point, white);
        r_end_frame();
        glReadPixels(32, 32, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_pt);
        assert(glGetError() == GL_NO_ERROR);

        printf("[INFO] Filtering test at UV(0.75,0.75): nearest=%u linear=%u three_pt=%u g_tf_point=%u\n",
               px_n[0], px_b[0], px_3[0], px_pt[0]);
        assert(px_n[0] < 5);
        assert(px_b[0] >= 90 && px_b[0] <= 102);
        assert(px_3[0] >= 122 && px_3[0] <= 134);
        assert(px_pt[0] < 5);

        r_free_texture(tex_filt);
        r_free_texture(tex_point);
    }

    // Regression Test 11: Large rippling painting mesh (>16 KB batch, G_CC_MODULATERGBA, Z_UPD|ALPHA_CVG_SEL)
    {
        static const uint8_t red_tex[8] = {
            0xF8, 0x01, 0xF8, 0x01,
            0xF8, 0x01, 0xF8, 0x01,
        };
        const size_t tri_count = 264;
        const size_t vert_count = tri_count * 3; // 792 verts = 28512 bytes > 16384 B EffectsMemoryPool
        RenderVertex *pverts = (RenderVertex *)calloc(vert_count, sizeof(RenderVertex));
        assert(pverts != NULL);
        for (size_t t = 0; t < tri_count; t++) {
            pverts[t * 3 + 0].pos[0] = -1.0f; pverts[t * 3 + 0].pos[1] = -1.0f;
            pverts[t * 3 + 1].pos[0] =  1.0f; pverts[t * 3 + 1].pos[1] = -1.0f;
            pverts[t * 3 + 2].pos[0] =  0.0f; pverts[t * 3 + 2].pos[1] =  1.0f;
            for (int k = 0; k < 3; k++) {
                pverts[t * 3 + k].pos[2] = -2.0f;
                pverts[t * 3 + k].color_or_normal[2] = 1.0f;
                pverts[t * 3 + k].color_or_normal[3] = 1.0f;
                pverts[t * 3 + k].uv[0] = 1.0f;
                pverts[t * 3 + k].uv[1] = 1.0f;
            }
        }

        StaticMaterial pmat;
        memset(&pmat, 0, sizeof(pmat));
        Gfx pcc = gsDPSetCombineMode(G_CC_MODULATERGBA, G_CC_MODULATERGBA);
        pmat.cc_w0 = (uint32_t)pcc.words.w0;
        pmat.cc_w1 = (uint32_t)pcc.words.w1;
        pmat.geometry_mode = G_ZBUFFER | G_SHADE | G_CULL_BACK | G_LIGHTING | G_SHADING_SMOOTH;
        pmat.other_mode_l = Z_UPD | ALPHA_CVG_SEL;
        pmat.other_mode_h = G_TF_BILERP;
        memset(pmat.env_color, 255, 4);
        memset(pmat.prim_color, 255, 4);
        pmat.tex_scale_s = 0xFFFF;
        pmat.tex_scale_t = 0xFFFF;
        pmat.num_lights = 1;
        pmat.ambient_col[0] = 0x50; pmat.ambient_col[1] = 0x50; pmat.ambient_col[2] = 0x50;
        pmat.light_cols[0][0] = 0xff; pmat.light_cols[0][1] = 0xff; pmat.light_cols[0][2] = 0xff;
        pmat.light_dirs[0][0] = 0x32; pmat.light_dirs[0][1] = 0x32; pmat.light_dirs[0][2] = 0x32;

        float ortho_p[4][4], view_p[4][4], model_p[4][4];
        memset(ortho_p, 0, sizeof(ortho_p));
        ortho_p[0][0] = 1.0f; ortho_p[1][1] = 1.0f; ortho_p[2][2] = -0.1f; ortho_p[3][3] = 1.0f;
        make_identity(view_p);
        make_identity(model_p);

        r_begin_frame(128, 128);
        rq_reset();
        rq_push_camera(view_p, ortho_p);
        rq_push_lights(&lights);
        rq_push_dynamic_tris_layered(pverts, vert_count, &pmat, model_p,
                                     red_tex, G_IM_FMT_RGBA, G_IM_SIZ_16b, 2, 2,
                                     G_TX_CLAMP, G_TX_CLAMP, true, 1);
        rq_execute();
        r_end_frame();
        assert(glGetError() == GL_NO_ERROR);

        uint8_t px_p[4] = {0};
        glReadPixels(64, 64, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_p);
        assert(px_p[0] > 180 && px_p[1] < 10 && px_p[2] < 10);
        free(pverts);
    }

    // Regression Test 12: Window Resize / Widescreen 16:9 Scissor & HUD Placement (Top + Left/Right edges)
    {
        PFNGLGENFRAMEBUFFERSPROC p_glGenFramebuffers = (PFNGLGENFRAMEBUFFERSPROC)SDL_GL_GetProcAddress("glGenFramebuffers");
        PFNGLBINDFRAMEBUFFERPROC p_glBindFramebuffer = (PFNGLBINDFRAMEBUFFERPROC)SDL_GL_GetProcAddress("glBindFramebuffer");
        PFNGLGENRENDERBUFFERSPROC p_glGenRenderbuffers = (PFNGLGENRENDERBUFFERSPROC)SDL_GL_GetProcAddress("glGenRenderbuffers");
        PFNGLBINDRENDERBUFFERPROC p_glBindRenderbuffer = (PFNGLBINDRENDERBUFFERPROC)SDL_GL_GetProcAddress("glBindRenderbuffer");
        PFNGLRENDERBUFFERSTORAGEPROC p_glRenderbufferStorage = (PFNGLRENDERBUFFERSTORAGEPROC)SDL_GL_GetProcAddress("glRenderbufferStorage");
        PFNGLFRAMEBUFFERRENDERBUFFERPROC p_glFramebufferRenderbuffer = (PFNGLFRAMEBUFFERRENDERBUFFERPROC)SDL_GL_GetProcAddress("glFramebufferRenderbuffer");
        PFNGLCHECKFRAMEBUFFERSTATUSPROC p_glCheckFramebufferStatus = (PFNGLCHECKFRAMEBUFFERSTATUSPROC)SDL_GL_GetProcAddress("glCheckFramebufferStatus");
        PFNGLDELETERENDERBUFFERSPROC p_glDeleteRenderbuffers = (PFNGLDELETERENDERBUFFERSPROC)SDL_GL_GetProcAddress("glDeleteRenderbuffers");
        PFNGLDELETEFRAMEBUFFERSPROC p_glDeleteFramebuffers = (PFNGLDELETEFRAMEBUFFERSPROC)SDL_GL_GetProcAddress("glDeleteFramebuffers");
        assert(p_glGenFramebuffers && p_glBindFramebuffer && p_glGenRenderbuffers && p_glBindRenderbuffer &&
               p_glRenderbufferStorage && p_glFramebufferRenderbuffer && p_glCheckFramebufferStatus &&
               p_glDeleteRenderbuffers && p_glDeleteFramebuffers);

        GLuint fbo169 = 0, rbo_col = 0;
        p_glGenFramebuffers(1, &fbo169);
        p_glBindFramebuffer(GL_FRAMEBUFFER, fbo169);
        p_glGenRenderbuffers(1, &rbo_col);
        p_glBindRenderbuffer(GL_RENDERBUFFER, rbo_col);
        p_glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 1280, 720);
        p_glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rbo_col);
        assert(p_glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);

        r_begin_frame(1280, 720);
        assert(fabsf(r_get_aspect_ratio() - (1280.0f / 720.0f)) < 0.001f);
        rq_reset();

        // Simulate area.c gameplay scissor + HUD quads across 16:9 screen:
        // left edge: -53.33, right edge: +373.33
        rq_push_scissor(0, 1, 320, 238);
        const float col_green[4] = {0.0f, 1.0f, 0.0f, 1.0f};
        const float col_blue[4]  = {0.0f, 0.0f, 1.0f, 1.0f};
        const float col_cyan[4]  = {0.0f, 1.0f, 1.0f, 1.0f};
        // Top-left Mario lives area (x = -31, y = 15, 16x16)
        rq_push_quad_2d(-31.0f, 15.0f, 16.0f, 16.0f, NULL, 0, 0, 0, 0, col_green);
        // Top-center Coins area (x = 160, y = 15, 16x16)
        rq_push_quad_2d(160.0f, 15.0f, 16.0f, 16.0f, NULL, 0, 0, 0, 0, col_blue);
        // Bottom-right Camera HUD area (x = 320, y = 205, 16x16 -> past 320!)
        rq_push_quad_2d(320.0f, 205.0f, 16.0f, 16.0f, NULL, 0, 0, 0, 0, col_cyan);

        rq_execute_2d();
        rq_reset();
        r_end_frame();
        assert(glGetError() == GL_NO_ERROR);

        glReadBuffer(GL_COLOR_ATTACHMENT0);
        uint8_t px_lives[4] = {0}, px_coins[4] = {0}, px_cam[4] = {0};
        // x = -23 -> NDC = -183 / 213.333 = -0.8578 -> px_x = 91; y = 23 -> gl_y = 651
        glReadPixels(91, 651, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_lives);
        // x = 168 -> NDC = +8 / 213.333 = +0.0375 -> px_x = 664; y = 23 -> gl_y = 651
        glReadPixels(664, 651, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_coins);
        // x = 328 -> NDC = +168 / 213.333 = +0.7875 -> px_x = 1144; y = 213 -> gl_y = 81
        glReadPixels(1144, 81, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_cam);

        assert(px_lives[1] > 240 && px_lives[0] < 10);
        assert(px_coins[2] > 240 && px_coins[0] < 10);
        assert(px_cam[1] > 240 && px_cam[2] > 240 && px_cam[0] < 10);

        p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glReadBuffer(GL_BACK);
        p_glDeleteRenderbuffers(1, &rbo_col);
        p_glDeleteFramebuffers(1, &fbo169);
    }

    // 13. Perspective projection * camera rollScreen (full 4x4 multiply preserves w = -z)
    {
        r_begin_frame(640, 480);
        rq_reset();

        // Standard 45 deg perspective (n=100, f=20000, aspect=4/3) in row-major SM64 layout:
        // yscale = 1 / tan(22.5 deg) ~= 2.4142136f
        const float yscale = 2.4142136f;
        const float aspect = 4.0f / 3.0f;
        const float near_p = 100.0f;
        const float far_p  = 20000.0f;
        float persp[4][4] = {
            { yscale / aspect, 0.0f,   0.0f,                                         0.0f },
            { 0.0f,            yscale, 0.0f,                                         0.0f },
            { 0.0f,            0.0f,   (near_p + far_p) / (near_p - far_p),         -1.0f },
            { 0.0f,            0.0f,   2.0f * near_p * far_p / (near_p - far_p),     0.0f },
        };
        // Simulate rollScreen = ~11.25 deg
        const float c = 0.9807853f;
        const float s = 0.1950903f;
        float roll[4][4] = {
            {  c,    s,    0.0f, 0.0f },
            { -s,    c,    0.0f, 0.0f },
            { 0.0f, 0.0f,  1.0f, 0.0f },
            { 0.0f, 0.0f,  0.0f, 1.0f },
        };
        float rolled_proj[4][4];
        for (int i = 0; i < 4; i++) {
            for (int j = 0; j < 4; j++) {
                rolled_proj[i][j] = roll[i][0] * persp[0][j] + roll[i][1] * persp[1][j]
                                  + roll[i][2] * persp[2][j] + roll[i][3] * persp[3][j];
            }
        }
        assert(fabsf(rolled_proj[2][3] + 1.0f) < 1e-5f);
        assert(fabsf(rolled_proj[3][3]) < 1e-5f);

        float id_mat[4][4] = {
            { 1, 0, 0, 0 },
            { 0, 1, 0, 0 },
            { 0, 0, 1, 0 },
            { 0, 0, 0, 1 },
        };
        rq_push_camera(id_mat, rolled_proj);

        StaticMaterial mat = {0};
        mat.geometry_mode = G_SHADE | G_ZBUFFER;
        mat.cc_w0 = (0xF6u << 24) | (0xFu << 20) | (31u << 15) | (7u << 12) | (7u << 9);
        mat.cc_w1 = (0xFu << 28) | (4u << 15) | (7u << 12) | (4u << 9); // G_CC_SHADE

        // World/eye quad at z = -1000 spanning center of screen
        RenderVertex quad[6] = {
            {{-400.0f, -400.0f, -1000.0f}, {0.1f, 0.9f, 0.2f, 1.0f}, {0, 0}},
            {{ 400.0f, -400.0f, -1000.0f}, {0.1f, 0.9f, 0.2f, 1.0f}, {0, 0}},
            {{ 400.0f,  400.0f, -1000.0f}, {0.1f, 0.9f, 0.2f, 1.0f}, {0, 0}},
            {{-400.0f, -400.0f, -1000.0f}, {0.1f, 0.9f, 0.2f, 1.0f}, {0, 0}},
            {{ 400.0f,  400.0f, -1000.0f}, {0.1f, 0.9f, 0.2f, 1.0f}, {0, 0}},
            {{-400.0f,  400.0f, -1000.0f}, {0.1f, 0.9f, 0.2f, 1.0f}, {0, 0}},
        };
        rq_push_dynamic_tris_layered(quad, 6, &mat, id_mat, NULL, 0, 0, 0, 0, 0, 0, false, 1);

        rq_execute();
        rq_reset();
        r_end_frame();
        assert(glGetError() == GL_NO_ERROR);

        uint8_t px_center[4] = {0};
        glReadPixels(320, 240, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_center);
        assert(px_center[1] > 200 && px_center[0] < 40 && px_center[2] < 70);
    }

    // 14. Cross-object material isolation (rq_clear_mesh_state) + intra-object trailing state
    //     (dl_vertex_menu_save_button_front -> dl_menu_save_button_fade_back)
    {
        static const uint8_t magenta_tex[8] = {
            0xF8, 0x3F, 0xF8, 0x3F,
            0xF8, 0x3F, 0xF8, 0x3F,
        };
        static const Lights1 magenta_lights = gdSPDefLights1(
            0xff, 0x00, 0xff,
            0xff, 0x00, 0xff, 0x28, 0x28, 0x28
        );
        static const Lights1 yellow_star_lights = gdSPDefLights1(
            0x7f, 0x70, 0x00,
            0xff, 0xe0, 0x00, 0x00, 0x00, 0x4f
        );
        static const Lights1 stone_back_lights = gdSPDefLights1(
            0x5c, 0x5c, 0x5c,
            0xb8, 0xb8, 0xb8, 0x00, 0x00, 0x4f
        );
        static const Vtx quad_vtx[4] = {
            {{{ -20, -20, 0 }, 0, { 0,  0 }, { 0x00, 0x00, 0x7f, 0xff }}},
            {{{  20, -20, 0 }, 0, { 32, 0 }, { 0x00, 0x00, 0x7f, 0xff }}},
            {{{  20,  20, 0 }, 0, { 32, 32}, { 0x00, 0x00, 0x7f, 0xff }}},
            {{{ -20,  20, 0 }, 0, { 0,  32}, { 0x00, 0x00, 0x7f, 0xff }}},
        };
        // Object A: sets G_CC_DECALRGB + magenta texture + magenta lights
        static const Gfx obj_a_textured_dl[] = {
            gsDPPipeSync(),
            gsDPSetCombineMode(G_CC_DECALRGB, G_CC_DECALRGB),
            gsSPTexture(0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON),
            gsDPLoadTextureBlock(magenta_tex, G_IM_FMT_RGBA, G_IM_SIZ_16b, 2, 2, 0,
                                 G_TX_CLAMP, G_TX_CLAMP, 1, 1, G_TX_NOLOD, G_TX_NOLOD),
            gsSPLight(&magenta_lights.l, 1),
            gsSPLight(&magenta_lights.a, 2),
            gsSPVertex(quad_vtx, 4, 0),
            gsSP2Triangles(0, 1, 2, 0x0, 0, 2, 3, 0x0),
            gsSPEndDisplayList(),
        };
        // Object B (like MODEL_CARTOON_STAR / Bob-omb 3D parts): NO gsDPSetCombineMode!
        static const Gfx obj_b_no_cc_star_dl[] = {
            gsDPPipeSync(),
            gsSPLight(&yellow_star_lights.l, 1),
            gsSPLight(&yellow_star_lights.a, 2),
            gsSPVertex(quad_vtx, 4, 0),
            gsSP2Triangles(0, 1, 2, 0x0, 0, 2, 3, 0x0),
            gsSPEndDisplayList(),
        };
        // Object C (like File Select save button):
        // Part 1 draws textured front, then sets trailing G_CC_SHADE + G_OFF after last triangle
        static const Gfx obj_c_button_front_dl[] = {
            gsDPPipeSync(),
            gsDPSetCombineMode(G_CC_DECALRGB, G_CC_DECALRGB),
            gsSPTexture(0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON),
            gsDPLoadTextureBlock(magenta_tex, G_IM_FMT_RGBA, G_IM_SIZ_16b, 2, 2, 0,
                                 G_TX_CLAMP, G_TX_CLAMP, 1, 1, G_TX_NOLOD, G_TX_NOLOD),
            gsSPVertex(quad_vtx, 4, 0),
            gsSP2Triangles(0, 1, 2, 0x0, 0, 2, 3, 0x0),
            gsSPTexture(0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_OFF),
            gsDPPipeSync(),
            gsDPSetCombineMode(G_CC_SHADE, G_CC_SHADE),
            gsSPEndDisplayList(),
        };
        // Part 2 (like dl_menu_save_button_fade_back): no gsDPSetCombineMode, relies on Part 1 trailing G_CC_SHADE
        static const Gfx obj_c_button_back_dl[] = {
            gsDPPipeSync(),
            gsSPLight(&stone_back_lights.l, 1),
            gsSPLight(&stone_back_lights.a, 2),
            gsSPVertex(quad_vtx, 4, 0),
            gsSP2Triangles(0, 1, 2, 0x0, 0, 2, 3, 0x0),
            gsSPEndDisplayList(),
        };

        float ortho[4][4], view_id[4][4], m_a[4][4], m_b[4][4], m_c1[4][4], m_c2[4][4];
        memset(ortho, 0, sizeof(ortho));
        ortho[0][0] = 1.0f / 100.0f;
        ortho[1][1] = 1.0f / 100.0f;
        ortho[2][2] = -1.0f / 200.0f;
        ortho[3][3] = 1.0f;
        make_identity(view_id);
        make_identity(m_a); m_a[3][0] = -60.0f;
        make_identity(m_b); m_b[3][0] =   0.0f;
        make_identity(m_c1); m_c1[3][0] = 60.0f; m_c1[3][1] = -40.0f;
        make_identity(m_c2); m_c2[3][0] = 60.0f; m_c2[3][1] =  40.0f;

        r_begin_frame(256, 256);
        rq_reset();
        rq_push_camera(view_id, ortho);
        rq_push_lights(&lights);
        rq_ml_begin();

        // Object A
        rq_clear_mesh_state();
        rq_push_static_mesh(obj_a_textured_dl, m_a, true, 1);
        rq_clear_mesh_state();

        // Object B (must NOT inherit Object A's G_CC_DECALRGB / magenta texture!)
        rq_clear_mesh_state();
        rq_push_static_mesh(obj_b_no_cc_star_dl, m_b, true, 1);
        rq_clear_mesh_state();

        // Object C (Part 2 MUST inherit Part 1's trailing G_CC_SHADE, rendering grey stone instead of magenta!)
        rq_clear_mesh_state();
        rq_push_static_mesh(obj_c_button_front_dl, m_c1, true, 1);
        rq_push_static_mesh(obj_c_button_back_dl, m_c2, true, 1);
        rq_clear_mesh_state();

        rq_ml_end();
        rq_execute();
        r_end_frame();
        assert(glGetError() == GL_NO_ERROR);

        uint8_t px_star[4] = {0}, px_back[4] = {0};
        // Object B at (0, 0) -> pixel (128, 128)
        glReadPixels(128, 128, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_star);
        // Object C Part 2 at (+60, +40) -> NDC (+0.6, +0.4) -> pixel (205, 179)
        glReadPixels(205, 179, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_back);
        printf("[INFO] Test 14: star=(%u,%u,%u) save_btn_back=(%u,%u,%u)\n",
               px_star[0], px_star[1], px_star[2], px_back[0], px_back[1], px_back[2]);
        // Star must be yellow (high R, high G, near-zero B), NOT magenta!
        assert(px_star[0] > 200 && px_star[1] > 180 && px_star[2] < 15);
        // Save button back must be neutral grey (R==G==B > 150), NOT magenta!
        assert(px_back[0] > 150 && px_back[1] > 150 && px_back[2] > 150);
        assert(abs((int)px_back[0] - (int)px_back[1]) < 5);
    }

    // 15. Frustum Culling (bounding sphere vs Gribb-Hartmann planes) + MSAA 4x check
    {
        float m_visible[4][4], m_off_frustum[4][4];
        make_identity(m_visible);
        make_identity(m_off_frustum);
        m_off_frustum[3][0] = 5000.0f; // far outside horizontal frustum

        r_set_msaa(4);
        r_begin_frame(640, 480);
        rq_reset();
        rq_push_camera(view, proj);
        rq_push_lights(&lights);
        rq_push_static_mesh(blue_coin_switch_seg8_dl_08000E08, m_visible, true, 1);
        rq_push_static_mesh(blue_coin_switch_seg8_dl_08000E08, m_off_frustum, true, 1);
        rq_execute();
        assert(rq_get_culled_count() == 1);
        rq_reset();
        r_end_frame();
        assert(glGetError() == GL_NO_ERROR);

        uint8_t px_vis[4] = {0};
        glReadPixels(320, 240, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_vis);
        assert(px_vis[0] > 0 || px_vis[1] > 0 || px_vis[2] > 0);
        printf("[INFO] Test 15: frustum culled=%u/2, MSAA 4x center=(%u,%u,%u)\n",
               1u, px_vis[0], px_vis[1], px_vis[2]);
    }

    // 16. Frame Interpolation (rq_commit_frame + rq_execute_ex at alpha=0.5 + teleport snap)
    {
        float ortho[4][4], view_id[4][4], m_prev[4][4], m_curr[4][4];
        memset(ortho, 0, sizeof(ortho));
        ortho[0][0] = 1.0f / 120.0f;
        ortho[1][1] = 1.0f / 120.0f;
        ortho[2][2] = -1.0f / 200.0f;
        ortho[3][3] = 1.0f;
        make_identity(view_id);
        make_identity(m_prev); m_prev[3][0] = -80.0f;
        make_identity(m_curr); m_curr[3][0] =  80.0f; // delta=160 (<500), midpoint is x=0!

        // Logic tick 1: object at x = -80
        rq_reset();
        rq_set_interp_scope(0x1001, 0x2001);
        rq_push_camera(view_id, ortho);
        rq_push_lights(&lights);
        rq_push_static_mesh(blue_coin_switch_seg8_dl_08000E08, m_prev, true, 1);
        rq_commit_frame();

        // Logic tick 2: object at x = +80
        rq_set_interp_scope(0x1001, 0x2001);
        rq_push_camera(view_id, ortho);
        rq_push_lights(&lights);
        rq_push_static_mesh(blue_coin_switch_seg8_dl_08000E08, m_curr, true, 1);
        rq_commit_frame();

        // Render at alpha = 0.5 -> object must appear at midpoint x = 0 (screen center 128,128)!
        r_begin_frame(256, 256);
        rq_execute_ex(0.5f);
        r_end_frame();
        assert(glGetError() == GL_NO_ERROR);

        uint8_t px_mid[4] = {0}, px_right[4] = {0};
        glReadPixels(128, 128, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_mid);
        // Right side x=+80 -> NDC +80/120 = +0.666 -> pixel x = 213 (should NOT be drawn there at alpha=0.5!)
        glReadPixels(213, 128, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_right);
        printf("[INFO] Test 16 (alpha=0.5): midpoint=(%u,%u,%u) curr_pos=(%u,%u,%u)\n",
               px_mid[0], px_mid[1], px_mid[2], px_right[0], px_right[1], px_right[2]);
        assert(px_mid[0] > 0 || px_mid[1] > 0 || px_mid[2] > 0);
        assert(px_right[0] == 0 && px_right[1] == 0 && px_right[2] == 0);
    }

    // 17. Explicit Dual-Subframe Piecewise Interpolation (prev -> mid -> curr)
    {
        float ortho[4][4], view_id[4][4], m_prev[4][4], m_mid[4][4], m_curr[4][4];
        memset(ortho, 0, sizeof(ortho));
        ortho[0][0] = 1.0f / 120.0f;
        ortho[1][1] = 1.0f / 120.0f;
        ortho[2][2] = -1.0f / 200.0f;
        ortho[3][3] = 1.0f;
        make_identity(view_id);
        // Non-collinear trajectory: prev=(0,-60), mid=(-60, 0), curr=(0, +60)
        // Linear midpoint of prev..curr would be (0,0), whereas explicit mid is (-60,0)!
        make_identity(m_prev); m_prev[3][1] = -60.0f;
        make_identity(m_mid);  m_mid[3][0]  = -60.0f;
        make_identity(m_curr); m_curr[3][1] =  60.0f;

        // Tick 1: prev
        rq_reset();
        rq_set_interp_scope(0x1002, 0x2002);
        rq_push_camera_pair(view_id, ortho, view_id, ortho);
        rq_push_lights(&lights);
        rq_push_static_mesh_pair(blue_coin_switch_seg8_dl_08000E08, m_prev, m_prev, true, 1);
        rq_commit_frame();

        // Tick 2: explicit mid (-60, 0) + curr (0, +60)
        rq_set_interp_scope(0x1002, 0x2002);
        rq_push_camera_pair(view_id, ortho, view_id, ortho);
        rq_push_lights(&lights);
        rq_push_static_mesh_pair(blue_coin_switch_seg8_dl_08000E08, m_mid, m_curr, true, 1);
        rq_commit_frame();

        // At alpha=0.5 -> must hit (-60, 0) => NDC (-0.5, 0) => pixel (64, 128), NOT (128, 128)!
        r_begin_frame(256, 256);
        rq_execute_ex(0.5f);
        r_end_frame();
        assert(glGetError() == GL_NO_ERROR);
        uint8_t px_explicit_mid[4] = {0}, px_center[4] = {0};
        glReadPixels(64, 128, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_explicit_mid);
        glReadPixels(128, 128, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_center);
        printf("[INFO] Test 17 (alpha=0.5): explicit_mid=(%u,%u,%u) linear_mid=(%u,%u,%u)\n",
               px_explicit_mid[0], px_explicit_mid[1], px_explicit_mid[2],
               px_center[0], px_center[1], px_center[2]);
        assert(px_explicit_mid[0] > 0 || px_explicit_mid[1] > 0 || px_explicit_mid[2] > 0);
        assert(px_center[0] == 0 && px_center[1] == 0 && px_center[2] == 0);

        // At alpha=0.25 -> halfway between prev(0,-60) and mid(-60,0) => (-30,-30) => NDC (-0.25,-0.25) => px (96,96)
        r_begin_frame(256, 256);
        rq_execute_ex(0.25f);
        r_end_frame();
        uint8_t px_q1[4] = {0};
        glReadPixels(96, 96, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_q1);
        assert(px_q1[0] > 0 || px_q1[1] > 0 || px_q1[2] > 0);

        // At alpha=0.75 -> halfway between mid(-60,0) and curr(0,+60) => (-30,+30) => NDC (-0.25,+0.25) => px (96,160)
        r_begin_frame(256, 256);
        rq_execute_ex(0.75f);
        r_end_frame();
        uint8_t px_q3[4] = {0};
        glReadPixels(96, 160, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_q3);
        assert(px_q3[0] > 0 || px_q3[1] > 0 || px_q3[2] > 0);
    }

    // 18. Mixed Explicit-Mid Frame + Uniform RQ_TARGET_BOTH Command Interpolation
    {
        float ortho[4][4], view_id[4][4], m_exp_prev[4][4], m_exp_mid[4][4], m_exp_curr[4][4];
        float m_uni_prev[4][4], m_uni_curr[4][4];
        memset(ortho, 0, sizeof(ortho));
        ortho[0][0] = 1.0f / 120.0f;
        ortho[1][1] = 1.0f / 120.0f;
        ortho[2][2] = -1.0f / 200.0f;
        ortho[3][3] = 1.0f;
        make_identity(view_id);

        // Explicit object activates mid->has_explicit_mid on the frame
        make_identity(m_exp_prev); m_exp_prev[3][1] = -80.0f;
        make_identity(m_exp_mid);  m_exp_mid[3][0]  = -80.0f;
        make_identity(m_exp_curr); m_exp_curr[3][1] = -80.0f;

        // Uniform (RQ_TARGET_BOTH) object (like Goddard Mario Head / HUD) moves x: -60 -> +60 at y=+60
        make_identity(m_uni_prev); m_uni_prev[3][0] = -60.0f; m_uni_prev[3][1] = 60.0f;
        make_identity(m_uni_curr); m_uni_curr[3][0] =  60.0f; m_uni_curr[3][1] = 60.0f;

        // Tick 1
        rq_reset();
        rq_push_camera(view_id, ortho);
        rq_push_lights(&lights);
        rq_set_interp_scope(0x1010, 0x2010);
        rq_push_static_mesh_pair(blue_coin_switch_seg8_dl_08000E08, m_exp_prev, m_exp_prev, true, 1);
        rq_set_interp_scope(0x1011, 0x2011);
        rq_push_static_mesh(blue_coin_switch_seg8_dl_08000E08, m_uni_prev, true, 1);
        rq_commit_frame();

        // Tick 2
        rq_push_camera(view_id, ortho);
        rq_push_lights(&lights);
        rq_set_interp_scope(0x1010, 0x2010);
        rq_push_static_mesh_pair(blue_coin_switch_seg8_dl_08000E08, m_exp_mid, m_exp_curr, true, 1);
        rq_set_interp_scope(0x1011, 0x2011);
        rq_push_static_mesh(blue_coin_switch_seg8_dl_08000E08, m_uni_curr, true, 1);
        rq_commit_frame();

        // At alpha=0.5 -> uniform object must be at x=0, y=60 => pixel (128, 192), NOT stuck at x=+60 (192, 192)!
        r_begin_frame(256, 256);
        rq_execute_ex(0.5f);
        r_end_frame();
        assert(glGetError() == GL_NO_ERROR);
        uint8_t px_uni_mid[4] = {0}, px_uni_curr[4] = {0};
        glReadPixels(128, 192, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_uni_mid);
        glReadPixels(192, 192, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_uni_curr);
        printf("[INFO] Test 18 (mixed alpha=0.5): uniform_mid=(%u,%u,%u) curr_pos=(%u,%u,%u)\n",
               px_uni_mid[0], px_uni_mid[1], px_uni_mid[2],
               px_uni_curr[0], px_uni_curr[1], px_uni_curr[2]);
        assert(px_uni_mid[0] > 0 || px_uni_mid[1] > 0 || px_uni_mid[2] > 0);
        assert(px_uni_curr[0] == 0 && px_uni_curr[1] == 0 && px_uni_curr[2] == 0);

        // At alpha=0.75 -> uniform object must be at x=+30, y=60 => NDC +0.25 => pixel (160, 192)
        r_begin_frame(256, 256);
        rq_execute_ex(0.75f);
        r_end_frame();
        uint8_t px_uni_q3[4] = {0};
        glReadPixels(160, 192, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_uni_q3);
        assert(px_uni_q3[0] > 0 || px_uni_q3[1] > 0 || px_uni_q3[2] > 0);
    }

    // 19. Goomba Clamped Border Sampling (No Mipmap Bleed of Interior Eyes into Out-of-Range UVs)
    {
        uint8_t face_rgba16[32 * 32 * 2];
        // Border ring (row/col 0 and 31) = brown (20,9,0,1) -> 0xA241; interior = pure white 0xFFFF
        for (int y = 0; y < 32; y++) {
            for (int x = 0; x < 32; x++) {
                uint16_t texel = (x == 0 || x == 31 || y == 0 || y == 31) ? 0xA241u : 0xFFFFu;
                face_rgba16[(y * 32 + x) * 2 + 0] = (uint8_t)(texel >> 8);
                face_rgba16[(y * 32 + x) * 2 + 1] = (uint8_t)(texel & 0xFF);
            }
        }
        GPUTexture *goomba_tex = r_upload_texture_n64(face_rgba16, G_IM_FMT_RGBA, G_IM_SIZ_16b,
                                                      32, 32, NULL, G_TX_CLAMP, G_TX_CLAMP, true);
        assert(goomba_tex != NULL);

        float ortho[4][4], view_id[4][4], m_id[4][4];
        memset(ortho, 0, sizeof(ortho));
        ortho[0][0] = 1.0f; ortho[1][1] = 1.0f; ortho[2][2] = -0.1f; ortho[3][3] = 1.0f;
        make_identity(view_id);
        make_identity(m_id);

        Gfx cc_mod = gsDPSetCombineMode(G_CC_MODULATERGB, G_CC_MODULATERGB);
        StaticMaterial gmat;
        memset(&gmat, 0, sizeof(gmat));
        gmat.cc_w0 = (uint32_t)cc_mod.words.w0;
        gmat.cc_w1 = (uint32_t)cc_mod.words.w1;
        gmat.geometry_mode = G_SHADE | G_SHADING_SMOOTH;
        gmat.other_mode_l = G_RM_OPA_SURF;
        memset(gmat.env_color, 255, 4);

        // Large triangle spanning steep out-of-range clamped UVs [-108..-1] x [0..47]
        RenderVertex gv[3];
        memset(gv, 0, sizeof(gv));
        for (int k = 0; k < 3; k++) {
            gv[k].pos[2] = -2.0f;
            gv[k].color_or_normal[0] = 1.0f;
            gv[k].color_or_normal[1] = 1.0f;
            gv[k].color_or_normal[2] = 1.0f;
            gv[k].color_or_normal[3] = 1.0f;
        }
        gv[0].pos[0] = -1.0f; gv[0].pos[1] = -1.0f; gv[0].uv[0] = -108.0f; gv[0].uv[1] = 0.0f;
        gv[1].pos[0] =  1.0f; gv[1].pos[1] = -1.0f; gv[1].uv[0] =   -1.0f; gv[1].uv[1] = 47.0f;
        gv[2].pos[0] =  0.0f; gv[2].pos[1] =  1.0f; gv[2].uv[0] =  -50.0f; gv[2].uv[1] = 20.0f;

        for (uint32_t fmode = 1; fmode <= 2; fmode++) {
            r_set_filter_mode(fmode);
            r_begin_frame(128, 128);
            r_set_camera(view_id, ortho);
            r_draw_dynamic_tris_tex(gv, 3, &gmat, goomba_tex, m_id, false);
            r_end_frame();
            assert(glGetError() == GL_NO_ERROR);
            uint8_t px_back[4] = {0};
            glReadPixels(64, 48, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_back);
            printf("[INFO] Test 19 Goomba clamped back (filter=%u): (%u,%u,%u)\n",
                   fmode, px_back[0], px_back[1], px_back[2]);
            assert(px_back[0] >= 155 && px_back[0] <= 175);
            assert(px_back[1] >= 65  && px_back[1] <= 85);
            assert(px_back[2] <= 5); // Must NOT bleed white eye/blue channel into border!
        }
        r_set_filter_mode(2);
        r_free_texture(goomba_tex);
    }

    // 20. 2D IA4 Text Rendering: G_CC_FADEA env_color + Per-Target Matrix/Env Interpolation
    {
        // Solid 16x8 IA4 glyph (0xFF nibbles => intensity=7 -> 255, alpha=1 -> 255)
        uint8_t ia4_glyph[16 * 8 / 2];
        memset(ia4_glyph, 0xFF, sizeof(ia4_glyph));

        RenderVertex tverts[6] = {
            {{0.0f,  0.0f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, { 0.0f, 8.0f}},
            {{8.0f,  0.0f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, { 0.0f, 0.0f}},
            {{8.0f, 16.0f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {15.0f, 0.0f}},
            {{0.0f,  0.0f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, { 0.0f, 8.0f}},
            {{8.0f, 16.0f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {15.0f, 0.0f}},
            {{0.0f, 16.0f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {15.0f, 8.0f}},
        };
        StaticMaterial tmat;
        memset(&tmat, 0, sizeof(tmat));
        const Gfx cc_fadea = gsDPSetCombineMode(G_CC_FADEA, G_CC_FADEA);
        tmat.cc_w0 = (uint32_t)cc_fadea.words.w0;
        tmat.cc_w1 = (uint32_t)cc_fadea.words.w1;
        tmat.other_mode_l = G_RM_XLU_SURF;
        memset(tmat.env_color, 255, 4);

        // Tick 1: position (156, 100), env=(20, 60, 220, 255)
        rq_reset();
        rq_2d_mtx_identity();
        rq_2d_mtx_translate(false, 156.0f, 100.0f, 0.0f);
        rq_2d_set_env_color(20, 60, 220, 255);
        rq_push_dynamic_tris_2d(tverts, 6, &tmat, NULL, ia4_glyph,
                                G_IM_FMT_IA, G_IM_SIZ_4b, 16, 8, G_TX_CLAMP, G_TX_CLAMP, false);
        rq_commit_frame();

        // Tick 2: MID=(156, 112) env=(120, 60, 120, 255), CURR=(156, 124) env=(220, 60, 20, 255)
        rq_2d_mtx_identity();
        rq_set_target_mask(RQ_TARGET_MID);
        rq_2d_mtx_translate(false, 156.0f, 112.0f, 0.0f);
        rq_2d_set_env_color(120, 60, 120, 255);
        rq_set_target_mask(RQ_TARGET_CURR);
        rq_2d_mtx_translate(false, 156.0f, 124.0f, 0.0f);
        rq_2d_set_env_color(220, 60, 20, 255);
        rq_set_target_mask(RQ_TARGET_BOTH);
        rq_push_dynamic_tris_2d(tverts, 6, &tmat, NULL, ia4_glyph,
                                G_IM_FMT_IA, G_IM_SIZ_4b, 16, 8, G_TX_CLAMP, G_TX_CLAMP, false);
        rq_commit_frame();

        // At alpha=0.5 (subframe MID), glyph must be centered around (160, 120) -> px(128, 128) with env ~(120,60,120)
        r_begin_frame(256, 256);
        rq_execute_2d_ex(0.5f);
        r_end_frame();
        assert(glGetError() == GL_NO_ERROR);
        uint8_t px_txt_mid[4] = {0}, px_txt_curr[4] = {0};
        glReadPixels(128, 128, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_txt_mid);
        // Check curr-only position at y=132 -> screen y ~ 140 => glyph should NOT be there yet at alpha=0.5
        glReadPixels(128, 142, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_txt_curr);
        printf("[INFO] Test 20 2D text (alpha=0.5): mid_rgb=(%u,%u,%u) curr_rgb=(%u,%u,%u)\n",
               px_txt_mid[0], px_txt_mid[1], px_txt_mid[2],
               px_txt_curr[0], px_txt_curr[1], px_txt_curr[2]);
        assert(px_txt_mid[0] >= 110 && px_txt_mid[0] <= 130);
        assert(px_txt_mid[1] >= 50  && px_txt_mid[1] <= 70);
        assert(px_txt_mid[2] >= 110 && px_txt_mid[2] <= 130);
        assert(px_txt_curr[0] == 0 && px_txt_curr[2] == 0);

        // At alpha=1.0 (CURR), glyph must be red (220, 60, 20) at y=140
        r_begin_frame(256, 256);
        rq_execute_2d_ex(1.0f);
        r_end_frame();
        glReadPixels(128, 142, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_txt_curr);
        assert(px_txt_curr[0] >= 210 && px_txt_curr[2] <= 30);
    }

    // 21. 3D G_TX_WRAP Texel-Center Alignment (No Top/Bottom Row Bleed at v=0 or v=31)
    {
        uint8_t wrap_rgba16[32 * 32 * 2];
        for (int y = 0; y < 32; y++) {
            for (int x = 0; x < 32; x++) {
                // Row 0 = pure red (0xF801), Row 31 = pure blue (0x003F), middle = green (0x07C1)
                uint16_t texel = (y == 0) ? 0xF801u : ((y == 31) ? 0x003Fu : 0x07C1u);
                wrap_rgba16[(y * 32 + x) * 2 + 0] = (uint8_t)(texel >> 8);
                wrap_rgba16[(y * 32 + x) * 2 + 1] = (uint8_t)(texel & 0xFF);
            }
        }
        StaticVertex wv[4] = {
            {{-1, -1, -2}, {0, 0}, {255, 255, 255, 255}},
            {{ 1, -1, -2}, {0, 0}, {255, 255, 255, 255}},
            {{ 1,  1, -2}, {0, 0}, {255, 255, 255, 255}},
            {{-1,  1, -2}, {0, 0}, {255, 255, 255, 255}},
        };
        uint32_t wi[6] = {0, 1, 2, 0, 2, 3};
        StaticSubMesh wsub = {0, 6, {0}};
        Gfx cc_mod = gsDPSetCombineMode(G_CC_MODULATERGB, G_CC_MODULATERGB);
        wsub.material.cc_w0 = (uint32_t)cc_mod.words.w0;
        wsub.material.cc_w1 = (uint32_t)cc_mod.words.w1;
        wsub.material.geometry_mode = G_SHADE | G_SHADING_SMOOTH;
        wsub.material.other_mode_l = G_RM_OPA_SURF;
        wsub.material.tex_scale_s = 0xFFFFu;
        wsub.material.tex_scale_t = 0xFFFFu;
        wsub.material.tex_on = true;
        wsub.material.tex_addr = wrap_rgba16;
        wsub.material.tex_fmt = G_IM_FMT_RGBA;
        wsub.material.tex_siz = G_IM_SIZ_16b;
        wsub.material.tex_width = 32;
        wsub.material.tex_height = 32;
        wsub.material.tex_cms = G_TX_WRAP;
        wsub.material.tex_cmt = G_TX_WRAP;
        wsub.material.state_flags = 0x80000005u;
        memset(wsub.material.env_color, 255, 4);

        StaticMesh wmesh = {wv, 4, wi, 6, &wsub, 1, {0, 0, -2}, 2.0f};
        GPUMesh *gpu_w = r_upload_static_mesh(&wmesh);
        assert(gpu_w != NULL);

        float ortho[4][4], view_id[4][4], m_id[4][4];
        memset(ortho, 0, sizeof(ortho));
        ortho[0][0] = 1.0f; ortho[1][1] = 1.0f; ortho[2][2] = -0.1f; ortho[3][3] = 1.0f;
        make_identity(view_id);
        make_identity(m_id);

        for (uint32_t fmode = 0; fmode <= 2; fmode++) {
            r_set_filter_mode(fmode);
            r_begin_frame(64, 64);
            r_set_camera(view_id, ortho);
            r_draw_static_mesh(gpu_w, m_id);
            r_end_frame();
            assert(glGetError() == GL_NO_ERROR);
            uint8_t px_top[4] = {0};
            glReadPixels(32, 32, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px_top);
            printf("[INFO] Test 21 wrap v=0 (filter=%u): (%u,%u,%u)\n",
                   fmode, px_top[0], px_top[1], px_top[2]);
            assert(px_top[0] >= 250 && px_top[1] <= 5 && px_top[2] <= 5);
        }
        r_set_filter_mode(2);
        r_free_static_mesh(gpu_w);
    }

    // 22. Heavy Gameplay Frame-Time Benchmark (400 3D static + 60 3D dyn + 120 2D quads/tris)
    {
        static uint8_t bench_rgba16[16 * 16 * 2];
        static uint8_t bench_ia4[16 * 8 / 2];
        for (int i = 0; i < 16 * 16; i++) {
            bench_rgba16[i * 2 + 0] = 0x84;
            bench_rgba16[i * 2 + 1] = 0x21;
        }
        memset(bench_ia4, 0xFF, sizeof(bench_ia4));

        rq_reset();
        bench_push_tick(0, &lights, bench_rgba16, bench_ia4);
        bench_push_tick(1, &lights, bench_rgba16, bench_ia4);

        // 2 warmup frames
        for (int w = 0; w < 2; w++) {
            float alpha = (w & 1) ? 0.75f : 0.25f;
            r_begin_frame(640, 480);
            rq_execute_ex(alpha);
            rq_execute_2d_ex(alpha);
            r_end_frame();
        }
        assert(glGetError() == GL_NO_ERROR);

        Uint64 t0 = SDL_GetPerformanceCounter();
        for (int f = 0; f < 30; f++) {
            if (f > 0 && (f & 1) == 0) {
                bench_push_tick(2 + (f / 2), &lights, bench_rgba16, bench_ia4);
            }
            float alpha = (f & 1) ? 0.75f : 0.25f;
            r_begin_frame(640, 480);
            rq_execute_ex(alpha);
            rq_execute_2d_ex(alpha);
            r_end_frame();
        }
        Uint64 t1 = SDL_GetPerformanceCounter();
        assert(glGetError() == GL_NO_ERROR);

        double total_us = ((double)(t1 - t0) / (double)SDL_GetPerformanceFrequency()) * 1000000.0;
        double avg_us = total_us / 30.0;
        printf("[BENCH] Test 22 heavy frame avg: %.1f us/frame (FPS_equiv=%.1f)\n",
               avg_us, 1000000.0 / avg_us);
    }

    mesh_cache_shutdown();

    r_shutdown();
    SDL_GL_DeleteContext(ctx);
    SDL_DestroyWindow(wnd);
    SDL_Quit();

    printf("[PASS] OpenGL 3.3 Core renderer_api integration test PASSED (0 GL errors)!\n");
    return 0;
}
