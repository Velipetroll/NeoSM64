#ifndef SM64_PC_PERF_PROFILER_H
#define SM64_PC_PERF_PROFILER_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t frame_idx;
    int16_t level_num;
    uint16_t width;
    uint16_t height;
    uint8_t msaa;
    uint8_t filter;
    uint8_t interp_fps_cfg;
    uint8_t vsync;
    uint8_t had_logic_tick;

    /* Microsecond timings */
    uint32_t total_us;
    uint32_t events_us;
    uint32_t logic_us;
    uint32_t audio_us;
    uint32_t gl_begin_us;
    uint32_t rq_3d_us;
    uint32_t rq_2d_us;
    uint32_t gl_static_us;
    uint32_t gl_dyn_us;
    uint32_t gl_quad2d_us;
    uint32_t gl_end_blit_us;
    uint32_t gl_swap_us;
    uint32_t pace_sleep_us;

    /* Per-frame draw & OpenGL state counters */
    uint32_t draw_static_meshes;
    uint32_t draw_static_submeshes;
    uint32_t draw_dyn_calls;
    uint32_t draw_dyn_verts;
    uint32_t draw_quad2d_calls;
    uint32_t shader_switches;
    uint32_t tex_binds;
    uint32_t vao_binds;
    uint32_t ubo_uploads;
    uint32_t ubo_orphans;
    uint32_t vbo_uploads;
    uint32_t vbo_orphans;
    uint32_t state_changes;
    uint32_t prev_cmd_lookups;
} PerfFrameSample;

extern bool g_perf_enabled;
extern PerfFrameSample g_perf_cur;
extern uint64_t g_perf_ticks_logic;
extern uint64_t g_perf_ticks_audio;
extern uint64_t g_perf_ticks_gl_static;
extern uint64_t g_perf_ticks_gl_dyn;
extern uint64_t g_perf_ticks_gl_2d;

uint64_t perf_now_ticks_raw(void);
uint32_t perf_ticks_to_us_raw(uint64_t ticks);

static inline uint64_t perf_now_ticks(void) {
    return g_perf_enabled ? perf_now_ticks_raw() : 0ULL;
}

static inline uint32_t perf_ticks_to_us(uint64_t ticks) {
    return g_perf_enabled ? perf_ticks_to_us_raw(ticks) : 0u;
}

void perf_profiler_set_enabled(bool enabled);
void perf_profiler_init(void);
void perf_profiler_set_gl_info(const char *renderer, const char *version);
void perf_profiler_begin_frame(void);
void perf_profiler_end_frame(int16_t level_num, uint16_t width, uint16_t height,
                             uint8_t msaa, uint8_t filter, uint8_t interp_fps_cfg, uint8_t vsync);
void perf_profiler_flush(void);
void perf_profiler_shutdown(void);

#ifdef __cplusplus
}
#endif

#endif /* SM64_PC_PERF_PROFILER_H */
