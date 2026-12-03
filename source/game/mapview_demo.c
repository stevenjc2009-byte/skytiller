// mapview_demo.c - emulator test hook for the orbital map (AUTOTEST builds only).
// `cmd mapdemo` builds a small world (craft in an Earth orbit, a transfer to the
// Moon, debris, a flag) and switches to the internal scene "maptest" that only
// shows the map. Extra debug commands: mapfocus NAME, mapscale EXP10, mapsel N, mapact N
// (control craft N), mapfollow, taporbit F (tap the orbit F of a period ahead; hyperbola: F h),
// mapcrowd N (N more crafts), node new|done|clear|exec, node t S (in S s), node pro|rad M/S,
// mapships (other players' ships close to the active one), tapship I,
// tapseg K PART F, node add AT S|sel K|del, planstate, mapenc (node a third of the way along the encounter path), nodestate (one log line).
#ifdef AUTOTEST

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "game.h"
#include "scene.h"
#include "mapview_int.h"
#include "../gfx/draw.h"
#include "../platform/autotest.h"
#include "../platform/log.h"
#include "../sim/blueprint.h"
#include "../sim/parts.h"

static int add_craft(World *w, const char *name, CraftKind kind, int body, double rp, double ra,
                     double theta, int dir) {
    Craft bp, c;
    double gm = g_bodies[body].gm, a = 0.5 * (rp + ra), vp = sqrt(gm * (2.0 / rp - 1.0 / a));
    Vec2d up = v2d(cos(theta), sin(theta)), bpos = body_pos(body, w->time);
    int i;
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_TANK_1x1, 0, ATT_BOTTOM, 0.0f, 0);
    blueprint_layout(&bp);
    blueprint_autostage(&bp);
    blueprint_spawn(&bp, &c, w->time, w->nextUid++, 0);
    snprintf(c.name, sizeof c.name, "%s", name);
    c.kind = kind;
    c.soi = body;
    c.grounded = 0; c.parked = 0; c.onRails = 1; c.restFrames = 0;
    c.pos = v2d_add(bpos, v2d_scale(up, rp));
    c.vel = v2d_add(body_vel(body, w->time), v2d_scale(v2d_perp(up), vp * (double)dir));
    c.rot = theta + (dir > 0 ? 0.0 : SKY_PI);          // nose along the velocity
    c.altitude = (float)(rp - g_bodies[body].radius);
    orbit_from_state(&c.orbit, body, gm, v2d_sub(c.pos, bpos), v2d_sub(c.vel, body_vel(body, w->time)), w->time);
    i = world_add_craft(w, &c);
    return i;
}

static void demo_enter(void *arg) { (void)arg; }
static void demo_update(float dt) { world_step(&g_game.world, (double)dt); mapview_update(&g_game.world, dt); }
static void demo_top(void) { mapview_draw_top(&g_game.world); }
static void demo_bottom(void) { mapview_draw_bottom(&g_game.world); }

const Scene scene_maptest = { "maptest", demo_enter, NULL, demo_update, demo_top, demo_bottom };

static void build_world(void) {
    World *w = &g_game.world;
    double R = g_bodies[BODY_EARTH].radius, a, T, dT, thMoon;
    double rpT = R + 2.0e5, raT = g_bodies[BODY_MOON].orbitRadius - 1.0e6;
    int i;
    world_init(w);
    i = add_craft(w, "ORBITER", CRAFT_ROCKET, BODY_EARTH, R + 2.0e5, R + 4.0e6, 0.8, 1);
    world_set_active(w, i);
    // Moon transfer: apoapsis lands where the Moon will be half a period later
    a = 0.5 * (rpT + raT);
    T = SKY_TAU * sqrt(a * a * a / g_bodies[BODY_EARTH].gm);
    dT = 0.5 * T;
    thMoon = g_bodies[BODY_MOON].phase0 + SKY_TAU / body_period(BODY_MOON) * dT;
    add_craft(w, "LUNAR-1", CRAFT_ROCKET, BODY_EARTH, rpT, raT, thMoon - SKY_PI, 1);
    add_craft(w, "STAGE", CRAFT_DEBRIS, BODY_EARTH, R + 1.2e5, R + 9.0e5, 3.9, 1);
    add_craft(w, "PROBE", CRAFT_ROCKET, BODY_EARTH, R + 1.5e6, R + 1.6e6, 2.2, -1);
    w->flags[0].body = BODY_MOON; w->flags[0].ang = 1.0; snprintf(w->flags[0].label, 12, "FIRST");
    w->nflags = 1;
    g_game.flightActive = 1;
}

// N more crafts in assorted Earth orbits (crowded craft list).
static void crowd(int n) {
    World *w = &g_game.world;
    double R = g_bodies[BODY_EARTH].radius;
    char nm[16];
    int k;
    for (k = 0; k < n; k++) {
        snprintf(nm, sizeof nm, "SAT-%02d", k + 1);
        if (add_craft(w, nm, k % 4 == 3 ? CRAFT_DEBRIS : CRAFT_ROCKET, BODY_EARTH, R + 3.0e5 + 2.5e5 * (double)k,
                      R + 6.0e5 + 4.0e5 * (double)k, 0.37 * (double)k, 1) < 0)
            break;
    }
    log_printf("mapcrowd: added %d", k);
}

static bool node_cmd(const char *t) {
    World *w = &g_game.world;
    MvNode *n = &g_node;
    Orbit o;
    if (strcmp(t, "new") == 0)
        return mv_orbit_of(w, w->active, &o) && mv_node_add(w, &o, NULL, w->time + 0.25 * (isfinite(o.period) ? o.period : 2400.0));
    if (strncmp(t, "t ", 2) == 0) { mv_node_set_t(w, w->time + atof(t + 2)); return true; }
    if (strcmp(t, "done") == 0) { n->editing = 0; return true; }
    if (strcmp(t, "clear") == 0) { mv_node_clear("cmd"); return true; }
    if (strcmp(t, "exec") == 0) { g_plan.execReq = 1; return true; }
    if (strncmp(t, "add ", 4) == 0) {   // add AT S [moon]: node AT in the list, in S s, round the body of the one before
        int at = t[4] - '0';
        return at > 0 && at <= g_plan.count &&
               mv_plan_add(w, at, strstr(t, "moon") ? BODY_MOON : g_plan.n[at - 1].body, w->time + atof(t + 6));
    }
    if (strncmp(t, "sel ", 4) == 0) { mv_plan_select(t[4] - '0'); return true; }
    if (strcmp(t, "del") == 0) { mv_plan_delete(w); return true; }
    if (strncmp(t, "pro ", 4) == 0) { n->pro = atof(t + 4); n->dirty = 1; return true; }
    if (strncmp(t, "rad ", 4) == 0) { n->rad = atof(t + 4); n->dirty = 1; return true; }
    return false;
}

static bool map_cmd(const char *t) {
    if (strcmp(t, "mapdemo") == 0) {
        if (!scene_find("maptest")) scene_register(&scene_maptest);
        build_world();
        mapview_open(&g_game.world);
        scene_set_by_name("maptest", NULL);
        log_printf("mapdemo: world built, %d crafts", 4);
        return true;
    }
    if (strncmp(t, "mapfocus ", 9) == 0) {
        int i;
        for (i = 0; i < BODY_COUNT; i++)
            if (strcasecmp(t + 9, g_bodies[i].name) == 0) { mv_set_focus(i); return true; }
        return false;
    }
    if (strncmp(t, "mapscale ", 9) == 0) {   // log10 of pixels per metre
        g_map.scale = powf(10.0f, (float)atof(t + 9));
        mv_clamp_zoom(&g_game.world);
        return true;
    }
    if (strncmp(t, "mapsel ", 7) == 0) { mv_select_craft(&g_game.world, atoi(t + 7)); return true; }
    if (strncmp(t, "mapact ", 7) == 0) {
        world_set_active(&g_game.world, atoi(t + 7));
        mv_select_craft(&g_game.world, atoi(t + 7));
        return true;
    }
    if (strncmp(t, "taporbit ", 9) == 0) {
        World *w = &g_game.world;
        MvFrame f;
        Orbit o;
        Vec2d r, v;
        Vec2f q;
        if (!mv_orbit_of(w, w->active, &o)) return false;
        mv_frame(&f, w);
        orbit_state_at(&o, w->time + atof(t + 9) * (isfinite(o.period) ? o.period : 3600.0), &r, &v);
        q = camera_to_screen(&f.cam, v2d_add(f.body[o.body], r));
        log_printf("taporbit: %.0f %.0f -> %d", (double)q.x, (double)q.y, mv_popup_tap_map(w, (int)q.x, (int)q.y));
        return true;
    }
    if (strncmp(t, "tapship ", 8) == 0) {
        World *w = &g_game.world;
        MvFrame f;
        Vec2f q;
        int i = atoi(t + 8);
        if (!mv_craft_ok(w, i)) return false;
        mv_frame(&f, w);
        q = camera_to_screen(&f.cam, w->crafts[i].pos);
        log_printf("tapship: %.0f %.0f -> %d ship=%d", (double)q.x, (double)q.y, mv_popup_tap_map(w, (int)q.x, (int)q.y), mv_ship_open());
        return true;
    }
    if (strncmp(t, "tapseg ", 7) == 0) {   // tapseg NODE PART F: tap the path after a node, F (0..1) along it
        World *w = &g_game.world;
        MvFrame f;
        MvSeg s;
        Vec2f q;
        int k = t[7] - '0', part = t[9] - '0';
        if (!mv_plan_seg(w, k, part, &s)) return false;
        mv_frame(&f, w);
        q = camera_to_screen(&f.cam, v2d_add(s.centre, s.p->p[(int)(atof(t + 11) * (double)(s.p->n - 1))]));
        log_printf("tapseg: %.0f %.0f -> %d", (double)q.x, (double)q.y, mv_popup_tap_map(w, (int)q.x, (int)q.y));
        return true;
    }
    if (strcmp(t, "mapships") == 0) {   // the other player's ships and one of mine close to the active one
        World *w = &g_game.world;
        extern int nethud_map_test;
        int k;
        nethud_map_test = 1;
        for (k = 0; k < 4; k++) {
            int i = add_craft(w, k < 3 ? "ORION" : "TUG", CRAFT_ROCKET, BODY_EARTH, g_bodies[BODY_EARTH].radius + 2.0e5,
                              g_bodies[BODY_EARTH].radius + 4.0e6, 0.8 + 0.004 * (double)(k + 1), 1);
            if (i >= 0 && k < 3) w->crafts[i].remote = (uint8_t)(k % 2 + 1);
        }
        return true;
    }
    if (strcmp(t, "planstate") == 0) {
        int k;
        for (k = 0; k < g_plan.count; k++) {
            const MvNode *n = &g_plan.n[k];
            log_printf("plan: %d%s no=%d body=%s t_in=%.0f pro=%.1f rad=%.1f via=%d bad=%d orphan=%d burn=%.1f after pe=%.0f ap=%.0f enc=%d",
                       k, k == g_plan.sel ? "*" : "", mv_plan_no(k), g_bodies[n->body].name, n->t - g_game.world.time, n->pro,
                       n->rad, n->via, n->bad, n->orphan, n->burnTime, n->pr.after.rp - g_bodies[n->body].radius,
                       n->pr.after.ra - g_bodies[n->body].radius, n->pr.enc);
        }
        return true;
    }
    if (strcmp(t, "mapfollow") == 0) { mv_follow_craft(&g_game.world, g_map.sel); return true; }
    if (strcmp(t, "mapenc") == 0) {
        World *w = &g_game.world;
        Orbit o;
        const Encounter *e = mv_orbit_of(w, w->active, &o) ? mv_encounter(w, w->active, &o) : NULL;
        if (!e || !e->inOk) return false;
        return mv_node_add(w, &e->in, e, e->tEnter + (orbit__tau_from_chi(&e->in, e->path.c0 * 0.4) -
                                                     orbit__tau_from_chi(&e->in, e->path.c0))) != 0;
    }
    if (strncmp(t, "mapwarp ", 8) == 0) { g_game.world.warpIndex = atoi(t + 8); return true; }
    if (strncmp(t, "mapcrowd ", 9) == 0) { crowd(atoi(t + 9)); return true; }
    if (strncmp(t, "node ", 5) == 0) return node_cmd(t + 5);
    if (strcmp(t, "nodestate") == 0) {
        const MnvPredict *p = &g_node.pr;
        double R = g_bodies[g_node.body].radius;
        log_printf("nodestate: has=%d edit=%d t_in=%.0f pro=%.2f rad=%.2f dv=%.2f left=%.2f frozen=%d burn=%.1f "
                   "ok=%d new_ap=%.0f new_pe=%.0f enc=%d child=%s pe_alt=%.0f exits=%d impact=%d n=%d/%d/%d",
                   g_node.has, g_node.editing, g_node.t - g_game.world.time, g_node.pro, g_node.rad, p->dv,
                   g_node.left, g_node.frozen, g_node.burnTime, p->ok, p->after.ra - R, p->after.rp - R, p->enc,
                   p->enc ? g_bodies[p->child].name : "-", p->peAlt, p->exits, p->impact, g_node.path.n,
                   g_node.inner.n, g_node.outer.n);
        return true;
    }
    if (strcmp(t, "mapstats") == 0) {
        log_printf("mapstats: draws=%d dropped=%d focus=%s scale=%g", draw_count(), draw_dropped(),
                   g_bodies[g_map.focus].name, (double)g_map.scale);
        return true;
    }
    return false;
}

__attribute__((constructor)) static void map_demo_hook(void) { autotest_set_cmd_handler(map_cmd); }

#endif
