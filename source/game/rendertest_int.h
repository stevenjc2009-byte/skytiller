// rendertest_int.h - internals of the "rendertest" scene (render agent only).
#ifndef SKY_RENDERTEST_INT_H
#define SKY_RENDERTEST_INT_H

#include "../sim/world.h"
#include "../render/camera.h"

#define RT_VIEWS 10

typedef struct {
    World w;
    Camera cam;
    int view;
    int focus;          // craft index the camera follows
    float zoom;         // px per m
    double camDown;     // camera centre moved this far (m) toward the focus body
    float camUp;        // ... and this far (m) up from the craft
    Vec2d rel[WORLD_MAX_CRAFTS];   // craft positions relative to its SOI body
    Vec2d relV[WORLD_MAX_CRAFTS];  // and velocities
    int frames;         // frames since the view was set up
} Rt;

extern Rt g_rt;
extern int g_rtFailLine;

// rendertest_build.c - crafts built from parts, like a player would.
int rt_build_rocket(Craft *out, int full, double t);   // full 0 = upper stage only
int rt_build_lander(Craft *out, double t);
int rt_build_capsule(Craft *out, double t);
void rt_build_astronaut(Craft *out);
void rt_build_shell_half(Craft *out, int def, float w, float height, int left);
void rt_drop_shells(Craft *c, float *w, float *h);
// Put a craft at polar angle `ang` of `body`, `alt` m above the terrain (its
// lowest point, landing feet included), rotation `rot` (world), velocity
// `vrel` relative to the body. Adds it to g_rt.w; returns the index.
int rt_place(Craft *c, int body, double ang, double alt, double rot, Vec2d vrel);
// Set the first engine stage burning at throttle thr.
void rt_ignite(Craft *c, float thr);

void rt_setup(int view);
const char *rt_view_name(int view);

#endif
