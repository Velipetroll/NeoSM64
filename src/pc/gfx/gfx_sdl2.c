#ifdef WAPI_SDL2

#include <SDL2/SDL.h>
#ifdef RAPI_GL33
#include <SDL2/SDL_opengl.h>
#endif

#include <stdint.h>
#include <stdio.h>
#include <unistd.h>
#ifdef _WIN32
# ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
# endif
# include <windows.h>
# include <mmsystem.h>
#endif

#include "gfx.h"
#include "../pc_main.h"
#include "../configfile.h"
#include "../cliopts.h"
#include "../perf_profiler.h"

#include "src/pc/controller/controller_keyboard.h"

// TODO: figure out if this shit even works
#ifdef VERSION_EU
# define FRAMERATE 25
#else
# define FRAMERATE 30
#endif

static SDL_Window *wnd;
#ifdef RAPI_GL33
static SDL_GLContext ctx = NULL;
#endif
static int inverted_scancode_table[512];
static uint32_t cached_drawable_w = 0;
static uint32_t cached_drawable_h = 0;

static kb_callback_t kb_key_down = NULL;
static kb_callback_t kb_key_up = NULL;
static void (*kb_all_keys_up)(void) = NULL;

// whether to use timer for frame control
static bool use_timer = true;
// time between consequtive game frames, in perf counter ticks
static double frame_rate = 0.0; // set in init()
// time in which a frame began, in perf counter ticks
static double frame_time = 0.0; // updated in start_frame()
// GetPerformanceFrequency
static double perf_freq = 0.0;
static uint64_t perf_freq_u64 = 0;
static uint64_t frame_time_u64 = 0;

const SDL_Scancode windows_scancode_table[] = {
  /*  0                        1                            2                         3                            4                     5                            6                            7  */
  /*  8                        9                            A                         B                            C                     D                            E                            F  */
  SDL_SCANCODE_UNKNOWN,        SDL_SCANCODE_ESCAPE,         SDL_SCANCODE_1,           SDL_SCANCODE_2,              SDL_SCANCODE_3,       SDL_SCANCODE_4,              SDL_SCANCODE_5,              SDL_SCANCODE_6,          /* 0 */
  SDL_SCANCODE_7,              SDL_SCANCODE_8,              SDL_SCANCODE_9,           SDL_SCANCODE_0,              SDL_SCANCODE_MINUS,   SDL_SCANCODE_EQUALS,         SDL_SCANCODE_BACKSPACE,      SDL_SCANCODE_TAB,        /* 0 */

  SDL_SCANCODE_Q,              SDL_SCANCODE_W,              SDL_SCANCODE_E,           SDL_SCANCODE_R,              SDL_SCANCODE_T,       SDL_SCANCODE_Y,              SDL_SCANCODE_U,              SDL_SCANCODE_I,          /* 1 */
  SDL_SCANCODE_O,              SDL_SCANCODE_P,              SDL_SCANCODE_LEFTBRACKET, SDL_SCANCODE_RIGHTBRACKET,   SDL_SCANCODE_RETURN,  SDL_SCANCODE_LCTRL,          SDL_SCANCODE_A,              SDL_SCANCODE_S,          /* 1 */

  SDL_SCANCODE_D,              SDL_SCANCODE_F,              SDL_SCANCODE_G,           SDL_SCANCODE_H,              SDL_SCANCODE_J,       SDL_SCANCODE_K,              SDL_SCANCODE_L,              SDL_SCANCODE_SEMICOLON,  /* 2 */
  SDL_SCANCODE_APOSTROPHE,     SDL_SCANCODE_GRAVE,          SDL_SCANCODE_LSHIFT,      SDL_SCANCODE_BACKSLASH,      SDL_SCANCODE_Z,       SDL_SCANCODE_X,              SDL_SCANCODE_C,              SDL_SCANCODE_V,          /* 2 */

  SDL_SCANCODE_B,              SDL_SCANCODE_N,              SDL_SCANCODE_M,           SDL_SCANCODE_COMMA,          SDL_SCANCODE_PERIOD,  SDL_SCANCODE_SLASH,          SDL_SCANCODE_RSHIFT,         SDL_SCANCODE_PRINTSCREEN,/* 3 */
  SDL_SCANCODE_LALT,           SDL_SCANCODE_SPACE,          SDL_SCANCODE_CAPSLOCK,    SDL_SCANCODE_F1,             SDL_SCANCODE_F2,      SDL_SCANCODE_F3,             SDL_SCANCODE_F4,             SDL_SCANCODE_F5,         /* 3 */

  SDL_SCANCODE_F6,             SDL_SCANCODE_F7,             SDL_SCANCODE_F8,          SDL_SCANCODE_F9,             SDL_SCANCODE_F10,     SDL_SCANCODE_NUMLOCKCLEAR,   SDL_SCANCODE_SCROLLLOCK,     SDL_SCANCODE_HOME,       /* 4 */
  SDL_SCANCODE_UP,             SDL_SCANCODE_PAGEUP,         SDL_SCANCODE_KP_MINUS,    SDL_SCANCODE_LEFT,           SDL_SCANCODE_KP_5,    SDL_SCANCODE_RIGHT,          SDL_SCANCODE_KP_PLUS,        SDL_SCANCODE_END,        /* 4 */

  SDL_SCANCODE_DOWN,           SDL_SCANCODE_PAGEDOWN,       SDL_SCANCODE_INSERT,      SDL_SCANCODE_DELETE,         SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,        SDL_SCANCODE_NONUSBACKSLASH, SDL_SCANCODE_F11,        /* 5 */
  SDL_SCANCODE_F12,            SDL_SCANCODE_PAUSE,          SDL_SCANCODE_UNKNOWN,     SDL_SCANCODE_LGUI,           SDL_SCANCODE_RGUI,    SDL_SCANCODE_APPLICATION,    SDL_SCANCODE_UNKNOWN,        SDL_SCANCODE_UNKNOWN,    /* 5 */

  SDL_SCANCODE_UNKNOWN,        SDL_SCANCODE_UNKNOWN,        SDL_SCANCODE_UNKNOWN,     SDL_SCANCODE_UNKNOWN,        SDL_SCANCODE_F13,     SDL_SCANCODE_F14,            SDL_SCANCODE_F15,            SDL_SCANCODE_F16,        /* 6 */
  SDL_SCANCODE_F17,            SDL_SCANCODE_F18,            SDL_SCANCODE_F19,         SDL_SCANCODE_UNKNOWN,        SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,        SDL_SCANCODE_UNKNOWN,        SDL_SCANCODE_UNKNOWN,    /* 6 */

  SDL_SCANCODE_INTERNATIONAL2, SDL_SCANCODE_UNKNOWN,        SDL_SCANCODE_UNKNOWN,     SDL_SCANCODE_INTERNATIONAL1, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,        SDL_SCANCODE_UNKNOWN,        SDL_SCANCODE_UNKNOWN,    /* 7 */
  SDL_SCANCODE_UNKNOWN,        SDL_SCANCODE_INTERNATIONAL4, SDL_SCANCODE_UNKNOWN,     SDL_SCANCODE_INTERNATIONAL5, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_INTERNATIONAL3, SDL_SCANCODE_UNKNOWN,        SDL_SCANCODE_UNKNOWN     /* 7 */
};

const SDL_Scancode scancode_rmapping_extended[][2] = {
    {SDL_SCANCODE_KP_ENTER, SDL_SCANCODE_RETURN},
    {SDL_SCANCODE_RALT, SDL_SCANCODE_LALT},
    {SDL_SCANCODE_RCTRL, SDL_SCANCODE_LCTRL},
    {SDL_SCANCODE_KP_DIVIDE, SDL_SCANCODE_SLASH},
    //{SDL_SCANCODE_KP_PLUS, SDL_SCANCODE_CAPSLOCK}
};

const SDL_Scancode scancode_rmapping_nonextended[][2] = {
    {SDL_SCANCODE_KP_7, SDL_SCANCODE_HOME},
    {SDL_SCANCODE_KP_8, SDL_SCANCODE_UP},
    {SDL_SCANCODE_KP_9, SDL_SCANCODE_PAGEUP},
    {SDL_SCANCODE_KP_4, SDL_SCANCODE_LEFT},
    {SDL_SCANCODE_KP_6, SDL_SCANCODE_RIGHT},
    {SDL_SCANCODE_KP_1, SDL_SCANCODE_END},
    {SDL_SCANCODE_KP_2, SDL_SCANCODE_DOWN},
    {SDL_SCANCODE_KP_3, SDL_SCANCODE_PAGEDOWN},
    {SDL_SCANCODE_KP_0, SDL_SCANCODE_INSERT},
    {SDL_SCANCODE_KP_PERIOD, SDL_SCANCODE_DELETE},
    {SDL_SCANCODE_KP_MULTIPLY, SDL_SCANCODE_PRINTSCREEN}
};

#define IS_FULLSCREEN() ((SDL_GetWindowFlags(wnd) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0)

static void gfx_sdl_set_fullscreen(void) {
    if (configWindow.reset)
        configWindow.fullscreen = false;
    if (configWindow.fullscreen == IS_FULLSCREEN())
        return;
    if (configWindow.fullscreen) {
        SDL_SetWindowFullscreen(wnd, SDL_WINDOW_FULLSCREEN_DESKTOP);
        SDL_ShowCursor(SDL_DISABLE);
    } else {
        SDL_SetWindowFullscreen(wnd, 0);
        SDL_ShowCursor(SDL_ENABLE);
        configWindow.exiting_fullscreen = true;
    }
#ifdef RAPI_GL33
    SDL_GL_SetSwapInterval(configWindow.vsync);
#endif
}

static void gfx_sdl_refresh_dimensions(void) {
    if (!wnd) return;
    int w = 0, h = 0;
#ifdef RAPI_GL33
    SDL_GL_GetDrawableSize(wnd, &w, &h);
#endif
    if (w <= 0 || h <= 0) {
        SDL_GetWindowSize(wnd, &w, &h);
    }
    if (w > 0 && h > 0) {
        cached_drawable_w = (uint32_t)w;
        cached_drawable_h = (uint32_t)h;
    }
}

static void gfx_sdl_reset_dimension_and_pos(void) {
    if (configWindow.exiting_fullscreen)
        configWindow.exiting_fullscreen = false;

    if (configWindow.reset) {
        configWindow.x = WAPI_WIN_CENTERPOS;
        configWindow.y = WAPI_WIN_CENTERPOS;
        configWindow.w = DESIRED_SCREEN_WIDTH;
        configWindow.h = DESIRED_SCREEN_HEIGHT;
        configWindow.reset = false;
    } else if (!configWindow.settings_changed) {
        return;
    }

    int xpos = (configWindow.x == WAPI_WIN_CENTERPOS) ? SDL_WINDOWPOS_CENTERED : configWindow.x;
    int ypos = (configWindow.y == WAPI_WIN_CENTERPOS) ? SDL_WINDOWPOS_CENTERED : configWindow.y;

    SDL_SetWindowSize(wnd, configWindow.w, configWindow.h);
    SDL_SetWindowPosition(wnd, xpos, ypos);
#ifdef RAPI_GL33
    // in case vsync changed
    SDL_GL_SetSwapInterval(configWindow.vsync);
#endif
    gfx_sdl_refresh_dimensions();
}

static void gfx_sdl_init(const char *window_title) {
#ifdef _WIN32
    timeBeginPeriod(1);
#endif
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
    SDL_Init(SDL_INIT_VIDEO);

    int xpos = (configWindow.x == WAPI_WIN_CENTERPOS) ? SDL_WINDOWPOS_CENTERED : configWindow.x;
    int ypos = (configWindow.y == WAPI_WIN_CENTERPOS) ? SDL_WINDOWPOS_CENTERED : configWindow.y;

#ifdef RAPI_D3D11
    wnd = SDL_CreateWindow(
        window_title,
        xpos, ypos, configWindow.w, configWindow.h,
        SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE
    );
    r_d3d11_attach_window(wnd);
#else
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#ifdef SDL_GL_CONTEXT_NO_ERROR
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_NO_ERROR, 1);
#endif

    wnd = SDL_CreateWindow(
        window_title,
        xpos, ypos, configWindow.w, configWindow.h,
        SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE
    );
    ctx = SDL_GL_CreateContext(wnd);
#ifdef SDL_GL_CONTEXT_NO_ERROR
    if (!ctx) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_NO_ERROR, 0);
        ctx = SDL_GL_CreateContext(wnd);
    }
#endif

    SDL_GL_SetSwapInterval(configWindow.vsync);
#endif

    gfx_sdl_set_fullscreen();
    gfx_sdl_refresh_dimensions();

    perf_freq_u64 = SDL_GetPerformanceFrequency();
    perf_freq = (double)perf_freq_u64;

    frame_rate = perf_freq / FRAMERATE;
    frame_time_u64 = SDL_GetPerformanceCounter();
    frame_time = (double)frame_time_u64;

    for (size_t i = 0; i < sizeof(windows_scancode_table) / sizeof(SDL_Scancode); i++) {
        inverted_scancode_table[windows_scancode_table[i]] = i;
    }

    for (size_t i = 0; i < sizeof(scancode_rmapping_extended) / sizeof(scancode_rmapping_extended[0]); i++) {
        inverted_scancode_table[scancode_rmapping_extended[i][0]] = inverted_scancode_table[scancode_rmapping_extended[i][1]] + 0x100;
    }

    for (size_t i = 0; i < sizeof(scancode_rmapping_nonextended) / sizeof(scancode_rmapping_nonextended[0]); i++) {
        inverted_scancode_table[scancode_rmapping_nonextended[i][0]] = inverted_scancode_table[scancode_rmapping_nonextended[i][1]];
        inverted_scancode_table[scancode_rmapping_nonextended[i][1]] += 0x100;
    }
}

static void gfx_sdl_main_loop(void (*run_one_game_iter)(void)) {
    run_one_game_iter();
}

static void gfx_sdl_get_dimensions(uint32_t *width, uint32_t *height) {
    if (cached_drawable_w == 0 || cached_drawable_h == 0) {
        gfx_sdl_refresh_dimensions();
    }
    if (width) *width = cached_drawable_w;
    if (height) *height = cached_drawable_h;
}

static int translate_scancode(int scancode) {
    if (scancode < 512) {
        return inverted_scancode_table[scancode];
    } else {
        return 0;
    }
}

static void gfx_sdl_onkeydown(int scancode) {
    if (kb_key_down)
        kb_key_down(translate_scancode(scancode));

    const Uint8 *state = SDL_GetKeyboardState(NULL);

    if (state[SDL_SCANCODE_LALT] && state[SDL_SCANCODE_RETURN]) {
        configWindow.fullscreen = !configWindow.fullscreen;
        configWindow.settings_changed = true;
    }
}

static void gfx_sdl_onkeyup(int scancode) {
    if (kb_key_up)
        kb_key_up(translate_scancode(scancode));
}

static void gfx_sdl_handle_events(void) {
    /* At 2000+ uncapped FPS, polling Win32 PeekMessage every frame wastes ~15us/frame;
     * 1000 Hz polling keeps input latency <1ms while cutting kernel event overhead ~4x. */
    static uint64_t s_last_poll = 0;
    uint64_t now = SDL_GetPerformanceCounter();
    if (!configWindow.settings_changed && perf_freq_u64 > 0 && s_last_poll != 0 &&
        (now - s_last_poll) * 1000ULL < perf_freq_u64) {
        return;
    }
    s_last_poll = now;

    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
#ifndef TARGET_WEB
            // Scancodes are broken in Emscripten SDL2: https://bugzilla.libsdl.org/show_bug.cgi?id=3259
            case SDL_KEYDOWN:
                gfx_sdl_onkeydown(event.key.keysym.scancode);
                break;
            case SDL_KEYUP:
                gfx_sdl_onkeyup(event.key.keysym.scancode);
                break;
#endif
            case SDL_WINDOWEVENT: // TODO: Check if this makes sense to be included in the Web build
                if (event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED ||
                    event.window.event == SDL_WINDOWEVENT_RESIZED) {
                    if (!IS_FULLSCREEN()) {
                        configWindow.w = event.window.data1;
                        configWindow.h = event.window.data2;
                    }
                    gfx_sdl_refresh_dimensions();
                } else if (!IS_FULLSCREEN() && event.window.event == SDL_WINDOWEVENT_MOVED) {
                    if (!configWindow.exiting_fullscreen) {
                        if (event.window.data1 >= 0) configWindow.x = event.window.data1;
                        if (event.window.data2 >= 0) configWindow.y = event.window.data2;
                    }
                }
                break;
            case SDL_QUIT:
                game_exit();
                break;
        }
    }

    if (configWindow.settings_changed) {
        gfx_sdl_set_fullscreen();
        gfx_sdl_reset_dimension_and_pos();
        gfx_sdl_refresh_dimensions();
        configWindow.settings_changed = false;
    }
}

static void gfx_sdl_set_keyboard_callbacks(kb_callback_t on_key_down, kb_callback_t on_key_up, void (*on_all_keys_up)(void)) {
    kb_key_down = on_key_down;
    kb_key_up = on_key_up;
    kb_all_keys_up = on_all_keys_up;
}

static bool gfx_sdl_start_frame(void) {
    return true;
}

static inline void sync_framerate_with_timer(void) {
    static const uint32_t interp_fps_table[] = { 60, 60, 75, 90, 120, 144, 240 };
    if (configInterpolation) {
        if ((configInterpFps == 0 && configWindow.vsync) || configInterpFps >= 7) {
            frame_time_u64 = SDL_GetPerformanceCounter();
            return;
        }
    }
    const uint32_t target_fps = configInterpolation
        ? interp_fps_table[(configInterpFps < 7) ? configInterpFps : 1]
        : (uint32_t)FRAMERATE;
    const uint64_t target_period = perf_freq_u64 / target_fps;
    const uint64_t target_tick = frame_time_u64 + target_period;
    const uint64_t spin_margin_ticks = (perf_freq_u64 * 2000ULL) / 1000000ULL;

    uint64_t now = SDL_GetPerformanceCounter();
    if (now < target_tick) {
        uint64_t remain = target_tick - now;
        if (remain > spin_margin_ticks) {
            uint64_t sleep_us = ((remain - spin_margin_ticks) * 1000000ULL) / perf_freq_u64;
            if (sleep_us >= 1000ULL) {
                sys_sleep(sleep_us);
            }
            now = SDL_GetPerformanceCounter();
        }
        while (now < target_tick) {
            now = SDL_GetPerformanceCounter();
        }
        frame_time_u64 = target_tick;
    } else {
        if (now - target_tick > target_period * 2ULL) {
            frame_time_u64 = now;
        } else {
            frame_time_u64 = target_tick;
        }
    }
    frame_time = (double)frame_time_u64;
}

static void gfx_sdl_swap_buffers_begin(void) {
    // Swap after we finished rendering, only if this frame wasn't dropped.
    // This will wait for vblank if vsync is enabled and then update our window with our render.
#ifdef RAPI_D3D11
    r_d3d11_present(configWindow.vsync);
#else
    SDL_GL_SwapWindow(wnd);
#endif
}

static void gfx_sdl_swap_buffers_end(void) {
    // The game isn't always going to run at a consistent rate,
    // with frame pacing going up and down depending on hardware performance.
    // Sleep off any remaining time to make the main loop iteration be called at a consistent frane rate.
    // We do this after our swap, because it actually will take the time to swap into account.
    uint64_t t0 = perf_now_ticks();
    sync_framerate_with_timer();
    g_perf_cur.pace_sleep_us = perf_ticks_to_us(perf_now_ticks() - t0);
}

static double gfx_sdl_get_time(void) {
    if (perf_freq <= 0.0) return 0.0;
    /* When the frame limiter is active, report the phase-locked pacing tick so every frame
     * advances the sim clock by exactly 1/target_fps -> uniform interpolation alpha. */
    bool limited = configInterpolation &&
                   !((configInterpFps == 0 && configWindow.vsync) || configInterpFps >= 7);
    if (limited && frame_time_u64 != 0) {
        return (double)frame_time_u64 / perf_freq;
    }
    return (double)SDL_GetPerformanceCounter() / perf_freq;
}


static void gfx_sdl_shutdown(void) {
#ifdef _WIN32
    timeEndPeriod(1);
#endif
    if (SDL_WasInit(0)) {
#ifdef RAPI_GL33
        if (ctx) { SDL_GL_DeleteContext(ctx); ctx = NULL; }
#endif
        if (wnd) { SDL_DestroyWindow(wnd); wnd = NULL; }
        SDL_Quit();
    }
}

struct GfxWindowManagerAPI gfx_sdl = {
    gfx_sdl_init,
    gfx_sdl_set_keyboard_callbacks,
    gfx_sdl_main_loop,
    gfx_sdl_get_dimensions,
    gfx_sdl_handle_events,
    gfx_sdl_start_frame,
    gfx_sdl_swap_buffers_begin,
    gfx_sdl_swap_buffers_end,
    gfx_sdl_get_time,
    gfx_sdl_shutdown
};

#endif // BACKEND_WM
