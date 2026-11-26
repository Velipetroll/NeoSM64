#ifdef AAPI_SDL2

#include <string.h>
#include <SDL2/SDL.h>

#include "audio_api.h"

static SDL_AudioDeviceID dev;
static float s_hist[3][2];

static inline float clamp_f32(float v) {
    if (v < -1.0f) {
        return -1.0f;
    }
    if (v > 1.0f) {
        return 1.0f;
    }
    return v;
}

static bool audio_sdl_init(void) {
    if (SDL_Init(SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "SDL init error: %s\n", SDL_GetError());
        return false;
    }

    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = 48000;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = 1024;
    want.callback = NULL;
    dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (dev == 0) {
        fprintf(stderr, "SDL_OpenAudio error: %s\n", SDL_GetError());
        return false;
    }
    memset(s_hist, 0, sizeof(s_hist));
    SDL_PauseAudioDevice(dev, 0);
    return true;
}

static int audio_sdl_buffered(void) {
    return (int)(SDL_GetQueuedAudioSize(dev) / 12);
}

static int audio_sdl_get_desired_buffered(void) {
    return 1100;
}

static void audio_sdl_play(const uint8_t *buf, size_t len) {
    if (audio_sdl_buffered() >= 6000) {
        // Don't fill the audio buffer too much in case this happens
        return;
    }

    const int16_t *in = (const int16_t *)buf;
    size_t in_frames = len / 4;
    const float inv = 1.0f / 32768.0f;
    float out_chunk[384 * 2];
    size_t out_idx = 0;

    for (size_t i = 0; i + 1 < in_frames; i += 2) {
        float in0[2] = { in[i * 2] * inv, in[i * 2 + 1] * inv };
        float in1[2] = { in[(i + 1) * 2] * inv, in[(i + 1) * 2 + 1] * inv };

        for (int c = 0; c < 2; c++) {
            float p0 = s_hist[0][c];
            float p1 = s_hist[1][c];
            float p2 = s_hist[2][c];
            float p3 = in0[c];
            float p4 = in1[c];

            out_chunk[out_idx + c]     = p1;
            out_chunk[out_idx + 2 + c] = clamp_f32((-p0 + 9.0f * p1 + 21.0f * p2 - 2.0f * p3) * (1.0f / 27.0f));
            out_chunk[out_idx + 4 + c] = clamp_f32((-2.0f * p1 + 21.0f * p2 + 9.0f * p3 - p4) * (1.0f / 27.0f));

            s_hist[0][c] = p2;
            s_hist[1][c] = p3;
            s_hist[2][c] = p4;
        }
        out_idx += 6;

        if (out_idx == sizeof(out_chunk) / sizeof(out_chunk[0])) {
            SDL_QueueAudio(dev, out_chunk, (Uint32)(out_idx * sizeof(float)));
            out_idx = 0;
        }
    }

    if (out_idx > 0) {
        SDL_QueueAudio(dev, out_chunk, (Uint32)(out_idx * sizeof(float)));
    }
}

static void audio_sdl_shutdown(void) 
{
    if (SDL_WasInit(SDL_INIT_AUDIO)) {
        if (dev != 0) {
            SDL_CloseAudioDevice(dev);
            dev = 0;
        }
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    memset(s_hist, 0, sizeof(s_hist));
}

struct AudioAPI audio_sdl = {
    audio_sdl_init,
    audio_sdl_buffered,
    audio_sdl_get_desired_buffered,
    audio_sdl_play,
    audio_sdl_shutdown
};

#endif
