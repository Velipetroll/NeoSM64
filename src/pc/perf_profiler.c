#include "perf_profiler.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef HAVE_SDL2
#include <SDL2/SDL.h>
#endif

#define PERF_MAX_SAMPLES 16384u

bool g_perf_enabled = false;
PerfFrameSample g_perf_cur;
uint64_t g_perf_ticks_logic = 0;
uint64_t g_perf_ticks_audio = 0;
uint64_t g_perf_ticks_gl_static = 0;
uint64_t g_perf_ticks_gl_dyn = 0;
uint64_t g_perf_ticks_gl_2d = 0;

static PerfFrameSample s_samples[PERF_MAX_SAMPLES];
static uint32_t s_sample_count = 0;
static uint32_t s_frame_counter = 0;
static uint64_t s_perf_freq = 1000000ULL;
static uint64_t s_frame_start_ticks = 0;
static uint64_t s_last_flush_ticks = 0;
static bool s_inited = false;
static char s_gl_renderer[128] = "unknown";
static char s_gl_version[128] = "unknown";

void perf_profiler_set_enabled(bool enabled) {
    g_perf_enabled = enabled;
}

void perf_profiler_set_gl_info(const char *renderer, const char *version) {
    if (renderer) {
        snprintf(s_gl_renderer, sizeof(s_gl_renderer), "%s", renderer);
    }
    if (version) {
        snprintf(s_gl_version, sizeof(s_gl_version), "%s", version);
    }
}

uint64_t perf_now_ticks_raw(void) {
#ifdef HAVE_SDL2
    return (uint64_t)SDL_GetPerformanceCounter();
#else
    return 0;
#endif
}

uint32_t perf_ticks_to_us_raw(uint64_t ticks) {
    if (s_perf_freq == 0) return 0;
    return (uint32_t)((ticks * 1000000ULL) / s_perf_freq);
}

void perf_profiler_init(void) {
    if (!g_perf_enabled || s_inited) return;
#ifdef HAVE_SDL2
    s_perf_freq = (uint64_t)SDL_GetPerformanceFrequency();
    if (s_perf_freq == 0) s_perf_freq = 1000000ULL;
#endif
    s_sample_count = 0;
    s_frame_counter = 0;
    s_last_flush_ticks = perf_now_ticks_raw();
    memset(&g_perf_cur, 0, sizeof(g_perf_cur));
    s_inited = true;
}

void perf_profiler_begin_frame(void) {
    if (!g_perf_enabled) return;
    if (!s_inited) perf_profiler_init();
    memset(&g_perf_cur, 0, sizeof(g_perf_cur));
    g_perf_ticks_logic = 0;
    g_perf_ticks_audio = 0;
    g_perf_ticks_gl_static = 0;
    g_perf_ticks_gl_dyn = 0;
    g_perf_ticks_gl_2d = 0;
    g_perf_cur.frame_idx = s_frame_counter++;
    s_frame_start_ticks = perf_now_ticks_raw();
}

static void perf_profiler_flush_internal(bool write_csv);

void perf_profiler_end_frame(int16_t level_num, uint16_t width, uint16_t height,
                             uint8_t msaa, uint8_t filter, uint8_t interp_fps_cfg, uint8_t vsync) {
    if (!g_perf_enabled || !s_inited) return;
    uint64_t now = perf_now_ticks_raw();
    g_perf_cur.total_us = perf_ticks_to_us(now - s_frame_start_ticks);
    g_perf_cur.logic_us = perf_ticks_to_us(g_perf_ticks_logic);
    g_perf_cur.audio_us = perf_ticks_to_us(g_perf_ticks_audio);
    g_perf_cur.gl_static_us = perf_ticks_to_us(g_perf_ticks_gl_static);
    g_perf_cur.gl_dyn_us = perf_ticks_to_us(g_perf_ticks_gl_dyn);
    g_perf_cur.gl_quad2d_us = perf_ticks_to_us(g_perf_ticks_gl_2d);
    g_perf_cur.level_num = level_num;
    g_perf_cur.width = width;
    g_perf_cur.height = height;
    g_perf_cur.msaa = msaa;
    g_perf_cur.filter = filter;
    g_perf_cur.interp_fps_cfg = interp_fps_cfg;
    g_perf_cur.vsync = vsync;

    if (s_sample_count < PERF_MAX_SAMPLES) {
        s_samples[s_sample_count++] = g_perf_cur;
    } else {
        /* Overwrite oldest in ring-style once full by keeping last half */
        memmove(&s_samples[0], &s_samples[PERF_MAX_SAMPLES / 2],
                (PERF_MAX_SAMPLES / 2) * sizeof(PerfFrameSample));
        s_sample_count = PERF_MAX_SAMPLES / 2;
        s_samples[s_sample_count++] = g_perf_cur;
    }

    /* Flush summary every 10 seconds (CSV written on shutdown to avoid mid-run I/O spikes) */
    if ((now - s_last_flush_ticks) >= s_perf_freq * 10ULL) {
        s_last_flush_ticks = now;
        perf_profiler_flush_internal(false);
    }
}

static int cmp_u32(const void *a, const void *b) {
    uint32_t va = *(const uint32_t *)a;
    uint32_t vb = *(const uint32_t *)b;
    return (va > vb) - (va < vb);
}

static void write_group_summary(FILE *fp, const char *label, const PerfFrameSample *arr,
                                uint32_t n, int filter_level, int filter_logic) {
    uint32_t count = 0;
    for (uint32_t i = 0; i < n; i++) {
        if (filter_level >= 0 && arr[i].level_num != filter_level) continue;
        if (filter_logic >= 0 && arr[i].had_logic_tick != (uint8_t)filter_logic) continue;
        count++;
    }
    if (count == 0) return;

    uint32_t *totals = (uint32_t *)malloc(count * sizeof(uint32_t));
    uint32_t *renders = (uint32_t *)malloc(count * sizeof(uint32_t));
    if (!totals || !renders) {
        free(totals);
        free(renders);
        return;
    }

    double sum_total = 0, sum_active = 0, sum_events = 0, sum_logic = 0, sum_audio = 0;
    double sum_gl_begin = 0, sum_rq_3d = 0, sum_rq_2d = 0;
    double sum_gl_static = 0, sum_gl_dyn = 0, sum_gl_quad2d = 0;
    double sum_gl_end = 0, sum_gl_swap = 0, sum_pace = 0;
    double sum_smesh = 0, sum_ssub = 0, sum_dyn = 0, sum_dverts = 0, sum_q2d = 0;
    double sum_sh = 0, sum_tex = 0, sum_vao = 0, sum_ubo = 0, sum_uboo = 0;
    double sum_vbo = 0, sum_vboo = 0, sum_st = 0, sum_pl = 0;

    uint32_t k = 0;
    for (uint32_t i = 0; i < n; i++) {
        const PerfFrameSample *s = &arr[i];
        if (filter_level >= 0 && s->level_num != filter_level) continue;
        if (filter_logic >= 0 && s->had_logic_tick != (uint8_t)filter_logic) continue;

        uint32_t active_us = (s->total_us > s->pace_sleep_us) ? (s->total_us - s->pace_sleep_us) : 0;
        totals[k] = s->total_us;
        renders[k] = active_us;
        k++;

        sum_total += s->total_us;
        sum_active += active_us;
        sum_events += s->events_us;
        sum_logic += s->logic_us;
        sum_audio += s->audio_us;
        sum_gl_begin += s->gl_begin_us;
        sum_rq_3d += s->rq_3d_us;
        sum_rq_2d += s->rq_2d_us;
        sum_gl_static += s->gl_static_us;
        sum_gl_dyn += s->gl_dyn_us;
        sum_gl_quad2d += s->gl_quad2d_us;
        sum_gl_end += s->gl_end_blit_us;
        sum_gl_swap += s->gl_swap_us;
        sum_pace += s->pace_sleep_us;

        sum_smesh += s->draw_static_meshes;
        sum_ssub += s->draw_static_submeshes;
        sum_dyn += s->draw_dyn_calls;
        sum_dverts += s->draw_dyn_verts;
        sum_q2d += s->draw_quad2d_calls;
        sum_sh += s->shader_switches;
        sum_tex += s->tex_binds;
        sum_vao += s->vao_binds;
        sum_ubo += s->ubo_uploads;
        sum_uboo += s->ubo_orphans;
        sum_vbo += s->vbo_uploads;
        sum_vboo += s->vbo_orphans;
        sum_st += s->state_changes;
        sum_pl += s->prev_cmd_lookups;
    }

    qsort(totals, count, sizeof(uint32_t), cmp_u32);
    qsort(renders, count, sizeof(uint32_t), cmp_u32);

    double avg_total = sum_total / count;
    double avg_active = sum_active / count;
    double p50_total = totals[count / 2];
    double p95_total = totals[(count * 95) / 100];
    double p99_total = totals[(count * 99) / 100];
    double p50_active = renders[count / 2];
    double p95_active = renders[(count * 95) / 100];

    double avg_rq3d_cpu = (sum_rq_3d - sum_gl_static - sum_gl_dyn) / count;
    if (avg_rq3d_cpu < 0.0) avg_rq3d_cpu = 0.0;
    double avg_rq2d_cpu = (sum_rq_2d - sum_gl_quad2d) / count;
    if (avg_rq2d_cpu < 0.0) avg_rq2d_cpu = 0.0;
    double denom = avg_active > 1.0 ? avg_active : 1.0;

    fprintf(fp, "=== %s (frames=%u) ===\n", label, count);
    fprintf(fp, "  Total frame : avg=%7.1f us (%6.1f FPS) | p50=%7.1f us | p95=%7.1f us | p99=%7.1f us\n",
            avg_total, avg_total > 0 ? 1e6 / avg_total : 0.0, p50_total, p95_total, p99_total);
    fprintf(fp, "  Active work : avg=%7.1f us (%6.1f uncapped FPS) | p50=%7.1f us | p95=%7.1f us | pace_sleep=%7.1f us\n",
            avg_active, avg_active > 0 ? 1e6 / avg_active : 0.0, p50_active, p95_active, sum_pace / count);
    fprintf(fp, "  Breakdown (avg us | %% of active frame):\n");
    fprintf(fp, "    events (SDL)      : %7.1f us (%5.1f%%)\n", sum_events / count, (sum_events / count) * 100.0 / denom);
    fprintf(fp, "    logic_game (30Hz) : %7.1f us (%5.1f%%)\n", sum_logic / count, (sum_logic / count) * 100.0 / denom);
    fprintf(fp, "    logic_audio       : %7.1f us (%5.1f%%)\n", sum_audio / count, (sum_audio / count) * 100.0 / denom);
    fprintf(fp, "    gl_begin (clear)  : %7.1f us (%5.1f%%)\n", sum_gl_begin / count, (sum_gl_begin / count) * 100.0 / denom);
    fprintf(fp, "    rq_3d_cpu (interp): %7.1f us (%5.1f%%)\n", avg_rq3d_cpu, avg_rq3d_cpu * 100.0 / denom);
    fprintf(fp, "    gl_static_meshes  : %7.1f us (%5.1f%%)\n", sum_gl_static / count, (sum_gl_static / count) * 100.0 / denom);
    fprintf(fp, "    gl_dyn_tris       : %7.1f us (%5.1f%%)\n", sum_gl_dyn / count, (sum_gl_dyn / count) * 100.0 / denom);
    fprintf(fp, "    rq_2d_cpu         : %7.1f us (%5.1f%%)\n", avg_rq2d_cpu, avg_rq2d_cpu * 100.0 / denom);
    fprintf(fp, "    gl_quad2d         : %7.1f us (%5.1f%%)\n", sum_gl_quad2d / count, (sum_gl_quad2d / count) * 100.0 / denom);
    fprintf(fp, "    gl_end (MSAA blit): %7.1f us (%5.1f%%)\n", sum_gl_end / count, (sum_gl_end / count) * 100.0 / denom);
    fprintf(fp, "    gl_swap (SwapWin) : %7.1f us (%5.1f%%)\n", sum_gl_swap / count, (sum_gl_swap / count) * 100.0 / denom);
    fprintf(fp, "  GL counters / frame:\n");
    fprintf(fp, "    static_meshes=%.1f  static_submeshes=%.1f  dyn_calls=%.1f (verts=%.1f)  quad2d=%.1f\n",
            sum_smesh / count, sum_ssub / count, sum_dyn / count, sum_dverts / count, sum_q2d / count);
    fprintf(fp, "    shader_sw=%.1f  tex_binds=%.1f  vao_binds=%.1f  state_chg=%.1f  prev_lookups=%.1f\n",
            sum_sh / count, sum_tex / count, sum_vao / count, sum_st / count, sum_pl / count);
    fprintf(fp, "    ubo_uploads=%.1f (orphans=%.2f)  vbo_uploads=%.1f (orphans=%.2f)\n\n",
            sum_ubo / count, sum_uboo / count, sum_vbo / count, sum_vboo / count);

    free(totals);
    free(renders);
}

static void perf_profiler_flush_internal(bool write_csv) {
    if (s_sample_count == 0) return;

    if (write_csv) {
        FILE *csv = fopen("perf_profile.csv", "w");
        if (csv) {
            fprintf(csv,
                "frame_idx,level_num,width,height,msaa,filter,interp_fps_cfg,vsync,had_logic_tick,"
                "total_us,events_us,logic_us,audio_us,gl_begin_us,rq_3d_us,rq_2d_us,"
                "gl_static_us,gl_dyn_us,gl_quad2d_us,gl_end_blit_us,gl_swap_us,pace_sleep_us,"
                "draw_static_meshes,draw_static_submeshes,draw_dyn_calls,draw_dyn_verts,draw_quad2d_calls,"
                "shader_switches,tex_binds,vao_binds,ubo_uploads,ubo_orphans,vbo_uploads,vbo_orphans,"
                "state_changes,prev_cmd_lookups\n");
            for (uint32_t i = 0; i < s_sample_count; i++) {
                const PerfFrameSample *s = &s_samples[i];
                fprintf(csv,
                    "%u,%d,%u,%u,%u,%u,%u,%u,%u,"
                    "%u,%u,%u,%u,%u,%u,%u,"
                    "%u,%u,%u,%u,%u,%u,"
                    "%u,%u,%u,%u,%u,"
                    "%u,%u,%u,%u,%u,%u,%u,"
                    "%u,%u\n",
                    s->frame_idx, (int)s->level_num, s->width, s->height, s->msaa, s->filter,
                    s->interp_fps_cfg, s->vsync, s->had_logic_tick,
                    s->total_us, s->events_us, s->logic_us, s->audio_us, s->gl_begin_us,
                    s->rq_3d_us, s->rq_2d_us, s->gl_static_us, s->gl_dyn_us, s->gl_quad2d_us,
                    s->gl_end_blit_us, s->gl_swap_us, s->pace_sleep_us,
                    s->draw_static_meshes, s->draw_static_submeshes, s->draw_dyn_calls,
                    s->draw_dyn_verts, s->draw_quad2d_calls,
                    s->shader_switches, s->tex_binds, s->vao_binds, s->ubo_uploads,
                    s->ubo_orphans, s->vbo_uploads, s->vbo_orphans,
                    s->state_changes, s->prev_cmd_lookups);
            }
            fclose(csv);
        }
    }

    FILE *sum = fopen("perf_summary.txt", "w");
    if (sum) {
        const PerfFrameSample *last = &s_samples[s_sample_count - 1];
        fprintf(sum, "Neo-SM64 Performance Profile Summary\n");
        fprintf(sum, "GL Renderer: %s | GL Version: %s\n", s_gl_renderer, s_gl_version);
        fprintf(sum, "Last config: %ux%u | MSAA=%u | Filter=%u | InterpFPS_cfg=%u | VSync=%u\n\n",
                last->width, last->height, last->msaa, last->filter, last->interp_fps_cfg, last->vsync);

        write_group_summary(sum, "ALL FRAMES", s_samples, s_sample_count, -1, -1);
        write_group_summary(sum, "LOGIC-TICK FRAMES (30Hz sim + render)", s_samples, s_sample_count, -1, 1);
        write_group_summary(sum, "INTERP-ONLY FRAMES (pure render)", s_samples, s_sample_count, -1, 0);

        /* Per-level breakdown */
        int seen[64];
        int seen_n = 0;
        for (uint32_t i = 0; i < s_sample_count; i++) {
            int lv = s_samples[i].level_num;
            bool dup = false;
            for (int j = 0; j < seen_n; j++) {
                if (seen[j] == lv) { dup = true; break; }
            }
            if (!dup && seen_n < 64) {
                seen[seen_n++] = lv;
            }
        }
        for (int j = 0; j < seen_n; j++) {
            char title[64];
            snprintf(title, sizeof(title), "LEVEL %d (all frames)", seen[j]);
            write_group_summary(sum, title, s_samples, s_sample_count, seen[j], -1);
            snprintf(title, sizeof(title), "LEVEL %d (interp-only)", seen[j]);
            write_group_summary(sum, title, s_samples, s_sample_count, seen[j], 0);
        }
        fclose(sum);
    }
}

void perf_profiler_flush(void) {
    if (!g_perf_enabled) return;
    perf_profiler_flush_internal(true);
}

void perf_profiler_shutdown(void) {
    if (g_perf_enabled && s_inited) {
        perf_profiler_flush_internal(true);
    }
    s_inited = false;
}
