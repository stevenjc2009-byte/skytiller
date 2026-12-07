// flight_fmt.c - see flight_fmt.h. Pure C, host-compiled by tools/test.sh through
// tests/test_flight_hud.c.
#include <math.h>
#include <stdio.h>
#include "flight_fmt.h"
#include "../sim/bodies.h"
#include "../sim/goals.h"
#include "../sim/collide.h"
#include "../sim/parts.h"
#include "../sim/resources.h"

void ffmt_dist(char *buf, int n, double m) {
    double a = fabs(m);
    if (a < 10000.0) snprintf(buf, (size_t)n, "%.0f m", a <= 0.5 ? 0.0 : m);
    else if (a < 1.0e6) snprintf(buf, (size_t)n, "%.1f km", m / 1000.0);
    else if (a < 9.999995e8) snprintf(buf, (size_t)n, "%.0f km", m / 1000.0);   // 999999500 m rounds to 1000000 km
    else if (a < 9.99995e11) snprintf(buf, (size_t)n, "%.2f Gm", m / 1.0e9);    // 999.99 Gm = 9 chars, the HUD box limit
    else if (a < 9.99995e14) snprintf(buf, (size_t)n, "%.2f Tm", m / 1.0e12);
    else {   // petametres; beyond 999.99 Pm the number stays at that (never wider than the box)
        double p = m / 1.0e15;
        if (!(fabs(p) < 999.99)) p = p < 0.0 ? -999.99 : 999.99;
        snprintf(buf, (size_t)n, "%.2f Pm", p);
    }
}

void ffmt_speed(char *buf, int n, double v, int sign) {
    double a = fabs(v);
    const char *s = sign ? (v < 0.0 ? "-" : "+") : (v < 0.0 ? "-" : "");
    if (a <= 0.5) s = sign ? "+" : "";   // rounds to 0: no "-0 m/s"
    if (a < 999.5) snprintf(buf, (size_t)n, "%s%.0f m/s", s, a);
    else snprintf(buf, (size_t)n, "%s%.2f km/s", s, a / 1000.0);
}

void ffmt_warp(char *buf, int n, int level) {
    if (level <= 0 || level >= world_warp_count) { if (n > 0) buf[0] = 0; return; }
    snprintf(buf, (size_t)n, "WARP %.0fx", (double)world_warp_levels[level]);
}

const char *flight_warp_refusal(const World *w, int wanted) {
    const Craft *a;
    const Body *b;
    Vec2d r;
    double alt;
    if (wanted >= world_warp_count) wanted = world_warp_count - 1;
    if (world_clamp_warp(w, wanted) >= wanted) return NULL;
    if (w->active < 0 || !w->crafts[w->active].alive) return "CAN'T WARP: NO CRAFT";
    a = &w->crafts[w->active];
    b = &g_bodies[a->soi];
    r = v2d_sub(a->pos, body_pos(a->soi, w->time));
    alt = v2d_len(r) - b->radius;
    if (a->thrustNow > 0.0f) return "CAN'T WARP: THRUSTING";
    if (a->grounded) return "CAN'T WARP: LANDED";
    if (b->atmoHeight > 0.0 && alt < b->atmoHeight) return "CAN'T WARP: IN ATMOSPHERE";
    if (alt < b->terrainAmp * 1.2 + 500.0) return "CAN'T WARP: TOO LOW";
    return "CAN'T WARP: CRAFT NEARBY IN AIR";
}

float flight_rot_input(float cpadx, int invert) {
    float u = -cpadx;
    if (invert) u = -u;
    if (u > 1.0f) u = 1.0f;
    if (u < -1.0f) u = -1.0f;
    return u;
}

float flight_throttle_step(float thr, int up, int down, int modY, float dt) {
    if (modY && up) return 1.0f;
    if (modY && down) return 0.0f;
    if (up) thr += dt;
    if (down) thr -= dt;
    if (thr < 0.0f) thr = 0.0f;
    if (thr > 1.0f) thr = 1.0f;
    return thr;
}

int flight_walk_dir(float cpadx) {
    if (cpadx > 0.3f) return 1;
    if (cpadx < -0.3f) return -1;
    return 0;
}

float flight_zoom_step(float cur, float target, float dt) {
    float k, lc, lt;
    if (target < FLIGHT_ZOOM_MIN) target = FLIGHT_ZOOM_MIN;
    if (target > FLIGHT_ZOOM_MAX) target = FLIGHT_ZOOM_MAX;
    if (cur < FLIGHT_ZOOM_MIN) cur = FLIGHT_ZOOM_MIN;
    if (cur > FLIGHT_ZOOM_MAX) cur = FLIGHT_ZOOM_MAX;
    k = dt * 8.0f;
    if (k > 1.0f) k = 1.0f;
    lc = logf(cur);
    lt = logf(target);
    lc += (lt - lc) * k;
    if (fabsf(lt - lc) < 0.002f) lc = lt;
    return expf(lc);
}

Vec2d flight_cam_jump(Vec2d prevPos, Vec2d prevVel, Vec2d pos, Vec2d vel, double dtw) {
    Vec2d vm = v2d_scale(v2d_add(prevVel, vel), 0.5);
    return v2d_sub(pos, v2d_add(prevPos, v2d_scale(vm, dtw)));
}

double flight_cam_jump_min(double dtw) { return 0.1 + 100.0 * dtw * dtw; }

#define CAM_EASE_MAX 5000.0   // m: from further away the view goes straight there

Vec2d flight_cam_ease(Vec2d off, float dt) {
    double k = exp(-(double)dt / 0.08);
    if (v2d_len(off) > CAM_EASE_MAX) return v2d(0.0, 0.0);
    off = v2d_scale(off, k);
    if (v2d_len(off) < 0.03) off = v2d(0.0, 0.0);
    return off;
}

// Distance from world point q to the (rotated) rectangle of part p of craft c (eva.c).
static double reach_to_part(const Craft *c, const Part *p, Vec2d q) {
    const PartDef *d = &g_parts[p->def];
    Vec2d rel = v2d_rot(v2d_sub(q, c->pos), -c->rot);
    double lx = rel.x + (double)(c->com.x - p->x), ly = rel.y + (double)(c->com.y - p->y);
    double ex = fabs(lx) - (double)d->w * 0.5, ey = fabs(ly) - (double)d->h * 0.5;
    if (ex < 0.0) ex = 0.0;
    if (ey < 0.0) ey = 0.0;
    return sqrt(ex * ex + ey * ey);
}

int flight_board_reach(const World *w) {
    const Craft *a;
    int i, j;
    if (w->active < 0 || w->active >= WORLD_MAX_CRAFTS) return 0;
    a = &w->crafts[w->active];
    if (!a->alive || a->kind != CRAFT_ASTRONAUT) return 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        if (i == w->active || !c->alive || c->kind != CRAFT_ROCKET || c->crew >= craft_seats(c))
            continue;
        for (j = 0; j < c->nparts; j++) {
            const Part *p = &c->parts[j];
            if ((p->state & PS_DESTROYED) || g_parts[p->def].crew == 0) continue;   // hatches only
            if (reach_to_part(c, p, a->pos) <= 4.0) return 1;   // EVA_BOARD_DIST
        }
    }
    return 0;
}

static const char *body_name_up(int id) {
    static char buf[16];
    const char *s = (id >= 0 && id < BODY_COUNT) ? g_bodies[id].name : "?";
    int i;
    for (i = 0; s[i] && i < 15; i++) buf[i] = (s[i] >= 'a' && s[i] <= 'z') ? (char)(s[i] - 32) : s[i];
    buf[i] = 0;
    return buf;
}

int flight_event_text(const World *w, const WorldEvent *e, int stagedNum, char *buf, int n) {
    (void)stagedNum;   // staging has no notice any more (ASK-2); the callers still pass it
    int mine = e->craft == w->active;
    int body = (e->craft >= 0 && e->craft < WORLD_MAX_CRAFTS) ? w->crafts[e->craft].soi : -1;
    switch (e->type) {
    case EV_SEPARATE:   // a stage letting go is seen, not announced (ASK-2); a fairing is
        if (e->part < 0 || e->part >= P_COUNT ||
            (g_parts[e->part].kind != PK_FAIRING && g_parts[e->part].kind != PK_SHELL)) return 0;
        snprintf(buf, (size_t)n, "FAIRING JETTISONED");
        return 1;
    // Dropped stages burning up or opening chutes are not the player's warnings.
    case EV_CHUTE_OPEN:
        if (!mine) return 0;
        snprintf(buf, (size_t)n, "CHUTES DEPLOYED");
        return 1;
    case EV_CHUTE_RIP:
        if (!mine) return 0;
        snprintf(buf, (size_t)n, "CHUTE TORN OFF");
        return 1;
    case EV_CHUTE_CUT:
        if (!mine || e->part < 0 || e->part >= P_COUNT || !g_parts[e->part].drogue) return 0;   // flight_act_chutes_cut() says it
        snprintf(buf, (size_t)n, "DROGUE CHUTE RELEASED");
        return 1;
    case EV_BURNUP:
        if (!mine) return 0;
        snprintf(buf, (size_t)n, "PART BURNED UP");
        return 1;
    case EV_SHATTER:
        if (!mine) return 0;
        snprintf(buf, (size_t)n, (e->part >= 0 && e->part < P_COUNT && g_parts[e->part].kind == PK_ANTENNA)
                                     ? "ANTENNA SNAPPED OFF" : "SOLAR PANEL BROKE OFF");
        return 1;
    case EV_EXPLODE:
        if (!mine) return 0;
        snprintf(buf, (size_t)n, "PART DESTROYED");
        return 1;
    case EV_LANDED:
        if (!mine) return 0;
        if (w->crafts[e->craft].kind == CRAFT_ASTRONAUT) return 0;
        snprintf(buf, (size_t)n, w->crafts[e->craft].floating ? "SPLASHED DOWN ON %s" : "LANDED ON %s",
                 body_name_up(body));
        return 1;
    case EV_FLAG: snprintf(buf, (size_t)n, "FLAG ON %s", body_name_up(body)); return 1;
    case EV_GOAL: {   // part = body, size = GoalKind
        // The words before the body say what is asked (DOCK NEAR EARTH, not DOCK EARTH: a ship docking
        // while in Earth's reach). A long one wraps in the message gap like any other message (2 lines max).
        static const char *const what[GOAL_KINDS] = { "ORBIT ", "LAND ", "FLAG ", "SEND FROM ", "HOME FROM ",
                                                      "SPLASH ", "DOCK NEAR ", "SPACE ", "DRIVE ON " };
        int k = (int)e->size;
        if (k == GOAL_ALT) { snprintf(buf, (size_t)n, "GOAL: REACH SPACE"); return 1; }   // only Earth has it
        snprintf(buf, (size_t)n, "GOAL: %s%s", k >= 0 && k < GOAL_KINDS ? what[k] : "", body_name_up(e->part));
        return 1;
    }
    case EV_SOI_CHANGE:
        if (!mine) return 0;
        snprintf(buf, (size_t)n, "ENTERING %s SOI", body_name_up(e->part));
        return 1;
    case EV_CREW_LOST:
        if (!mine) return 0;
        snprintf(buf, (size_t)n, "%d CREW LOST", e->part);
        return 1;
    case EV_WORLD_FULL:
        snprintf(buf, (size_t)n, "WORLD FULL: PIECE LOST");
        return 1;
    case EV_CRAFT_DROPPED:
        snprintf(buf, (size_t)n, "FAR CRAFT REMOVED FOR ROOM");
        return 1;
    case EV_NO_COMMAND:
        if (!mine) return 0;
        snprintf(buf, (size_t)n, "NO COMMAND PART LEFT");
        return 1;
    case EV_ION_STOP:   // part = RES_WHY_NO_POWER or RES_WHY_NO_GAS
        if (!mine) return 0;
        snprintf(buf, (size_t)n, e->part == RES_WHY_NO_GAS ? "ION ENGINE STOPPED: NO GAS" : "ION ENGINE STOPPED: NO POWER");
        return 1;
    case EV_DOCKED:
        snprintf(buf, (size_t)n, "DOCKED");
        return 1;
    case EV_WARP_STOP:
        if (!mine) return 0;
        if (e->part >= WARP_WHY_SOI_EXIT)   // the body left, not the craft's SOI now (already the parent)
            snprintf(buf, (size_t)n, "WARP STOPPED: LEAVING %s SOI", body_name_up(e->part - WARP_WHY_SOI_EXIT));
        else if (e->part >= WARP_WHY_ENCOUNTER)
            snprintf(buf, (size_t)n, "WARP STOPPED: ENTERING %s", body_name_up(e->part - WARP_WHY_ENCOUNTER));
        else if (e->part == WARP_WHY_SUN) snprintf(buf, (size_t)n, "WARP STOPPED: TOO CLOSE TO THE SUN");
        else if (e->part == WARP_WHY_ORBIT) snprintf(buf, (size_t)n, "WARP BLOCKED: NO STABLE ORBIT");
        else snprintf(buf, (size_t)n, "WARP STOPPED: ATMOSPHERE");
        return 1;
    }
    return 0;
}

// ---- SAS modes, RCS, resource gauges ----
static const char *const s_sas_full[SAS_MODE_COUNT] = {
    "HOLD", "PROGRADE", "RETROGRADE", "RADIAL IN", "RADIAL OUT", "SURFACE UP" };
static const char *const s_sas_short[SAS_MODE_COUNT] = {
    "HOLD", "PRO", "RETRO", "R-IN", "R-OUT", "UP" };

const char *flight_sas_name(int mode, int shortName) {
    if (mode < 0 || mode >= SAS_MODE_COUNT) mode = SAS_HOLD;
    return shortName ? s_sas_short[mode] : s_sas_full[mode];
}

int flight_sas_cycle(int mode, int dir) {
    if (mode < 0 || mode >= SAS_MODE_COUNT) mode = SAS_HOLD;
    mode += dir > 0 ? 1 : (dir < 0 ? -1 : 0);
    if (mode >= SAS_MODE_COUNT) mode = 0;
    if (mode < 0) mode = SAS_MODE_COUNT - 1;
    return mode;
}

float flight_rcs_axis(float v) {
    const float dz = 0.15f;
    float a = fabsf(v);
    if (a <= dz) return 0.0f;
    a = (a - dz) / (1.0f - dz);
    if (a > 1.0f) a = 1.0f;
    return v < 0.0f ? -a : a;
}

float flight_lr_rot(int left, int right, int invert) {
    return flight_rot_input((float)((right ? 1 : 0) - (left ? 1 : 0)), invert);
}

void ffmt_mass(char *buf, int n, double kg) {
    if (!(kg > 0.0)) kg = 0.0;
    if (kg < 999.5) snprintf(buf, (size_t)n, "%.0fkg", kg);
    else if (kg < 99950.0) snprintf(buf, (size_t)n, "%.1ft", kg / 1000.0);
    else snprintf(buf, (size_t)n, "%.0ft", kg / 1000.0);
}

void ffmt_ec_rate(char *buf, int n, double rate) {
    double a = fabs(rate);
    if (a < 0.05) snprintf(buf, (size_t)n, "0/s");
    else if (a < 9.95) snprintf(buf, (size_t)n, "%c%.1f/s", rate < 0.0 ? '-' : '+', a);
    else snprintf(buf, (size_t)n, "%c%.0f/s", rate < 0.0 ? '-' : '+', a);
}

#define SPEED_SURFACE_AIRLESS_ALT 5000.0   // m: no air - "near the ground" below this

double ffmt_hud_alt(double ground, double sea) {
    double k = (ground - HUD_ALT_LOW) / (HUD_ALT_HIGH - HUD_ALT_LOW), a;
    k = k < 0.0 ? 0.0 : k > 1.0 ? 1.0 : k;
    k = k * k * (3.0 - 2.0 * k);
    a = ground + (sea - ground) * k;
    return a > 0.0 ? a : 0.0;
}

double ffmt_hud_alt_at(int body, Vec2d r) {
    double sea = v2d_len(r) - g_bodies[body].radius;
    return ffmt_hud_alt(g_bodies[body].hasSurface ? collide_altitude(body, r) : sea, sea);
}

double ffmt_hud_speed(double vBody, double alt, double atmoHeight, int onGround, int *surface) {
    // Bodies do not spin (resources.h), so the speed relative to the ground and the orbital
    // speed are the same vector length; only the choice of which one the HUD means differs.
    int surf = onGround || (atmoHeight > 0.0 ? alt < 0.5 * atmoHeight : alt < SPEED_SURFACE_AIRLESS_ALT);
    if (surface) *surface = surf;
    return vBody;
}

void ffmt_speed_big(char *buf, int n, double v) {
    double a = fabs(v);
    if (a > 99999.0) a = 99999.0;   // never wider than "99999 m/s" (9 big glyphs)
    snprintf(buf, (size_t)n, "%.0f m/s", a);
}
