// starters.c - see starters.h. tests/test_starters.c flies every one of these.
#include <stdio.h>
#include "starters.h"
#include "blueprint.h"

// One part: what, hung on which earlier row, where, offset along the side, mirrored twin.
typedef struct {
    uint8_t def, row, att, sym;
    float off;
} StarterPart;

// A small rocket: up to space and back under a parachute.
static const StarterPart s_hopper[] = {
    { P_POD1, 0, ATT_ROOT, 0, 0.0f },
    { P_CHUTE, 0, ATT_TOP, 0, 0.0f },
    { P_HEATSHIELD_1, 0, ATT_BOTTOM, 0, 0.0f },
    { P_DECOUPLER_1, 2, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_1x4, 3, ATT_BOTTOM, 0, 0.0f },
    { P_ENG_ROBIN, 4, ATT_BOTTOM, 0, 0.0f },
    { P_FIN_S, 4, ATT_SIDE_R, 1, -1.7f },
};

// Two crew to orbit and home: a wide first stage, a small one on top.
static const StarterPart s_orbiter[] = {
    { P_POD_DUET, 0, ATT_ROOT, 0, 0.0f },
    { P_CHUTE_BIG, 0, ATT_TOP, 0, 0.0f },
    { P_HEATSHIELD_2, 0, ATT_BOTTOM, 0, 0.0f },
    { P_DECOUPLER_2, 2, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_2x2, 3, ATT_BOTTOM, 0, 0.0f },
    { P_FLARE_12, 4, ATT_BOTTOM, 0, 0.0f },
    { P_ENG_PLOVER, 5, ATT_BOTTOM, 0, 0.0f },
    { P_DECOUPLER_1, 6, ATT_BOTTOM, 0, 0.0f },
    { P_ADAPTER_21, 7, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_2x6, 8, ATT_BOTTOM, 0, 0.0f },
    { P_ENG_MAGPIE, 9, ATT_BOTTOM, 0, 0.0f },
    { P_FIN, 9, ATT_SIDE_R, 1, -2.2f },
    { P_SOLAR_TILE, 4, ATT_SIDE_R, 1, 0.0f },
};

// One crew to the Moon and home: booster, transfer stage, and a lander on legs whose long tank
// still holds the fuel for the way back.
static const StarterPart s_lander[] = {
    { P_POD1, 0, ATT_ROOT, 0, 0.0f },
    { P_CHUTE, 0, ATT_TOP, 0, 0.0f },
    { P_HEATSHIELD_1, 0, ATT_BOTTOM, 0, 0.0f },
    { P_DECOUPLER_1, 2, ATT_BOTTOM, 0, 0.0f },
    { P_BATT_1, 3, ATT_BOTTOM, 0, 0.0f },
    { P_BATT_1, 4, ATT_BOTTOM, 0, 0.0f },   // was the Sun Drum (LEGACY since 2026-12-07)
    { P_TANK_1x4, 5, ATT_BOTTOM, 0, 0.0f },
    { P_ENG_WREN, 6, ATT_BOTTOM, 0, 0.0f },
    { P_DECOUPLER_1, 7, ATT_BOTTOM, 0, 0.0f },
    { P_ADAPTER_21, 8, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_2x4, 9, ATT_BOTTOM, 0, 0.0f },
    { P_ENG_LUMEN, 10, ATT_BOTTOM, 0, 0.0f },
    { P_DECOUPLER_2, 11, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_2x8, 12, ATT_BOTTOM, 0, 0.0f },
    { P_ENG_HERON, 13, ATT_BOTTOM, 0, 0.0f },
    { P_LEGS, 6, ATT_SIDE_R, 1, -1.8f },
    { P_FIN, 13, ATT_SIDE_R, 1, -3.0f },
    { P_SOLAR_TILE, 6, ATT_SIDE_R, 1, 1.2f },   // the power the Sun Drum made
};

#define ROWS(t) t, (int)(sizeof t / sizeof t[0])
static const struct {
    const char *name;
    const StarterPart *p;
    int n;
} s_list[STARTER_COUNT] = {
    { "HOPPER", ROWS(s_hopper) },
    { "ORBITER", ROWS(s_orbiter) },
    { "LANDER", ROWS(s_lander) },
};

const char *starter_name(int k) { return k >= 0 && k < STARTER_COUNT ? s_list[k].name : ""; }

int starter_build(int k, Craft *bp) {
    int at[32];
    if (k < 0 || k >= STARTER_COUNT) return 0;
    blueprint_clear(bp);
    for (int i = 0; i < s_list[k].n; i++) {
        const StarterPart *q = &s_list[k].p[i];
        at[i] = i == 0 ? blueprint_place_root(bp, q->def)
                       : blueprint_attach(bp, q->def, at[q->row], q->att, q->off, q->sym);
        if (at[i] < 0) return 0;
    }
    blueprint_autostage(bp);
    snprintf(bp->name, sizeof bp->name, "%s", s_list[k].name);
    return 1;
}
