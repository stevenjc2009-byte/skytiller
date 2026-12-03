// demo.c - see demo.h. Every design is assembled exactly like a player would in the
// builder: blueprint_place_root + blueprint_attach + blueprint_autostage.
#include <string.h>
#include "demo.h"
#include "../sim/blueprint.h"

#define ADD(var, def, par, att, off, sym)                                   \
    do {                                                                    \
        (var) = blueprint_attach(bp, (def), (par), (att), (off), (sym));    \
        if ((var) < 0) return -1;                                           \
    } while (0)

// Pod with chute on top, a heat shield + decoupler under it, and a cone down to the 2 m stack.
// Returns the cone.
static int capsule(Craft *bp) {
    int pod, ch, sh, dc, ad;
    pod = blueprint_place_root(bp, P_POD1);
    if (pod < 0) return -1;
    ADD(ch, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    ADD(sh, P_HEATSHIELD_1, pod, ATT_BOTTOM, 0.0f, 0);
    ADD(dc, P_DECOUPLER_1, sh, ATT_BOTTOM, 0.0f, 0);
    ADD(ad, P_ADAPTER_21, dc, ATT_BOTTOM, 0.0f, 0);
    (void)ch;
    return ad;
}

// Suborbital hop: capsule / tank 2x4 / Heron.
static int build_basic(Craft *bp) {
    int dc = capsule(bp), t, e;
    if (dc < 0) return -1;
    ADD(t, P_TANK_2x4, dc, ATT_BOTTOM, 0.0f, 0);
    ADD(e, P_ENG_HERON, t, ATT_BOTTOM, 0.0f, 0);
    return 0;
}

// Orbital two-stage rocket: capsule / tank 2x4 / Lumen / decoupler / tank 2x8 / Heron + fins.
static int build_twostage(Craft *bp) {
    int dc = capsule(bp), t1, e1, d2, t2, e2, f;
    if (dc < 0) return -1;
    ADD(t1, P_TANK_2x4, dc, ATT_BOTTOM, 0.0f, 0);
    ADD(e1, P_ENG_LUMEN, t1, ATT_BOTTOM, 0.0f, 0);
    ADD(d2, P_DECOUPLER_2, e1, ATT_BOTTOM, 0.0f, 0);
    ADD(t2, P_TANK_2x8, d2, ATT_BOTTOM, 0.0f, 0);
    ADD(e2, P_ENG_HERON, t2, ATT_BOTTOM, 0.0f, 0);
    ADD(f, P_FIN, t2, ATT_SIDE_R, -3.0f, 1);
    return 0;
}

// Moon lander stage: pod + chute / tank 2x2 / Wren, legs on the tank. Returns the engine.
static int lander_stage(Craft *bp) {
    int pod, ch, ad, t, e, l;
    pod = blueprint_place_root(bp, P_POD1);
    if (pod < 0) return -1;
    ADD(ch, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    ADD(ad, P_ADAPTER_21, pod, ATT_BOTTOM, 0.0f, 0);
    ADD(t, P_TANK_2x2, ad, ATT_BOTTOM, 0.0f, 0);
    ADD(e, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    ADD(l, P_LEGS, t, ATT_SIDE_R, -1.0f, 1);
    (void)ch;
    return e;
}

// Lander stage alone (~2.6 km/s on the Moon; used by the Moon landing test).
static int build_lander_top(Craft *bp) {
    return lander_stage(bp) < 0 ? -1 : 0;
}

// Full Moon stack: lander / decoupler / tank 2x8 + Lumen (transfer) / decoupler /
// tank 2x8 + Heron + fins (booster).
static int build_lander(Craft *bp) {
    int e = lander_stage(bp), d1, t1, e1, d2, t2, e2, f;
    if (e < 0) return -1;
    ADD(d1, P_DECOUPLER_2, e, ATT_BOTTOM, 0.0f, 0);
    ADD(t1, P_TANK_2x8, d1, ATT_BOTTOM, 0.0f, 0);
    ADD(e1, P_ENG_LUMEN, t1, ATT_BOTTOM, 0.0f, 0);
    ADD(d2, P_DECOUPLER_2, e1, ATT_BOTTOM, 0.0f, 0);
    ADD(t2, P_TANK_2x8, d2, ATT_BOTTOM, 0.0f, 0);
    ADD(e2, P_ENG_HERON, t2, ATT_BOTTOM, 0.0f, 0);
    ADD(f, P_FIN, t2, ATT_SIDE_R, -3.0f, 1);
    return 0;
}

// Core (capsule / tank 2x8 / Heron) with two side boosters, each built from parts:
// side clamp -> Tank 1x4 with a Cone 1m on top and a Kestrel underneath (symmetric).
static int build_boosters(Craft *bp) {
    int dc = capsule(bp), t, e, s, b, n, k;
    if (dc < 0) return -1;
    ADD(t, P_TANK_2x8, dc, ATT_BOTTOM, 0.0f, 0);
    ADD(e, P_ENG_HERON, t, ATT_BOTTOM, 0.0f, 0);
    ADD(s, P_SIDESEP, t, ATT_SIDE_R, -2.0f, 1);
    ADD(b, P_TANK_1x4, s, ATT_SIDE_R, 1.4f, 1);
    ADD(n, P_NOSE_1, b, ATT_TOP, 0.0f, 1);
    ADD(k, P_ENG_KESTREL, b, ATT_BOTTOM, 0.0f, 1);
    return 0;
}

// Asparagus: capsule / Tank 2x8 / Heron core, two Tank 1x4 + Kestrel boosters behind side clamps,
// each with a Fuel Line on its inner side so the core's engine drains the boosters first.
static int build_asparagus(Craft *bp) {
    int dc = capsule(bp), t, e, s, b, n, k, l;
    if (dc < 0) return -1;
    ADD(t, P_TANK_2x8, dc, ATT_BOTTOM, 0.0f, 0);
    ADD(e, P_ENG_HERON, t, ATT_BOTTOM, 0.0f, 0);
    ADD(s, P_SIDESEP, t, ATT_SIDE_R, -2.0f, 1);
    ADD(b, P_TANK_1x4, s, ATT_SIDE_R, 1.4f, 1);
    ADD(n, P_NOSE_1, b, ATT_TOP, 0.0f, 1);
    ADD(k, P_ENG_KESTREL, b, ATT_BOTTOM, 0.0f, 1);
    ADD(l, P_FUEL_LINE, b, ATT_SIDE_L, 1.2f, 1);
    return 0;
}

// Probe payload (probe / tank 1x1 / Wren / decoupler) inside a 2 m fairing (base + 2 halves) on a
// tank 2x8 + Heron booster with fins.
static int build_fairing(Craft *bp) {
    int pr, t1, e1, d1, ad, fa, t2, e2, f, sh;
    pr = blueprint_place_root(bp, P_PROBE);
    if (pr < 0) return -1;
    ADD(t1, P_TANK_1x1, pr, ATT_BOTTOM, 0.0f, 0);
    ADD(e1, P_ENG_WREN, t1, ATT_BOTTOM, 0.0f, 0);
    ADD(d1, P_DECOUPLER_1, e1, ATT_BOTTOM, 0.0f, 0);
    ADD(ad, P_ADAPTER_21, d1, ATT_BOTTOM, 0.0f, 0);
    ADD(fa, P_FAIRING_2, ad, ATT_BOTTOM, 0.0f, 0);
    ADD(t2, P_TANK_2x8, fa, ATT_BOTTOM, 0.0f, 0);
    ADD(e2, P_ENG_HERON, t2, ATT_BOTTOM, 0.0f, 0);
    ADD(f, P_FIN, t2, ATT_SIDE_R, -3.0f, 1);
    ADD(sh, P_FAIRING_SHELL, fa, ATT_SIDE_L, 0.0f, 1);   // both halves, fitted to the payload
    return 0;
}

// FEAT-1 plane (the host tests' reference plane, tests/test_plane.c): pod / tank 1x4 / Swift Jet,
// Short Wings at the com, an Elevator pair at the tail. Holds level flight at 25 % throttle with
// the elevator trimmed -0.3 (nose up, flying east).
static int build_plane(Craft *bp) {
    int pod, t, e, wg, el;
    pod = blueprint_place_root(bp, P_POD1);
    if (pod < 0) return -1;
    ADD(t, P_TANK_1x4, pod, ATT_BOTTOM, 0.0f, 0);
    ADD(e, P_JET_S, t, ATT_BOTTOM, 0.0f, 0);
    ADD(wg, P_WING_S, t, ATT_SIDE_R, 0.1f, 1);
    ADD(el, P_ELEVATOR, t, ATT_SIDE_R, -1.8f, 1);
    (void)e; (void)wg; (void)el;
    return 0;
}

// Part-limit stress rocket (2026-12-02): Acorn Pod, an adapter, then stages of Decoupler 2m / Tank 2x8 with a
// side-booster pair (Side Sep + SRB) / Tank 2x4 with a fin pair / Heron (10 parts a stage), the
// rest a stack of batteries on the pod. Stops early if a part will not fit. Returns nparts.
int demo_big_rocket(Craft *bp, int want) {
    int cur, top, i;
    blueprint_clear(bp);
    cur = top = blueprint_place_root(bp, P_POD1);
    if (cur >= 0 && want > 12) cur = blueprint_attach(bp, P_ADAPTER_21, cur, ATT_BOTTOM, 0.0f, 0);
    while (cur >= 0 && want - bp->nparts >= 10 + 1) {
        int t8, sep, t4;
        cur = blueprint_attach(bp, P_DECOUPLER_2, cur, ATT_BOTTOM, 0.0f, 0);
        t8 = blueprint_attach(bp, P_TANK_2x8, cur, ATT_BOTTOM, 0.0f, 0);
        sep = blueprint_attach(bp, P_SIDESEP, t8, ATT_SIDE_R, 0.0f, 1);
        if (cur < 0 || t8 < 0 || sep < 0 || blueprint_attach(bp, P_SRB_S, sep, ATT_SIDE_R, 0.0f, 1) < 0)
            return bp->nparts;
        t4 = blueprint_attach(bp, P_TANK_2x4, t8, ATT_BOTTOM, 0.0f, 0);
        if (t4 < 0 || blueprint_attach(bp, P_FIN, t4, ATT_SIDE_R, 0.0f, 1) < 0) return bp->nparts;
        cur = blueprint_attach(bp, P_ENG_HERON, t4, ATT_BOTTOM, 0.0f, 0);
    }
    for (i = bp->nparts; i < want && top >= 0; i++)
        top = blueprint_attach(bp, P_BATT_0, top, ATT_TOP, 0.0f, 0);
    return bp->nparts;
}

static int build_maxparts(Craft *bp) {
    return demo_big_rocket(bp, CRAFT_MAX_PARTS) == CRAFT_MAX_PARTS ? 0 : -1;
}

typedef struct {
    const char *name;
    int (*build)(Craft *bp);
} Demo;

static const Demo s_demos[] = {
    { "basic", build_basic },       { "twostage", build_twostage },
    { "lander", build_lander },     { "lander_top", build_lander_top },
    { "boosters", build_boosters }, { "fairing", build_fairing },
    { "asparagus", build_asparagus },
    { "plane", build_plane },
    { "maxparts", build_maxparts },
};

int demo_count(void) { return (int)(sizeof s_demos / sizeof s_demos[0]); }

const char *demo_name(int i) { return (i >= 0 && i < demo_count()) ? s_demos[i].name : ""; }

int demo_build(const char *name, Craft *bp) {
    int i, k;
    char msg[32];
    for (i = 0; i < demo_count() + demo_show_count(); i++) {
        const char *nm = i < demo_count() ? s_demos[i].name : demo_show_name(i - demo_count());
        if (strcmp(name, nm) != 0) continue;
        blueprint_clear(bp);
        if (i < demo_count() ? s_demos[i].build(bp) < 0 : demo_show_build(nm, bp, NULL) != 0) return -1;
        blueprint_autostage(bp);
        for (k = 0; name[k] && k < (int)sizeof bp->name - 1; k++)
            bp->name[k] = (name[k] >= 'a' && name[k] <= 'z') ? (char)(name[k] - 32) : name[k];
        bp->name[k] = 0;
        return blueprint_validate(bp, msg, (int)sizeof msg) ? 0 : -1;
    }
    return -1;
}
