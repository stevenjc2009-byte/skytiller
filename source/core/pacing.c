// pacing.c - see pacing.h
#include "pacing.h"

static int set_mode(Pacing *p, int fps)
{
    if (fps == p->mode) return 0;
    p->mode = fps;
    pacing_reset_window(p);
    return fps;
}

void pacing_reset_window(Pacing *p)
{
    for (int i = 0; i < PACING_WINDOW; i++) p->missed[i] = 0;
    p->missCount = 0;
    p->calmTime = 0.0f;
    p->warmup = PACING_WARMUP_FRAMES;
}

void pacing_init(Pacing *p)
{
    p->mode = 60;
    p->forced = 0;
    p->missIdx = 0;
    pacing_reset_window(p);
}

int pacing_force(Pacing *p, int fps)
{
    p->forced = (fps == 30 || fps == 60) ? fps : 0;
    return p->forced ? set_mode(p, p->forced) : 0;
}

int pacing_frame(Pacing *p, float intervalMs)
{
    // Missed-vsync tracking: an interval well past the target period.
    if (p->warmup > 0) {
        p->warmup--;
        return 0;
    }
    float period = PACING_VSYNC_MS * (p->mode == 30 ? 2.0f : 1.0f);
    uint8_t miss = intervalMs > period * 1.5f;
    p->missCount += miss - p->missed[p->missIdx];
    p->missed[p->missIdx] = miss;
    p->missIdx = (p->missIdx + 1) % PACING_WINDOW;
    if (!p->forced && p->mode == 60 && p->missCount > PACING_MISS_LIMIT) return set_mode(p, 30);
    return 0;
}

int pacing_frame_end(Pacing *p, float useMs)
{
    if (p->forced || p->mode != 30 || p->warmup > 0) return 0;
    if (useMs < PACING_CALM_FRACTION * 2.0f * PACING_VSYNC_MS) {
        p->calmTime += 2.0f * PACING_VSYNC_MS / 1000.0f;
        if (p->calmTime >= PACING_CALM_SECONDS) return set_mode(p, 60);
    } else {
        p->calmTime = 0.0f;
    }
    return 0;
}
