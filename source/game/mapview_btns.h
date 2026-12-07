// mapview_btns.h - the rectangles of the map's buttons (bottom screen, 320 x 240, right-handed; LEFT-HANDED
// mirrors x) and the hold-to-zoom rule of the small ZOOM buttons. Shared by mapview_panel.c and the layout
// test (tests/test_mapbtns.c). Header-only.
#ifndef SKY_MAPVIEW_BTNS_H
#define SKY_MAPVIEW_BTNS_H

#include <math.h>

enum { B_CRAFTS, B_BODIES, B_FOCUS, B_AUTO, B_CLOSE, B_PREV, B_NEXT, B_DOCK, B_DEL, B_WARP, B_LAND, B_TEAM, B_MARK,
       B_ZOUT, B_ZIN, B_COUNT };

// x, y, w, h. Several share a place on purpose (ORBIT -/+ and DELETE NODE, DOCK, WARP, LAND show one at a time).
// B_ZOUT / B_ZIN: 22 px squares like the builder's, under TEAM and MARK (the column x 270..316 is empty below them).
static const float k_btn[B_COUNT][4] = {
    { 4, 218, 48, 22 }, { 54, 218, 48, 22 }, { 104, 218, 76, 22 }, { 182, 218, 86, 22 }, { 270, 218, 46, 22 },
    { 4, 194, 52, 22 }, { 58, 194, 52, 22 }, { 270, 194, 46, 22 }, { 4, 194, 106, 22 }, { 114, 194, 152, 22 },
    { 230, 170, 86, 22 },
    { 270, 28, 46, 22 }, { 270, 54, 46, 22 },
    { 270, 80, 22, 22 }, { 294, 80, 22, 22 },
};

// ---- hold to zoom ----
#define MVZ_TAP 1.25f        // one tap: this step (the L / R keys have no such step; a tap is a few frames)
#define MVZ_DELAY 12         // frames held before it keeps going
#define MVZ_REPEAT_SLOW 1.5f // then e-folds per second, rising like the L / R keys (mapview.c) up to 5.5
#define MVZ_REPEAT_GAIN 4.0f
#define MVZ_RAMP 90.0f

// Zoom factor for one frame of dt seconds with the finger on a ZOOM button: `frames` = frames it has been
// there (1 = the first), dir +1 = in, -1 = out. Same limits as every other zoom: mv_zoom() clamps.
static inline float mvz_factor(int frames, float dt, int dir) {
    float ramp, k;
    if (frames <= 0 || dir == 0) return 1.0f;
    if (frames == 1) return dir > 0 ? MVZ_TAP : 1.0f / MVZ_TAP;
    if (frames <= MVZ_DELAY) return 1.0f;
    ramp = (float)(frames - MVZ_DELAY) / MVZ_RAMP;
    if (ramp > 1.0f) ramp = 1.0f;
    k = MVZ_REPEAT_SLOW + MVZ_REPEAT_GAIN * ramp;
    return expf((float)dir * k * dt);
}

#endif
