// pacing.h - pure 60/30 fps switching decisions (no 3DS headers, host-testable).
// timing.c feeds it frame intervals / frame cost and applies the mode it returns.
#ifndef SKY_PACING_H
#define SKY_PACING_H

#include <stdint.h>

#define PACING_VSYNC_MS 16.7124f    // 59.83 Hz panel refresh
#define PACING_WINDOW 60            // frames in the miss window
#define PACING_MISS_LIMIT 6         // >10% of 60 frames missed -> 30 fps
#define PACING_CALM_FRACTION 0.45f  // <45% of the 30 fps budget ...
#define PACING_CALM_SECONDS 3.0f    // ... for 3 s -> try 60 again
#define PACING_WARMUP_FRAMES 30     // ignore frames right after a reset

typedef struct {
    int mode;                       // 60 or 30
    int forced;                     // 0 = adaptive, else 30 or 60
    uint8_t missed[PACING_WINDOW];
    int missIdx, missCount, warmup;
    float calmTime;
} Pacing;

void pacing_init(Pacing *p);                    // mode 60, adaptive, window reset
void pacing_reset_window(Pacing *p);            // forget miss/calm history, restart warm-up
// Frame-start interval in ms. Returns the new mode (30) if it switched, else 0.
int pacing_frame(Pacing *p, float intervalMs);
// Frame cost in ms (larger of CPU and GPU). Returns the new mode (60) if it switched, else 0.
int pacing_frame_end(Pacing *p, float useMs);
// fps 30/60 pins the mode, anything else = adaptive. Returns the new mode if it changed, else 0.
int pacing_force(Pacing *p, int fps);

#endif
