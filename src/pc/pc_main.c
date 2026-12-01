#include <stdlib.h>
#include <stdio.h>
#include <math.h>

#ifdef TARGET_WEB
#include <emscripten.h>
#include <emscripten/html5.h>
#endif

#include "sm64.h"

#include "game/memory.h"
#include "audio/external.h"

#include "gfx/gfx.h"

#include "audio/audio_api.h"
#include "audio/audio_sdl.h"
#include "audio/audio_null.h"

#include "pc_main.h"
#include "cliopts.h"
#include "configfile.h"
#include "perf_profiler.h"
#include "controller/controller_api.h"
#include "controller/controller_keyboard.h"
#include "fs/fs.h"

#include "game/game_init.h"
#include "game/main.h"
#include "game/thread6.h"

#ifdef DISCORDRPC
#include "pc/discord/discordrpc.h"
#endif

OSMesg D_80339BEC;
OSMesgQueue gSIEventMesgQueue;

s8 gResetTimer;
s8 D_8032C648;
s8 gDebugLevelSelect;
s8 gShowProfiler;
s8 gShowDebugText;

s32 gRumblePakPfs;
struct RumbleData gRumbleDataQueue[3];
struct StructSH8031D9B0 gCurrRumbleSettings;

static struct AudioAPI *audio_api;
static struct GfxWindowManagerAPI *wm_api;

extern void thread5_game_loop(void *arg);
extern void create_next_audio_buffer(s16 *samples, u32 num_samples);
extern s16 gCurrLevelNum;
void game_loop_one_iteration(void);

void dispatch_audio_sptask(struct SPTask *spTask) {
}

void set_vblank_handler(s32 index, struct VblankHandler *handler, OSMesgQueue *queue, OSMesg *msg) {
}

static bool inited = false;

#include "game/display.h" // for gGlobalTimer
void send_display_list(struct SPTask *spTask) {
    if (!inited) return;
    (void)spTask;
    rq_commit_frame();
}

#ifdef VERSION_EU
#define SAMPLES_HIGH 656
#define SAMPLES_LOW 640
#define LOGIC_FRAMERATE 25.0
#else
#define SAMPLES_HIGH 544
#define SAMPLES_LOW 528
#define LOGIC_FRAMERATE 30.0
#endif

static void run_one_logic_tick(void) {
    g_perf_cur.had_logic_tick = 1;
    uint64_t t0 = perf_now_ticks();
    const f32 master_mod = (f32)configMasterVolume / 127.0f;
    set_sequence_player_volume(SEQ_PLAYER_LEVEL, (f32)configMusicVolume / 127.0f * master_mod);
    set_sequence_player_volume(SEQ_PLAYER_SFX, (f32)configSfxVolume / 127.0f * master_mod);
    set_sequence_player_volume(SEQ_PLAYER_ENV, (f32)configEnvVolume / 127.0f * master_mod);

    game_loop_one_iteration();
    thread6_rumble_loop(NULL);
    uint64_t t1 = perf_now_ticks();
    g_perf_ticks_logic += (t1 - t0);

    int samples_left = audio_api->buffered();
    u32 num_audio_samples = samples_left < audio_api->get_desired_buffered() ? SAMPLES_HIGH : SAMPLES_LOW;
    s16 audio_buffer[SAMPLES_HIGH * 2 * 2];
    for (int i = 0; i < 2; i++) {
        create_next_audio_buffer(audio_buffer + i * (num_audio_samples * 2), num_audio_samples);
    }

    audio_api->play((u8 *)audio_buffer, 2 * num_audio_samples * 4);
    g_perf_ticks_audio += (perf_now_ticks() - t1);
}

void produce_one_frame(void) {
    static double s_last_time = -1.0;
    static double s_accum = 0.0;
    const double logic_dt = 1.0 / LOGIC_FRAMERATE;

    perf_profiler_begin_frame();
    uint64_t t_ev0 = perf_now_ticks();
    gfx_start_frame();
    g_perf_cur.events_us = perf_ticks_to_us(perf_now_ticks() - t_ev0);

    if (!configInterpolation) {
        s_last_time = -1.0;
        s_accum = 0.0;
        run_one_logic_tick();
        gfx_render_frame_ex(1.0f);
        gfx_end_frame();
        perf_profiler_end_frame(gCurrLevelNum, (uint16_t)gfx_current_dimensions.width,
                                (uint16_t)gfx_current_dimensions.height, (uint8_t)configMSAA,
                                (uint8_t)configFiltering, (uint8_t)configInterpFps,
                                (uint8_t)configWindow.vsync);
        return;
    }

    double now = (wm_api && wm_api->get_time) ? wm_api->get_time() : 0.0;
    if (now <= 0.0) {
        run_one_logic_tick();
        gfx_render_frame_ex(1.0f);
        gfx_end_frame();
        perf_profiler_end_frame(gCurrLevelNum, (uint16_t)gfx_current_dimensions.width,
                                (uint16_t)gfx_current_dimensions.height, (uint8_t)configMSAA,
                                (uint8_t)configFiltering, (uint8_t)configInterpFps,
                                (uint8_t)configWindow.vsync);
        return;
    }

    if (s_last_time < 0.0) {
        s_last_time = now;
        s_accum = logic_dt;
    } else {
        double dt = now - s_last_time;
        s_last_time = now;
        if (dt < 0.0) dt = 0.0;
        if (dt > 0.25) dt = 0.25;
        s_accum += dt;
    }

    int ticks = 0;
    while (s_accum >= logic_dt && ticks < 3) {
        s_accum -= logic_dt;
        run_one_logic_tick();
        ticks++;
    }
    if (ticks == 3 && s_accum > logic_dt) {
        s_accum = fmod(s_accum, logic_dt);
    }

    float alpha = (float)(s_accum / logic_dt);
    if (alpha < 0.0f) alpha = 0.0f;
    if (alpha > 1.0f) alpha = 1.0f;

    gfx_render_frame_ex(alpha);
    gfx_end_frame();
    perf_profiler_end_frame(gCurrLevelNum, (uint16_t)gfx_current_dimensions.width,
                            (uint16_t)gfx_current_dimensions.height, (uint8_t)configMSAA,
                            (uint8_t)configFiltering, (uint8_t)configInterpFps,
                            (uint8_t)configWindow.vsync);
}

void audio_shutdown(void) {
    if (audio_api) {
        if (audio_api->shutdown) audio_api->shutdown();
        audio_api = NULL;
    }
}

void game_deinit(void) {
    perf_profiler_shutdown();
#ifdef DISCORDRPC
    discord_shutdown();
#endif
    configfile_save(configfile_name());
    controller_shutdown();
    audio_shutdown();
    gfx_shutdown();
    inited = false;
}

void game_exit(void) {
    game_deinit();
#ifndef TARGET_WEB
    exit(0);
#endif
}

#ifdef TARGET_WEB
static void em_main_loop(void) {
}

static void request_anim_frame(void (*func)(double time)) {
    EM_ASM(requestAnimationFrame(function(time) {
        dynCall("vd", $0, [time]);
    }), func);
}

static void on_anim_frame(double time) {
    static double target_time;

    time *= 0.03; // milliseconds to frame count (33.333 ms -> 1)

    if (time >= target_time + 10.0) {
        // We are lagging 10 frames behind, probably due to coming back after inactivity,
        // so reset, with a small margin to avoid potential jitter later.
        target_time = time - 0.010;
    }

    for (int i = 0; i < 2; i++) {
        // If refresh rate is 15 Hz or something we might need to generate two frames
        if (time >= target_time) {
            produce_one_frame();
            target_time = target_time + 1.0;
        }
    }

    if (inited) // only continue if the init flag is still set
        request_anim_frame(on_anim_frame);
}
#endif

void main_func(void) {
    const char *gamedir = gCLIOpts.GameDir[0] ? gCLIOpts.GameDir : FS_BASEDIR;
    const char *userpath = gCLIOpts.SavePath[0] ? gCLIOpts.SavePath : sys_user_path();
    fs_init(sys_ropaths, gamedir, userpath);

    configfile_load(configfile_name());

    if (gCLIOpts.FullScreen == 1)
        configWindow.fullscreen = true;
    else if (gCLIOpts.FullScreen == 2)
        configWindow.fullscreen = false;

    const size_t poolsize = gCLIOpts.PoolSize ? gCLIOpts.PoolSize : DEFAULT_POOL_SIZE;
    u64 *pool = malloc(poolsize);
    if (!pool) sys_fatal("Could not alloc %u bytes for main pool.\n", poolsize);
    main_pool_init(pool, pool + poolsize / sizeof(pool[0]));
    gEffectsMemoryPool = mem_pool_init(0x4000, MEMORY_POOL_LEFT);

    wm_api = &gfx_sdl;
#ifdef RAPI_D3D11
    #define RAPI_NAME "Direct3D 11"
#else
    #define RAPI_NAME "OpenGL 3.3 Core"
#endif

    char window_title[96] =
    "Neo-SM64 (" RAPI_NAME ")"
    #ifdef NIGHTLY
    " nightly " GIT_HASH
    #endif
    ;

    gfx_init(wm_api, NULL, window_title);
    perf_profiler_set_enabled(gCLIOpts.Profile != 0);
    perf_profiler_init();
    wm_api->set_keyboard_callbacks(keyboard_on_key_down, keyboard_on_key_up, keyboard_on_all_keys_up);

    #if defined(AAPI_SDL1) || defined(AAPI_SDL2)
    if (audio_api == NULL && audio_sdl.init()) 
        audio_api = &audio_sdl;
    #endif

    if (audio_api == NULL) {
        audio_api = &audio_null;
    }

    audio_init();
    sound_init();

    thread5_game_loop(NULL);

    inited = true;

#ifdef EXTERNAL_DATA
    // precache data if needed
    if (configPrecacheRes) {
        fprintf(stdout, "precaching data\n");
        fflush(stdout);
        gfx_precache_textures();
    }
#endif

#ifdef DISCORDRPC
    discord_init();
#endif

#ifdef TARGET_WEB
    emscripten_set_main_loop(em_main_loop, 0, 0);
    request_anim_frame(on_anim_frame);
#else
    while (true) {
        wm_api->main_loop(produce_one_frame);
#ifdef DISCORDRPC
        discord_update_rich_presence();
#endif
    }
#endif
}

int main(int argc, char *argv[]) {
    parse_cli_opts(argc, argv);
    main_func();
    return 0;
}
