// rendertest.c - "rendertest" scene: fixed scripted views that exercise every
// renderer feature (pad, ascent smoke, vacuum plume, re-entry plasma, Moon /
// Mars / Venus surfaces, orbit view, chutes, explosion). Autotest: `cmd rt N`.
// Logs fps, CPU ms and draw count per view ("RT view ...").
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "scene.h"
#include "rendertest_int.h"
#include "../render/planetdraw.h"
#include "../render/craftdraw.h"
#include "../render/fx.h"
#include "../sim/bodies.h"
#include "../sim/terrain.h"
#include "../sim/parts.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../gfx/sprites.h"
#include "../gfx/gfx.h"
#include "../platform/autotest.h"
#include "../platform/timing.h"
#include "../platform/log.h"

#define HALF_PI 1.57079632679
static const char *s_names[RT_VIEWS] = { "pad",  "ascent", "vacuum", "reentry", "moon",
                                         "mars", "venus",  "orbit",  "chutes",  "explosion" };

static Vec2d tangent(double ang) { return v2d(-sin(ang), cos(ang)); }   // CCW along the surface
static Vec2d upv(double ang) { return v2d(cos(ang), sin(ang)); }

// Run the scene forward (crafts drift, smoke builds up) without drawing.
static void advance(float dt, int steps) {
    World *w = &g_rt.w;
    for (int s = 0; s < steps; s++) {
        w->time += (double)dt;
        for (int i = 0; i < WORLD_MAX_CRAFTS; i++) {
            Craft *c = &w->crafts[i];
            if (!c->alive) continue;
            g_rt.rel[i] = v2d_add(g_rt.rel[i], v2d_scale(g_rt.relV[i], (double)dt));
            c->pos = v2d_add(body_pos(c->soi, w->time), g_rt.rel[i]);
            c->vel = v2d_add(body_vel(c->soi, w->time), g_rt.relV[i]);
        }
        fx_emit(w, dt);
        fx_update(dt);
    }
}

static void part_state(Craft *c, int kind, uint8_t set, float anim) {
    for (int i = 0; i < c->nparts; i++)
        if (g_parts[c->parts[i].def].kind == kind) { c->parts[i].state |= set; c->parts[i].anim = anim; }
}

static void setup_reentry(double t) {
    static Craft c;
    double ang = TERRAIN_PAD_ANGLE + 0.3;
    Vec2d v = v2d_add(v2d_scale(tangent(ang), -2100.0), v2d_scale(upv(ang), -700.0));
    rt_build_capsule(&c, t);
    for (int i = 0; i < c.nparts; i++) {
        Part *p = &c.parts[i];
        int sh = g_parts[p->def].kind == PK_HEATSHIELD;
        p->heatFlux = sh ? 4.0e6f : 1.0e6f;  // ~20x plasma flux: near peak entry
        p->temp = g_parts[p->def].maxTemp * (sh ? 0.85f : 0.55f);
    }
    // Heat shield (local -y) faces the air flow.
    g_rt.focus = rt_place(&c, BODY_EARTH, ang, 22000.0, atan2(v.y, v.x) + HALF_PI, v);
    g_rt.zoom = 12.0f;
}

static void setup_surface(int body, double t, int astro) {
    static Craft c, a;
    double ang = 1.2;
    rt_build_lander(&c, t);
    part_state(&c, PK_LEGS, PS_ACTIVE, 1.0f);
    g_rt.focus = rt_place(&c, body, ang, 0.0, ang - HALF_PI, v2d(0.0, 0.0));
    g_rt.zoom = 12.0f;
    g_rt.camUp = 2.0f;
    if (astro) {
        double R = g_bodies[body].radius;
        rt_build_astronaut(&a);
        a.thrustNow = 1.0f;
        rt_place(&a, body, ang - 4.5 / R, 1.2, ang - HALF_PI, v2d(0.0, 0.0));
        g_rt.w.flags[0].body = body;
        g_rt.w.flags[0].ang = ang + 4.0 / R;
        strcpy(g_rt.w.flags[0].label, "RT");
        g_rt.w.nflags = 1;
    }
}

void rt_setup(int view) {
    static Craft c, h;
    World *w = &g_rt.w;
    double t, pad = TERRAIN_PAD_ANGLE;
    if (view < 0 || view >= RT_VIEWS) view = 0;
    world_init(w);
    fx_clear();
    w->time = t = 1000.0;
    memset(g_rt.rel, 0, sizeof g_rt.rel);
    memset(g_rt.relV, 0, sizeof g_rt.relV);
    g_rt.view = view;
    g_rt.frames = 0;
    g_rt.camDown = 0.0;
    g_rt.camUp = 0.0f;
    g_rt.focus = 0;
    switch (view) {
    case 0:   // on the pad, engines off
        rt_build_rocket(&c, 1, t);
        g_rt.focus = rt_place(&c, BODY_EARTH, pad, 0.0, pad - HALF_PI, v2d(0.0, 0.0));
        g_rt.zoom = 7.0f;
        g_rt.camUp = 3.0f;
        break;
    case 1: { // ascent at 8 km, everything burning, smoke trail
        double ang = pad + 0.002, tilt = -0.18;
        Vec2d v = v2d_add(v2d_scale(upv(ang), 330.0), v2d_scale(tangent(ang), -70.0));
        rt_build_rocket(&c, 1, t);
        rt_ignite(&c, 1.0f);
        g_rt.focus = rt_place(&c, BODY_EARTH, ang, 8000.0, ang - HALF_PI + tilt, v);
        g_rt.zoom = 3.0f;
        g_rt.camDown = 25.0;
        advance(1.0f / 30.0f, 90);
        break;
    }
    case 2: { // 40 km: upper stage, vacuum plume, fairing halves drifting off
        double ang = pad + 0.05;
        Vec2d v = v2d_add(v2d_scale(upv(ang), 600.0), v2d_scale(tangent(ang), -1500.0));
        float hgt = 3.0f, wid = 2.0f;
        int i;
        rt_build_rocket(&c, 0, t);
        rt_ignite(&c, 1.0f);
        rt_drop_shells(&c, &wid, &hgt);
        g_rt.focus = rt_place(&c, BODY_EARTH, ang, 40000.0, ang - HALF_PI - 0.9, v);
        for (i = 0; i < 2; i++) {
            Vec2d side = v2d_scale(tangent(ang), i ? 9.0 : -7.0);
            rt_build_shell_half(&h, P_FAIRING_SHELL, wid, hgt, i);
            int k = rt_place(&h, BODY_EARTH, ang, 40012.0, ang - HALF_PI - 0.9 + (i ? 0.5 : -0.4), v);
            if (k >= 0) g_rt.rel[k] = v2d_add(g_rt.rel[k], side);
        }
        g_rt.zoom = 9.0f;
        g_rt.camDown = 4.0;
        break;
    }
    case 3: setup_reentry(t); advance(1.0f / 30.0f, 20); break;
    case 4: setup_surface(BODY_MOON, t, 1); break;
    case 5: setup_surface(BODY_MARS, t, 0); break;
    case 6: { // Venus: capsule under a half-open chute
        double ang = 2.0;
        rt_build_capsule(&c, t);
        part_state(&c, PK_CHUTE, PS_ACTIVE, 0.8f);
        g_rt.focus = rt_place(&c, BODY_VENUS, ang, 6000.0, ang - HALF_PI, v2d_scale(upv(ang), -60.0));
        g_rt.zoom = 9.0f;
        g_rt.camUp = 8.0f;
        break;
    }
    case 7: { // orbit, 300 km over Earth
        double ang = pad + 0.6;
        rt_build_rocket(&c, 0, t);
        g_rt.focus = rt_place(&c, BODY_EARTH, ang, 300000.0, ang, v2d_scale(tangent(ang), 1900.0));
        g_rt.zoom = 0.00035f;
        g_rt.camDown = 250000.0;
        break;
    }
    case 8: { // descent under full chute
        double ang = pad + 0.004;
        rt_build_capsule(&c, t);
        part_state(&c, PK_CHUTE, PS_ACTIVE | PS_CHUTE_FULL, 1.0f);
        g_rt.focus = rt_place(&c, BODY_EARTH, ang, 1500.0, ang - HALF_PI,
                              v2d_add(v2d_scale(upv(ang), -7.5), v2d_scale(tangent(ang), 3.0)));
        g_rt.zoom = 8.0f;
        g_rt.camUp = 7.0f;
        break;
    }
    case 9: { // rocket blowing up on the pad
        Craft *r;
        rt_build_rocket(&c, 1, t);
        g_rt.focus = rt_place(&c, BODY_EARTH, pad, 0.0, pad - HALF_PI, v2d(0.0, 0.0));
        if (g_rt.focus < 0) break;
        r = &w->crafts[g_rt.focus];
        for (int i = 0; i < r->nparts; i++)
            if (r->parts[i].attach == ATT_SIDE_L || r->parts[i].attach == ATT_SIDE_R) r->parts[i].state |= PS_DESTROYED;
        world_push_event(w, EV_EXPLODE, craft_local_to_world(r, v2f(0.0f, -4.0f)), r->vel, 7.0f, g_rt.focus, -1);
        world_push_event(w, EV_EXPLODE, craft_local_to_world(r, v2f(3.0f, -8.0f)), r->vel, 4.0f, g_rt.focus, -1);
        fx_on_events(w);
        w->nevents = 0;
        advance(1.0f / 30.0f, 7);
        g_rt.zoom = 4.0f;
        g_rt.camUp = 4.0f;
        break;
    }
    }
    if (g_rt.focus < 0) g_rt.focus = 0;   // build failed (logged): look at slot 0, never index -1
    log_printf("RT setup view %d (%s) crafts focus %d", view, s_names[view], g_rt.focus);
}

static bool rt_cmd(const char *text) {
    if (strncmp(text, "rt ", 3) != 0) return false;
    rt_setup(atoi(text + 3));
    return true;
}

static void rt_enter(void *arg) {
    (void)arg;
    fx_init();
    autotest_set_cmd_handler(rt_cmd);
    rt_setup(0);
}

static void rt_update(float dt) {
    if (g_rt.view == 9 && g_rt.frames > 0) return;   // freeze the explosion for the shot
    advance(dt, 1);
}

static void place_camera(void) {
    const World *w = &g_rt.w;
    const Craft *c = &w->crafts[g_rt.focus];
    Vec2d bp = body_pos(c->soi, w->time), up = v2d_norm(v2d_sub(c->pos, bp));
    Camera *cam = &g_rt.cam;
    camera_init(cam, TOP_W * 0.5f, TOP_H * 0.5f);
    cam->pos = v2d_add(c->pos, v2d_scale(up, (double)g_rt.camUp - g_rt.camDown));
    cam->scale = g_rt.zoom;
    cam->rot = camera_up_rot(bp, c->pos);
}

// Planted flags: the flag sprite (pole at its left) standing on the ground.
static void draw_flags(void) {
    const World *w = &g_rt.w;
    int spr = spr_parts_find("flag");
    if (spr < 0 || spr >= gfx_sheet_count(SHEET_PARTS)) return;
    for (int i = 0; i < w->nflags; i++) {
        const Flag *f = &w->flags[i];
        double R = g_bodies[f->body].radius + terrain_height(f->body, f->ang);
        Vec2d base = v2d_add(body_pos(f->body, w->time), v2d_scale(upv(f->ang), R));
        Vec2f s = camera_to_screen(&g_rt.cam, base);
        float k = g_rt.cam.scale / PARTS_PX_PER_M, sw, sh;
        draw_sprite_size(SHEET_PARTS, spr, &sw, &sh);
        // Pole is the 2 px column at x = 3..4 of the art: pivot on its centre.
        draw_sprite(SHEET_PARTS, spr, s.x, s.y, sw > 0.0f ? 4.0f / sw : 0.125f, 1.0f, camera_sprite_rot(&g_rt.cam, f->ang - HALF_PI),
                    k, k, COL_WHITE, false);
    }
}

static void rt_draw_top(void) {
    font_set_tall(false);   // debug screen: always normal text
    const World *w = &g_rt.w;
    int i;
    place_camera();
    planetdraw_world(&g_rt.cam, w->time, w->crafts[g_rt.focus].soi, (float)TOP_W, (float)TOP_H);
    fx_draw_back(&g_rt.cam, w->time);
    draw_flags();
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w->crafts[i].alive) craftdraw_craft(&g_rt.cam, &w->crafts[i], w->time, CD_FLAMES | CD_PLASMA);
    fx_draw_front(&g_rt.cam, w->time);
}

static void rt_draw_bottom(void) {
    font_set_tall(false);
    int n = draw_count();
    draw_gradient_v(0.0f, 0.0f, (float)BOT_W, (float)TOP_H, RGB(20, 24, 32), RGB(8, 10, 14));
    font_drawf(12.0f, 12.0f, 1.0f, RGB(230, 232, 236), FONT_LEFT, "RENDERTEST %d: %s", g_rt.view,
               s_names[g_rt.view]);
    font_drawf(12.0f, 40.0f, 1.0f, RGB(170, 176, 186), FONT_LEFT, "FPS %.1f  CPU %.1f MS", (double)timing_fps(),
               (double)timing_cpu_ms());
    font_drawf(12.0f, 60.0f, 1.0f, RGB(170, 176, 186), FONT_LEFT, "DRAWS %d  DROPPED %d  FX %d", n,
               draw_dropped(), fx_count());
    g_rt.frames++;
    if (g_rt.frames == 75)
        log_printf("RT view %d %s fps %.1f cpu %.1f ms max %.1f draws %d dropped %d fx %d", g_rt.view,
                   s_names[g_rt.view], (double)timing_fps(), (double)timing_cpu_ms(),
                   (double)timing_cpu_ms_max(), draw_count(), draw_dropped(), fx_count());
}

const Scene scene_rendertest = {
    .name = "rendertest",
    .enter = rt_enter,
    .update = rt_update,
    .draw_top = rt_draw_top,
    .draw_bottom = rt_draw_bottom,
};
