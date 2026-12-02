// timing.h - frame timing + adaptive 60/30 fps (docs/PLAN.md "Frame pacing").
//
// Loop shape (main.c):
//   timing_frame_start();            // loop top: interval since last top
//   n = timing_steps();              // fixed 1/60 s steps to run (1..4)
//   ... update ...
//   timing_mark_update_done();
//   gfx_frame_begin();  (blocks on vsync / GPU)
//   timing_mark_draw_start();
//   ... draw ...  gfx_frame_end();
//   timing_frame_end();              // cpu ms, missed-vsync stats, 60<->30 switch
#ifndef SKY_TIMING_H
#define SKY_TIMING_H

#include <stdbool.h>
#include <stdint.h>

#define TIMING_STEP (1.0f / 60.0f)
#define TIMING_MAX_STEPS 4

void timing_init(void);
void timing_frame_start(void);
int timing_steps(void);
void timing_mark_update_done(void);
void timing_mark_draw_start(void);
void timing_frame_end(void);

float timing_fps(void);        // rolling average over ~1 s
float timing_cpu_ms(void);     // rolling average CPU work per frame (update+draw submit)
float timing_cpu_ms_max(void); // worst frame of the last second
int timing_mode(void);         // 60 or 30
uint32_t timing_frame(void);   // frames since boot
double timing_seconds(void);   // seconds since boot (wall clock)
// Forget the miss/calm history (call after loading, scene changes, etc. so a
// slow one-off frame does not force 30 fps).
void timing_reset_window(void);
// Start the next frame's interval now, so a slow load is not replayed as 4 sim steps.
void timing_skip_interval(void);
// Pin the mode (60 or 30) or 0 = adaptive (default).
void timing_force_mode(int fps);

// Debug overlay (fps, ms, draw count, mode, Old/New 3DS) at (x, y), small font.
#define TIMING_OVERLAY_W (6.0f * 15 + 4)   // overlay box size, 2 px margin included
#define TIMING_OVERLAY_H (8.0f * 3 + 4)
void timing_draw_overlay(float x, float y);
// Height the overlay actually covers: TIMING_OVERLAY_H, plus the red "LIM" line once a limit was hit.
float timing_overlay_h(void);

#endif
