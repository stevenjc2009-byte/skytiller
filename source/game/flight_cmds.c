// flight_cmds.c - emulator test commands for the flight scene (AUTOTEST builds only),
// used from scripts as `cmd TEXT`:
//   demo NAME          build a demo design (demo.h), launch it, go to the flight scene
//   alt M [BODY]       put the active craft M metres above the ground (still air inside
//                      the atmosphere, circular orbit above it), nose up
//   orbit BODY ALT     circular prograde orbit ALT m above BODY's mean radius
//   land BODY          stand the active craft on BODY's surface, legs out
//   tp BODY orbit|land|view   the DEBUG MENU teleport (debugmenu.h): sunlit circular orbit /
//                      upright at rest on the ground / orbit + whole-planet picture
//   vel VT VR          set velocity (m/s) relative to the SOI body: tangential, radial
//   point pro|retro|up turn the nose prograde / retrograde / straight up
//   sea MODE ALT       the active craft ALT m above Earth's sea, at rest, upright. MODE day /
//                      night: open sea under / away from the Sun; shoreday / shorenight:
//                      40 m out from a coast (beach on screen to the left)
//   throttle F, warp N, zoom Z, fstate (logs the flight numbers)
//   wreck              the active craft is lost (crash panel); extra [debris] copies it 40 m away,
//   nohud 0|1          flight panels on the top screen hidden (clean pictures)
//   flags N, eva       set the flag count / press EVA (flight_act_eva), evapod cycles the EVA pod
//   debris N           N small debris crafts scattered 60 m..2 km around the active craft
//   fxflood N          N x 50 smoke puffs at the active craft (fills the 600-effect pool)
#ifdef AUTOTEST

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "debugmenu.h"
#include "demo.h"
#include "flight.h"
#include "flight_fmt.h"
#include "mapview_int.h"
#include "scene.h"
#include "../platform/autotest.h"
#include "../platform/log.h"
#include "../render/fx.h"
#include "../render/fx_int.h"
#include "../sim/blueprint.h"
#include "../sim/bodies.h"
#include "../sim/goals.h"
#include "../sim/terrain.h"

int g_autotestNoHud;

#define PI_D 3.14159265358979323846

static Craft *cmd_craft(void) {
    World *w = &g_game.world;
    if (w->active < 0 || w->active >= WORLD_MAX_CRAFTS || !w->crafts[w->active].alive) return NULL;
    return &w->crafts[w->active];
}

static int body_by_name(const char *s) {
    int i;
    for (i = 0; i < BODY_COUNT; i++)
        if (strncasecmp(s, g_bodies[i].name, strlen(g_bodies[i].name)) == 0) return i;
    return -1;
}

// Teleport side effects: no warp, no stale g-force / smoke / events.
static void after_teleport(Craft *c) {
    g_game.world.warpIndex = 0;
    g_game.world.nevents = 0;
    g_fl.prevValid = 0;
    g_fl.gforce = 0.0f;
    g_fl.wasGrounded = 0;
    fx_clear();
    log_printf("fcmd: placed craft %d soi=%s", g_game.world.active, g_bodies[c->soi].name);
}

static void place(Craft *c, int body, double ang, double R, double vr, double vt, double rot) {
    World *w = &g_game.world;
    Vec2d e = v2d(cos(ang), sin(ang)), t = v2d(-sin(ang), cos(ang));
    c->soi = body;
    c->pos = v2d_add(body_pos(body, w->time), v2d_scale(e, R));
    c->vel = v2d_add(body_vel(body, w->time), v2d_add(v2d_scale(e, vr), v2d_scale(t, vt)));
    c->rot = rot;
    c->angv = 0.0;
    c->grounded = c->parked = c->onRails = 0;
    c->restFrames = 0;
    after_teleport(c);
}

static void cmd_alt(Craft *c, double alt, int body) {
    double ang = PI_D * 0.5, R, vt = 0.0;
    const Body *b = &g_bodies[body];
    if (c->soi == body) {  // same body: stay above the current spot (e.g. after `land`)
        Vec2d r = v2d_sub(c->pos, body_pos(body, g_game.world.time));
        ang = atan2(r.y, r.x);
    }
    R = b->radius + terrain_surface(body, ang) + alt;   // above the sea where there is one
    if (alt > b->atmoHeight && alt > b->terrainAmp * 1.2 + 500.0) vt = sqrt(b->gm / R);
    place(c, body, ang, R, 0.0, vt, ang - PI_D * 0.5);
}

// Lowest point of the craft below its centre of mass (local y, legs at their feet).
static float lowest_below_com(const Craft *c) {
    float lo = 1e9f;
    int i;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        float y = p->y - g_parts[p->def].h * 0.5f;   // legs: the foot when it swings below the part
        if (g_parts[p->def].kind == PK_LEGS && part_leg_foot(p).y < y) y = part_leg_foot(p).y;
        if (y < lo) lo = y;
    }
    return c->com.y - lo;
}

static void cmd_land(Craft *c, int body, double at) {   // at: polar angle (a slope), 0 = the flattest spot
    double best = PI_D * 0.5, bestS = 1e30, ang, s, h;
    int i;
    for (i = -40; i <= 40; i++) {  // flattest spot within ~2 degrees of the top
        ang = PI_D * 0.5 + (double)i * 0.001;
        terrain_height_slope(body, ang, &s);
        s = fabs(s) / g_bodies[body].radius;
        if (s < bestS) { bestS = s; best = ang; }
    }
    if (at != 0.0) best = at;
    for (i = 0; i < c->nparts; i++)
        if (g_parts[c->parts[i].def].kind == PK_LEGS) {
            c->parts[i].state |= PS_ACTIVE;
            c->parts[i].anim = 1.0f;
        }
    craft_recompute(c);
    h = terrain_height(body, best);
    place(c, body, best, g_bodies[body].radius + h + (double)lowest_below_com(c) + (at != 0.0 ? 1.5 : 0.3), 0.0, 0.0,
          best - PI_D * 0.5);
    c->throttle = 0.0f;
    log_printf("fcmd: land %s ang=%.4f slope=%.4f", g_bodies[body].name, best, bestS);
}

static int sea_ok(double a, double R, double sea, int shore) {
    int k;
    if (shore)   // the coast 40 m to the +angle side (screen left with the nose up)
        return terrain_height(BODY_EARTH, a) < sea - 1.0 && terrain_height(BODY_EARTH, a + 40.0 / R) < sea &&
               terrain_height(BODY_EARTH, a + 45.0 / R) >= sea;
    for (k = -6; k <= 6; k++)
        if (terrain_height(BODY_EARTH, a + (double)k * 50.0 / R) > sea - 60.0) return 0;
    return 1;
}

static void cmd_sea(Craft *c, const char *mode, double alt) {
    const World *w = &g_game.world;
    Vec2d sd = v2d_sub(body_pos(BODY_SUN, w->time), body_pos(BODY_EARTH, w->time));
    double R = g_bodies[BODY_EARTH].radius, sea = terrain_sea_level(BODY_EARTH), a = 0.0, d;
    double want = atan2(sd.y, sd.x) + (strstr(mode, "night") ? PI_D : 0.0);
    int shore = strncmp(mode, "shore", 5) == 0, found = 0;
    for (d = 0.0; d < PI_D && !found; d += 5.0 / R) {   // nearest spot to the wanted sun angle
        if (sea_ok(want + d, R, sea, shore)) { a = want + d; found = 1; }
        else if (sea_ok(want - d, R, sea, shore)) { a = want - d; found = 1; }
    }
    if (!found) { log_printf("fcmd: sea %s: no spot", mode); return; }
    place(c, BODY_EARTH, a, R + sea + alt + (double)lowest_below_com(c), 0.0, 0.0, a - PI_D * 0.5);
    c->throttle = 0.0f;
    log_printf("fcmd: sea %s ang=%.5f ground=%.1f sea=%.1f", mode, a, terrain_height(BODY_EARTH, a), sea);
}

static void cmd_point(Craft *c, const char *how) {
    const World *w = &g_game.world;
    Vec2d r = v2d_sub(c->pos, body_pos(c->soi, w->time));
    Vec2d v = v2d_sub(c->vel, body_vel(c->soi, w->time));
    double pro = atan2(-v.x, v.y);
    if (strcmp(how, "retro") == 0) c->rot = pro + PI_D;
    else if (strcmp(how, "pro") == 0) c->rot = pro;
    else c->rot = atan2(r.y, r.x) - PI_D * 0.5;
    c->angv = 0.0;
}

static int alive_count(void) {
    int i, n = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) n += g_game.world.crafts[i].alive;
    return n;
}

static void cmd_state(void) {
    const World *w = &g_game.world;
    const Craft *c = cmd_craft();
    Vec2d r, v;
    double rl, R;
    Orbit o;
    if (!c) {
        double ca = -1.0;   // held camera height over the ground (crash view)
        if (g_fl.camSoi1 > 0) {
            int b = g_fl.camSoi1 - 1;
            r = v2d_sub(g_fl.cam.pos, body_pos(b, w->time));
            ca = v2d_len(r) - g_bodies[b].radius - terrain_surface(b, atan2(r.y, r.x));
        }
        log_printf("fstate: no craft destroyedT=%.1f camalt=%.1f scale=%.2f fx=%d", (double)g_fl.destroyedT,
                   ca, (double)g_fl.cam.scale, fx_count());
        return;
    }
    r = v2d_sub(c->pos, body_pos(c->soi, w->time));
    v = v2d_sub(c->vel, body_vel(c->soi, w->time));
    rl = v2d_len(r);
    R = g_bodies[c->soi].radius;
    orbit_from_state(&o, c->soi, g_bodies[c->soi].gm, r, v, w->time);
    log_printf("fstate: body=%s alt=%.0f terr=%.1f vs=%.1f hs=%.1f ap=%.0f pe=%.0f thr=%.2f "
               "stage=%d/%d crafts=%d active=%d kind=%d grounded=%d warp=%d destroyed=%.1f fx=%d "
               "crew=%d flags=%d g=%.2f zoom=%.1f",
               g_bodies[c->soi].name, rl - R, (double)c->altitude, v2d_dot(v, r) / rl,
               (v.y * r.x - v.x * r.y) / rl, isfinite(o.ra) ? o.ra - R : -1.0, o.rp - R,
               (double)c->throttle, c->nextStage, craft_max_stage(c) + 1,
               alive_count(),
               w->active, (int)c->kind, c->grounded, w->warpIndex, (double)g_fl.destroyedT,
               fx_count(), c->crew, w->nflags, (double)g_fl.gforce, (double)g_fl.zoom);
}

// One short line after a teleport: is the craft where `tp` should have left it?
static void cmd_tpcheck(void) {
    const World *w = &g_game.world;
    const Craft *c = cmd_craft();
    Vec2d r, v;
    double tilt;
    if (!c) { log_printf("tpcheck: NO CRAFT"); return; }
    r = v2d_sub(c->pos, body_pos(c->soi, w->time));
    v = v2d_sub(c->vel, body_vel(c->soi, w->time));
    tilt = fabs(remainder(c->rot - (atan2(r.y, r.x) - PI_D * 0.5), 2.0 * PI_D)) * 180.0 / PI_D;
    log_printf("tpcheck: %s soi_ok=%d gnd=%d parked=%d rails=%d warp=%d dead=%.1f speed=%.2f tilt=%.1f alt=%.1f",
               g_bodies[c->soi].name, body_soi_at(c->pos, w->time) == c->soi, c->grounded, c->parked,
               c->onRails, w->warpIndex, (double)g_fl.destroyedT, v2d_len(v), tilt, (double)c->altitude);
}

// N one-part debris crafts around the active craft, drifting with it (TECH-3 dot LOD check).
static void cmd_debris(const Craft *a, int n) {
    Craft bp, d;
    int i, ci, pod;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_TANK_2x2);
    (void)pod;
    for (i = 0; i < n; i++) {
        double ang = 0.7 + 2.4 * (double)i, dist = 60.0 + 2000.0 * (double)i / (double)(n > 1 ? n - 1 : 1);
        blueprint_spawn(&bp, &d, g_game.world.time, 0, 0);
        d.kind = CRAFT_DEBRIS;
        d.soi = a->soi;
        d.grounded = 0;
        d.restFrames = 0;
        d.rot = (double)i;
        d.pos = v2d_add(a->pos, v2d(cos(ang) * dist, sin(ang) * dist));
        d.vel = a->vel;
        ci = world_add_craft(&g_game.world, &d);
        if (ci < 0) break;
    }
    for (i = ci = 0; i < WORLD_MAX_CRAFTS; i++) ci += g_game.world.crafts[i].alive;
    log_printf("fcmd: debris %d requested, %d crafts alive", n, ci);
}

static bool flight_cmd(const char *t) {
    Craft *c = cmd_craft();
    char a[16] = "", b[16] = "";
    if (strncmp(t, "demo ", 5) == 0) {
        char msg[48];
        if (demo_build(t + 5, &g_game.blueprint) != 0) {
            log_printf("fcmd: demo '%s' failed to build", t + 5);
            return true;
        }
        snprintf(g_game.bpName, sizeof g_game.bpName, "%s", g_game.blueprint.name);
        if (game_launch(msg, (int)sizeof msg) != 0) {
            log_printf("fcmd: demo launch failed: %s", msg);
            return true;
        }
        flight_reset_state();
        if (scene_current() != scene_find("flight")) scene_set_by_name("flight", NULL);
        log_printf("fcmd: demo %s launched parts=%d", t + 5, g_game.world.crafts[g_game.world.active].nparts);
        return true;
    }
    if (strcmp(t, "fstate") == 0) { cmd_state(); return true; }
    if (strcmp(t, "mapstate") == 0) {   // the map view: open, craft held (uid), selected, zoom, offset
        const World *w = &g_game.world;
        log_printf("mapstate: open=%d follow=%d followUid=%d sel=%d scale=%.6g pan=%.1f,%.1f", g_map.open, g_map.follow,
                   g_map.follow >= 0 ? w->crafts[g_map.follow].uid : 0, g_map.sel, (double)g_map.scale, g_map.pan.x,
                   g_map.pan.y);
        return true;
    }
    if (strncmp(t, "autosave ", 9) == 0) { flight_autosave_interval(atof(t + 9)); return true; }   // game seconds, 0 = default
    if (strcmp(t, "goals") == 0) {   // log the goal list: one line, per body the ticked kinds
        const World *w = &g_game.world;
        int b, d, n;
        char line[200];
        int len = 0;
        goals_count(w, &d, &n);
        len += snprintf(line, sizeof line, "goals: %d/%d", d, n);
        for (b = 0; b < BODY_COUNT && len < 180; b++)
            if (w->goals[b]) len += snprintf(line + len, sizeof line - (size_t)len, " %s=%d", g_bodies[b].name, w->goals[b]);
        log_printf("%s", line);
        return true;
    }
    if (strcmp(t, "tpcheck") == 0) { cmd_tpcheck(); return true; }
    if (strncmp(t, "throttle ", 9) == 0 && c) { c->throttle = clampf((float)atof(t + 9), 0.0f, 1.0f); return true; }
    if (strncmp(t, "warp ", 5) == 0) {
        g_game.world.warpIndex = world_clamp_warp(&g_game.world, atoi(t + 5));
        log_printf("fcmd: warp %d", g_game.world.warpIndex);
        return true;
    }
    if (strncmp(t, "nohud ", 6) == 0) { g_autotestNoHud = atoi(t + 6); return true; }
    if (strncmp(t, "zoom ", 5) == 0) {
        g_fl.zoomTarget = g_fl.zoom = clampf((float)atof(t + 5), FLIGHT_ZOOM_MIN, FLIGHT_ZOOM_MAX);
        return true;
    }
    if (strncmp(t, "flags ", 6) == 0) { g_game.world.nflags = atoi(t + 6); return true; }
    if (strcmp(t, "eva") == 0) { flight_act_eva(); return true; }
    if (strcmp(t, "evapod") == 0) { flight_act_eva_pod(); return true; }
    if (c && strcmp(t, "wreck") == 0) { c->alive = 0; return true; }
    if (c && strncmp(t, "extra", 5) == 0) {
        Craft e = *c;
        e.pos = v2d_add(c->pos, v2d_rot(v2d(40.0, 0.0), c->rot));
        if (strstr(t, "debris")) e.kind = CRAFT_DEBRIS;
        log_printf("fcmd: extra craft -> slot %d", world_add_craft(&g_game.world, &e));
        return true;
    }
    if (!c) return false;
    if (strncmp(t, "debris ", 7) == 0) { cmd_debris(c, atoi(t + 7)); return true; }
    if (strncmp(t, "fxflood ", 8) == 0) {
        int i, n = atoi(t + 8);
        for (i = 0; i < n; i++)
            fx_spawn_puff(c->soi, v2d_add(c->pos, v2d((double)(i % 7) * 3.0, 0.0)), c->vel, 6.0f,
                          FX_RGB(160, 150, 140), 50, g_game.world.time);
        log_printf("fcmd: fxflood live %d", fx_count());
        return true;
    }
    if (strncmp(t, "alt ", 4) == 0) {
        int body = c->soi;
        double m = 0.0;
        if (sscanf(t + 4, "%lf %15s", &m, a) == 2 && body_by_name(a) >= 0) body = body_by_name(a);
        cmd_alt(c, m, body);
        return true;
    }
    if (sscanf(t, "orbit %15s %15s", a, b) == 2 && body_by_name(a) >= 0) {
        int body = body_by_name(a);
        double R = g_bodies[body].radius + atof(b);
        place(c, body, PI_D * 0.5, R, 0.0, sqrt(g_bodies[body].gm / R), PI_D * 0.5);
        return true;
    }
    if (strncmp(t, "land ", 5) == 0) {
        double at = 0.0;
        if (sscanf(t, "land %15s %lf", a, &at) >= 1 && body_by_name(a) >= 0) { cmd_land(c, body_by_name(a), at); return true; }
    }
    if (sscanf(t, "tp %15s %15s", a, b) == 2 && body_by_name(a) >= 0) {
        int mode = strcmp(b, "land") == 0 ? DBG_LAND : strcmp(b, "view") == 0 ? DBG_VIEW : DBG_ORBIT;
        char m[40];
        if (debug_teleport(body_by_name(a), mode, m, (int)sizeof m) != 0) log_printf("fcmd: tp refused: %s", m);
        else log_printf("fcmd: tp %s %s ok %s", g_bodies[body_by_name(a)].name, b, m);
        return true;
    }
    if (strncmp(t, "vel ", 4) == 0) {
        double vt = 0.0, vr = 0.0;
        Vec2d r = v2d_sub(c->pos, body_pos(c->soi, g_game.world.time)), e, tg;
        sscanf(t + 4, "%lf %lf", &vt, &vr);
        e = v2d_scale(r, 1.0 / v2d_len(r));
        tg = v2d(-e.y, e.x);
        c->vel = v2d_add(body_vel(c->soi, g_game.world.time), v2d_add(v2d_scale(e, vr), v2d_scale(tg, vt)));
        c->onRails = 0;
        g_fl.prevValid = 0;
        return true;
    }
    if (strncmp(t, "point ", 6) == 0) { cmd_point(c, t + 6); return true; }
    if (sscanf(t, "sea %15s %15s", a, b) == 2) { cmd_sea(c, a, atof(b)); return true; }
    return false;
}

__attribute__((constructor)) static void flight_cmd_hook(void) { autotest_set_cmd_handler(flight_cmd); }

#endif
