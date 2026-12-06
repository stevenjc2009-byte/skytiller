// timing.c - see timing.h
#include "timing.h"

#include <3ds.h>
#include <citro3d.h>

#include "../core/pacing.h"
#include "../core/limits.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "log.h"

#define TICKS_PER_MS ((float)SYSCLOCK_ARM11 / 1000.0f)
#define VSYNC_MS PACING_VSYNC_MS    // 60/30 switching decisions live in core/pacing.c

static u64 s_boot, s_top, s_prev_top, s_update_done, s_draw_start;
static Pacing s_pace;
static int s_steps = 1;
static uint32_t s_frame;
static bool s_new3ds;
// Rolling 1 s stats.
static float s_acc_ms, s_acc_cpu, s_acc_cpu_max;
static int s_acc_frames;
static float s_fps = 60.0f, s_cpu = 0.0f, s_cpu_max = 0.0f;
static float s_last_cpu;

static float ms_between(u64 a, u64 b) { return (float)(b - a) / TICKS_PER_MS; }

void timing_init(void)
{
    s_boot = s_top = s_prev_top = svcGetSystemTick();
    APT_CheckNew3DS(&s_new3ds);
    pacing_init(&s_pace);
    C3D_FrameRate(60.0f);
}

void timing_reset_window(void)
{
    pacing_reset_window(&s_pace);
}

void timing_skip_interval(void)
{
    s_top = svcGetSystemTick();
}

static void apply_mode(int fps, const char *why)
{
    if (!fps) return;   // pacing kept the mode
    C3D_FrameRate((float)fps);
    log_printf("timing: -> %d fps (%s)", fps, why);
}

void timing_force_mode(int fps)
{
    apply_mode(pacing_force(&s_pace, fps), "forced");
}

void timing_frame_start(void)
{
    s_prev_top = s_top;
    s_top = svcGetSystemTick();
    float interval = ms_between(s_prev_top, s_top);
    // Snap to whole vsyncs so the sim advances smoothly despite jitter.
    int vs = (int)(interval / VSYNC_MS + 0.5f);
    if (vs < 1) vs = 1;
    s_steps = vs > TIMING_MAX_STEPS ? TIMING_MAX_STEPS : vs;
    s_frame++;

    s_acc_ms += interval;
    s_acc_frames++;
    if (s_acc_ms >= 1000.0f) {
        s_fps = (float)s_acc_frames * 1000.0f / s_acc_ms;
        s_cpu = s_acc_cpu / (float)s_acc_frames;
        s_cpu_max = s_acc_cpu_max;
        s_acc_ms = s_acc_cpu = s_acc_cpu_max = 0.0f;
        s_acc_frames = 0;
    }

    apply_mode(pacing_frame(&s_pace, interval), "missed vsync >10% of 60 frames");
}

int timing_steps(void) { return s_steps; }
void timing_mark_update_done(void) { s_update_done = svcGetSystemTick(); }
void timing_mark_draw_start(void) { s_draw_start = svcGetSystemTick(); }

void timing_frame_end(void)
{
    u64 now = svcGetSystemTick();
    float cpu = ms_between(s_top, s_update_done) + ms_between(s_draw_start, now);
    s_last_cpu = cpu;
    s_acc_cpu += cpu;
    if (cpu > s_acc_cpu_max) s_acc_cpu_max = cpu;
    // GPU time is real on hardware (constant under the emulator); count the
    // larger of CPU and GPU as the frame's use of the 33 ms budget.
    float gpu = C3D_GetDrawingTime();
    float use = cpu > gpu ? cpu : gpu;
    apply_mode(pacing_frame_end(&s_pace, use), "30 fps frames under 45% for 3 s");
}

float timing_fps(void) { return s_fps; }
float timing_cpu_ms(void) { return s_cpu; }
float timing_cpu_ms_max(void) { return s_cpu_max; }
int timing_mode(void) { return s_pace.mode; }
uint32_t timing_frame(void) { return s_frame; }
double timing_seconds(void) { return (double)(svcGetSystemTick() - s_boot) / (double)SYSCLOCK_ARM11; }

float timing_overlay_h(void)
{
    return limit_total(LIM_DRAW) + limit_total(LIM_FX) > 0 ? TIMING_OVERLAY_H + 10.0f : TIMING_OVERLAY_H;
}

void timing_draw_overlay(float x, float y)
{
    // Narrow (15 chars x 3 lines) so it fits the flight HUD's top gap (x 140-260) and the
    // builder's middle column without covering the panels beside them.
    const bool was = font_set_tall(false);   // its box is sized for the normal font
    draw_rect(x - 2, y - 2, TIMING_OVERLAY_W, timing_overlay_h(), RGBA(0, 0, 0, 150));
    font_drawf(x, y, 1.0f, RGB(160, 255, 160), FONT_LEFT,
               "%4.1ffps %4.1fms\nmax%4.1f %dobj\n%dfps %s%s",
               (double)s_fps, (double)s_cpu, (double)s_cpu_max,
               draw_count(), s_pace.mode, s_new3ds ? "N3DS" : "O3DS",
               s_pace.forced ? " F" : "");
    if (limit_total(LIM_DRAW) + limit_total(LIM_FX) > 0)   // a pool / budget limit was hit
        font_drawf(x, y + TIMING_OVERLAY_H - 2.0f, 1.0f, RGB(255, 120, 100), FONT_LEFT,
                   "LIM d%u f%u", limit_total(LIM_DRAW), limit_total(LIM_FX));
    font_set_tall(was);
}
