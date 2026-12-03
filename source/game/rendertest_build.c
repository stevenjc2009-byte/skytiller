// rendertest_build.c - the rendertest crafts, assembled with blueprint_* the
// way a player would, and helpers that put them in the world.
#include <string.h>
#include "rendertest_int.h"
#include "../sim/blueprint.h"
#include "../sim/bodies.h"
#include "../sim/terrain.h"
#include "../platform/log.h"

Rt g_rt;
int g_rtFailLine;   // source line of the last attach that failed (0 = none)

#define ADD(var, def, par, att, off, sym)                                   \
    do {                                                                    \
        (var) = blueprint_attach(&bp, (def), (par), (att), (off), (sym));   \
        if ((var) < 0) { g_rtFailLine = __LINE__; return -1; }              \
    } while (0)

static int finish(Craft *bp, Craft *out, double t, const char *name) {
    blueprint_autostage(bp);
    strncpy(bp->name, name, sizeof bp->name - 1);
    blueprint_spawn(bp, out, t, 0, 0);
    return 0;
}

// Two-stage rocket: probe payload in a 2 m fairing on an upper stage (tank 2x4 +
// Lumen); full = also the booster stage (tank 2x8 + Heron, fins) with two side
// boosters (side separator + Tank 1x4 + Cone 1m + Kestrel).
int rt_build_rocket(Craft *out, int full, double t) {
    static Craft bp;
    int pr, t1, e1, d1, fa, sh, t2, e2, d2, t3, e3, f, s, b, n, k;
    blueprint_clear(&bp);
    pr = blueprint_place_root(&bp, P_PROBE);
    if (pr < 0) return -1;
    ADD(t1, P_TANK_1x1, pr, ATT_BOTTOM, 0.0f, 0);
    ADD(e1, P_ENG_WREN, t1, ATT_BOTTOM, 0.0f, 0);
    ADD(d1, P_DECOUPLER_2, e1, ATT_BOTTOM, 0.0f, 0);
    ADD(fa, P_FAIRING_2, d1, ATT_BOTTOM, 0.0f, 0);
    ADD(t2, P_TANK_2x4, fa, ATT_BOTTOM, 0.0f, 0);
    ADD(e2, P_ENG_LUMEN, t2, ATT_BOTTOM, 0.0f, 0);
    ADD(sh, P_FAIRING_SHELL, fa, ATT_SIDE_L, 0.0f, 1);   // symmetry adds the right half
    (void)sh;
    if (full) {
        ADD(d2, P_DECOUPLER_2, e2, ATT_BOTTOM, 0.0f, 0);
        ADD(t3, P_TANK_2x8, d2, ATT_BOTTOM, 0.0f, 0);
        ADD(e3, P_ENG_HERON, t3, ATT_BOTTOM, 0.0f, 0);
        ADD(s, P_SIDESEP, t3, ATT_SIDE_R, -2.0f, 1);
        ADD(b, P_TANK_1x4, s, ATT_SIDE_R, 1.4f, 1);
        ADD(n, P_NOSE_1, b, ATT_TOP, 0.0f, 1);
        ADD(k, P_ENG_KESTREL, b, ATT_BOTTOM, 0.0f, 1);
        ADD(f, P_FIN, b, ATT_SIDE_R, -1.2f, 1);   // fins on the boosters' outer sides
        (void)f; (void)n; (void)k;
    }
    return finish(&bp, out, t, full ? "RT ROCKET" : "RT UPPER");
}

// Lander: pod + chute / tank 2x2 with legs / Wren.
int rt_build_lander(Craft *out, double t) {
    static Craft bp;
    int pod, ch, tk, e, l;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    if (pod < 0) return -1;
    ADD(ch, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    ADD(tk, P_ADAPTER_21, pod, ATT_BOTTOM, 0.0f, 0);   // cone from the 1.2 m pod to the 2 m tank
    ADD(tk, P_TANK_2x2, tk, ATT_BOTTOM, 0.0f, 0);
    ADD(e, P_ENG_WREN, tk, ATT_BOTTOM, 0.0f, 0);
    ADD(l, P_LEGS, tk, ATT_SIDE_R, -0.6f, 1);
    (void)ch; (void)e; (void)l;
    return finish(&bp, out, t, "RT LANDER");
}

// Capsule: chute / pod / heat shield.
int rt_build_capsule(Craft *out, double t) {
    static Craft bp;
    int pod, ch, sh;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    if (pod < 0) return -1;
    ADD(ch, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    ADD(sh, P_HEATSHIELD_1, pod, ATT_BOTTOM, 0.0f, 0);
    (void)ch; (void)sh;
    return finish(&bp, out, t, "RT CAPSULE");
}

void rt_build_astronaut(Craft *a) {
    memset(a, 0, sizeof *a);
    a->alive = 1;
    a->kind = CRAFT_ASTRONAUT;
    strcpy(a->name, "ASTRONAUT");
    a->nparts = 1;
    a->parts[0].def = P_ASTRONAUT;
    a->parts[0].parent = -1;
    a->parts[0].stage = -1;
    a->parts[0].temp = 290.0f;
    craft_recompute(a);
}

// Takes the fairing shell halves off c (their height in *h, full width in *w), as after staging.
void rt_drop_shells(Craft *c, float *w, float *h) {
    int i, j, n = 0, map[CRAFT_MAX_PARTS];
    for (i = 0; i < c->nparts; i++) {
        if (g_parts[c->parts[i].def].kind == PK_SHELL) {
            *w = part_w(&c->parts[i]) * 2.0f;
            *h = part_h(&c->parts[i]);
            map[i] = -1;
            continue;
        }
        map[i] = n;
        c->parts[n++] = c->parts[i];
    }
    for (j = 0; j < n; j++)
        if (c->parts[j].parent >= 0) c->parts[j].parent = (int8_t)map[c->parts[j].parent];
    c->nparts = n;
    craft_recompute(c);
}

void rt_build_shell_half(Craft *a, int def, float w, float height, int left) {
    memset(a, 0, sizeof *a);
    a->alive = 1;
    a->kind = CRAFT_DEBRIS;
    strcpy(a->name, "SHELL");
    a->nparts = 1;
    a->parts[0].def = (uint8_t)def;
    a->parts[0].parent = -1;
    a->parts[0].stage = -1;
    a->parts[0].state = PS_HALF;
    part_set_size(&a->parts[0], w * 0.5f, height);
    a->parts[0].flip = (uint8_t)(left != 0);
    a->parts[0].temp = 290.0f;
    craft_recompute(a);
}

// Only the first engine stage to fire (lowest stage number) is lit.
void rt_ignite(Craft *c, float thr) {
    int first = 127, i;
    for (i = 0; i < c->nparts; i++) {
        int k = g_parts[c->parts[i].def].kind, st = c->parts[i].stage;
        if (k == PK_ENGINE && st >= 0 && st < first) first = st;
    }
    for (i = 0; i < c->nparts; i++) {
        int k = g_parts[c->parts[i].def].kind, st = c->parts[i].stage;
        if (k == PK_ENGINE && (st == first || first == 127)) c->parts[i].state |= PS_ACTIVE;
    }
    c->throttle = thr;
    c->thrustNow = thr > 0.0f ? 1.0f : 0.0f;
}

// Lowest local y of the craft (part rects and deployed feet).
static float craft_bottom(const Craft *c) {
    float lo = 1e9f;
    for (int i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        float cx, cy, w, h;
        part_rect(p, &cx, &cy, &w, &h);
        if (cy - h * 0.5f < lo) lo = cy - h * 0.5f;
        if (g_parts[p->def].kind == PK_LEGS) {
            Vec2f f = part_leg_foot(p);
            if (f.y < lo) lo = f.y;
        }
    }
    return lo;
}

int rt_place(Craft *c, int body, double ang, double alt, double rot, Vec2d vrel) {
    World *w = &g_rt.w;
    double t = w->time, r = g_bodies[body].radius + terrain_height(body, ang) + alt;
    Vec2d up = v2d(cos(ang), sin(ang));
    double lift = (double)(c->com.y - craft_bottom(c));
    int i;
    if (c->nparts <= 0) {   // a failed build: never place an empty craft (bottom = 1e9 m)
        log_printf("RT build failed (attach line %d)", g_rtFailLine);
        return -1;
    }
    r += lift;
    c->soi = body;
    c->rot = rot;
    c->alive = 1;
    i = world_add_craft(w, c);
    if (i < 0) return -1;
    g_rt.rel[i] = v2d_scale(up, r);
    g_rt.relV[i] = vrel;
    w->crafts[i].pos = v2d_add(body_pos(body, t), g_rt.rel[i]);
    w->crafts[i].vel = v2d_add(body_vel(body, t), vrel);
    w->crafts[i].grounded = alt < 0.05;
    return i;
}
