// craftdraw_chute_int.h - parachute state shared by craftdraw_dev.c and craftdraw_ghost.c.
#ifndef SKY_CRAFTDRAW_CHUTE_INT_H
#define SKY_CRAFTDRAW_CHUTE_INT_H

#include "craftdraw_int.h"

#define CH_SLOTS 32
#define CH_PI 3.14159265f

typedef struct {
    int used, uid, full, drogue;
    float lx, ly;            // part local position (key)
    uint32_t frame;          // timing_frame() when last drawn
    double t;                // world time when last updated
    float dep, fullAt;       // s since first seen open; dep when full deploy began (-1 = not yet)
    float th, om;            // canopy direction (world angle, rad) and its rate
    float fold, side;        // 0 flying .. 1 deflated on the ground; side it falls to (+1/-1)
    float ph;                // per-chute phase for gusts / flutter
    Vec2d top, rel, up;      // last canopy rim centre (world), air-relative velocity, local vertical
    float w, h;              // last canopy width / dome height (m)
    int soi;
} ChuteSt;

extern ChuteSt s_ch[CH_SLOTS];

float ch_smooth(float e0, float e1, float v);
Vec2f ch_sdir(const Camera *cam, float th);
void ch_dome(const CdCtx *x, Vec2f rimC, Vec2f dir, float w, float h, float a, int drogue);
void ch_streamer(const CdCtx *x, Vec2f anc, Vec2f dir, float w, float len, float a, int drogue);

#endif
