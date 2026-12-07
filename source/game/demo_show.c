// demo_show.c - display crafts that between them use every part of the game (autotest pictures).
// tests/test_show.c fails when a part is missing or two stacked parts differ in width.
#include <string.h>
#include "demo.h"
#include "../sim/blueprint.h"

// One part: what, hung on which earlier row, where, offset along the side, mirrored twin.
typedef struct {
    uint8_t def, row, att, sym;
    float off;
} ShowPart;

typedef struct {
    const char *name;
    const ShowPart *p;
    int n;
} Show;

// mini
static const ShowPart s_show1[] = {
    { P_PROBE_SPECK, 0, ATT_ROOT, 0, 0.0f },
    { P_NOSE_0, 0, ATT_TOP, 0, 0.0f },
    { P_BATT_0, 0, ATT_BOTTOM, 0, 0.0f },
    { P_HEATSHIELD_0, 2, ATT_BOTTOM, 0, 0.0f },
    { P_DECOUPLER_0, 3, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_0S, 4, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_0M, 5, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_0L, 6, ATT_BOTTOM, 0, 0.0f },
    { P_ENG_FINCH, 7, ATT_BOTTOM, 0, 0.0f },
    { P_ADAPTER_10, 8, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_1S, 9, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_1x4, 10, ATT_BOTTOM, 0, 0.0f },
    { P_ENG_ROBIN, 11, ATT_BOTTOM, 0, 0.0f },
    { P_ANT_WHIP, 6, ATT_SIDE_R, 1, 0.0f },
    { P_LIGHT_S, 7, ATT_SIDE_R, 1, 0.8f },
    { P_RCS_SINGLE, 7, ATT_SIDE_R, 1, -0.6f },
    { P_FIN_S, 11, ATT_SIDE_R, 1, -1.6f },
};

// 1 m capsule
static const ShowPart s_show2[] = {
    { P_POD_THIMBLE, 0, ATT_ROOT, 0, 0.0f },
    { P_CHUTE, 0, ATT_TOP, 0, 0.0f },
    { P_HEATSHIELD_1L, 0, ATT_BOTTOM, 0, 0.0f },
    { P_DECOUPLER_1, 2, ATT_BOTTOM, 0, 0.0f },
    { P_MONO_1, 3, ATT_BOTTOM, 0, 0.0f },
    { P_BATT_1, 4, ATT_BOTTOM, 0, 0.0f },   // was the Sun Drum (LEGACY since 2026-12-07)
    { P_BATT_1, 5, ATT_BOTTOM, 0, 0.0f },
    { P_FUELCELL, 6, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_1x2, 7, ATT_BOTTOM, 0, 0.0f },
    { P_FLARE_01, 8, ATT_BOTTOM, 0, 0.0f },
    { P_ENG_FINCH, 9, ATT_BOTTOM, 0, 0.0f },
    { P_RCS_QUAD, 4, ATT_SIDE_R, 1, 0.2f },
    { P_SOLAR_TILE, 8, ATT_SIDE_R, 1, 0.6f },
    { P_CHUTE_RADIAL, 8, ATT_SIDE_R, 1, -0.6f },
    { P_BATT_PACK, 7, ATT_SIDE_R, 1, 0.0f },
};

// 1 m return
static const ShowPart s_show3[] = {
    { P_POD1, 0, ATT_ROOT, 0, 0.0f },
    { P_DROGUE, 0, ATT_TOP, 0, 0.0f },
    { P_HEATSHIELD_1, 0, ATT_BOTTOM, 0, 0.0f },
    { P_DECOUPLER_1, 2, ATT_BOTTOM, 0, 0.0f },
    { P_ORE_1, 3, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_1x4, 4, ATT_BOTTOM, 0, 0.0f },
    { P_ENG_WREN, 5, ATT_BOTTOM, 0, 0.0f },
    { P_DRILL_S, 4, ATT_SIDE_R, 1, 0.0f },
    { P_DROGUE_RADIAL, 5, ATT_SIDE_R, 1, 0.3f },
    { P_LEGS_S, 5, ATT_SIDE_R, 1, -1.2f },
};

// ion probe
static const ShowPart s_show4[] = {
    { P_PROBE, 0, ATT_ROOT, 0, 0.0f },
    { P_DOCK_1, 0, ATT_TOP, 0, 0.0f },
    { P_GAS_TANK, 0, ATT_BOTTOM, 0, 0.0f },
    { P_BATT_1, 2, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_1x2, 3, ATT_BOTTOM, 0, 0.0f },
    { P_DECOUPLER_1, 4, ATT_BOTTOM, 0, 0.0f },
    { P_GAS_TANK, 5, ATT_BOTTOM, 0, 0.0f },
    { P_ION_ENGINE, 6, ATT_BOTTOM, 0, 0.0f },
    { P_SOLAR_WING, 4, ATT_SIDE_R, 1, 0.6f },
    { P_RTG, 4, ATT_SIDE_R, 0, -0.6f },
    { P_ANT_DISH, 2, ATT_SIDE_L, 0, 0.0f },
};

// 1 m rocket
static const ShowPart s_show5[] = {
    { P_PROBE, 0, ATT_ROOT, 0, 0.0f },
    { P_TANK_1x1, 0, ATT_BOTTOM, 0, 0.0f },
    { P_DECOUPLER_1, 1, ATT_BOTTOM, 0, 0.0f },
    { P_FAIRING_1, 2, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_1x4, 3, ATT_BOTTOM, 0, 0.0f },
    { P_ENG_KESTREL, 4, ATT_BOTTOM, 0, 0.0f },
    { P_SIDESEP, 4, ATT_SIDE_R, 1, 0.0f },
    { P_SRB_S, 6, ATT_SIDE_R, 1, 0.0f },
    { P_NOSE_1, 7, ATT_TOP, 1, 0.0f },
    { P_FAIRING_SHELL, 3, ATT_SIDE_L, 1, 0.0f },
};

// 2 m lander
static const ShowPart s_show6[] = {
    { P_POD_DUET, 0, ATT_ROOT, 0, 0.0f },
    { P_CHUTE_BIG, 0, ATT_TOP, 0, 0.0f },
    { P_HEATSHIELD_2, 0, ATT_BOTTOM, 0, 0.0f },
    { P_DECOUPLER_2, 2, ATT_BOTTOM, 0, 0.0f },
    { P_MONO_2, 3, ATT_BOTTOM, 0, 0.0f },
    { P_BATT_2, 4, ATT_BOTTOM, 0, 0.0f },
    { P_GAS_TANK_2, 5, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_2x1, 6, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_2x2, 7, ATT_BOTTOM, 0, 0.0f },
    { P_ENG_HERON, 8, ATT_BOTTOM, 0, 0.0f },
    { P_MONO_PACK, 4, ATT_SIDE_R, 1, 0.1f },
    { P_LIGHT_L, 0, ATT_SIDE_R, 1, 0.0f },
    { P_LEGS, 8, ATT_SIDE_R, 1, -1.0f },
};

// mining base
static const ShowPart s_show7[] = {
    { P_POD3, 0, ATT_ROOT, 0, 0.0f },
    { P_CHUTE, 0, ATT_TOP, 0, 0.0f },
    { P_ORE_2, 0, ATT_BOTTOM, 0, 0.0f },
    { P_CONVERTER, 2, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_2x4, 3, ATT_BOTTOM, 0, 0.0f },
    { P_FLARE_12, 4, ATT_BOTTOM, 0, 0.0f },
    { P_ENG_WREN, 5, ATT_BOTTOM, 0, 0.0f },
    { P_DRILL_L, 2, ATT_SIDE_R, 0, 0.0f },
    { P_ORE_POD, 3, ATT_SIDE_L, 0, 0.0f },
    { P_LEGS_TRUSS, 4, ATT_SIDE_R, 1, -1.0f },
    { P_ANT_TOWER, 0, ATT_SIDE_R, 0, 0.0f },
};

// 2 m boosters
static const ShowPart s_show8[] = {
    { P_PROBE_BEACON, 0, ATT_ROOT, 0, 0.0f },
    { P_DOCK_2, 0, ATT_TOP, 0, 0.0f },
    { P_TANK_2x6, 0, ATT_BOTTOM, 0, 0.0f },
    { P_ENG_MAGPIE, 2, ATT_BOTTOM, 0, 0.0f },
    { P_SOLAR_ARRAY, 2, ATT_SIDE_R, 1, 2.0f },
    { P_SIDESEP_L, 2, ATT_SIDE_R, 1, -0.5f },
    { P_SRB_L, 5, ATT_SIDE_R, 1, 0.0f },
    { P_NOSE_2, 6, ATT_TOP, 1, 0.0f },
    { P_FIN, 6, ATT_SIDE_R, 1, -2.5f },
};

// 2 m fairing
static const ShowPart s_show9[] = {
    { P_PROBE, 0, ATT_ROOT, 0, 0.0f },
    { P_TANK_1x1, 0, ATT_BOTTOM, 0, 0.0f },
    { P_ADAPTER_21, 1, ATT_BOTTOM, 0, 0.0f },
    { P_DECOUPLER_2, 2, ATT_BOTTOM, 0, 0.0f },
    { P_FAIRING_2, 3, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_2x8, 4, ATT_BOTTOM, 0, 0.0f },
    { P_ENG_LUMEN, 5, ATT_BOTTOM, 0, 0.0f },
    { P_FAIRING_SHELL, 4, ATT_SIDE_L, 1, 0.0f },
    { P_ENG_BARNACLE, 5, ATT_SIDE_R, 1, -2.5f },
    { P_ENG_LIMPET, 5, ATT_SIDE_R, 1, 1.0f },
};

// 3 m capsule
static const ShowPart s_show10[] = {
    { P_POD_CITADEL, 0, ATT_ROOT, 0, 0.0f },
    { P_CHUTE_BIG, 0, ATT_TOP, 0, 0.0f },
    { P_HEATSHIELD_3, 0, ATT_BOTTOM, 0, 0.0f },
    { P_DECOUPLER_3, 2, ATT_BOTTOM, 0, 0.0f },
    { P_MONO_3, 3, ATT_BOTTOM, 0, 0.0f },
    { P_BATT_3, 4, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_3S, 5, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_3x2, 6, ATT_BOTTOM, 0, 0.0f },
    { P_ENG_CONDOR, 7, ATT_BOTTOM, 0, 0.0f },
    { P_LEGS_XL, 7, ATT_SIDE_R, 1, 0.2f },
};

// 3 m booster
static const ShowPart s_show11[] = {
    { P_PROBE_ORACLE, 0, ATT_ROOT, 0, 0.0f },
    { P_NOSE_3, 0, ATT_TOP, 0, 0.0f },
    { P_TANK_3x4, 0, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_3L, 2, ATT_BOTTOM, 0, 0.0f },
    { P_ENG_ALBATROSS, 3, ATT_BOTTOM, 0, 0.0f },
    { P_FIN_L, 3, ATT_SIDE_R, 1, -1.4f },
    { P_FUEL_LINE, 3, ATT_SIDE_R, 1, 1.5f },
};

// 3 m fairing
static const ShowPart s_show12[] = {
    { P_PROBE_BEACON, 0, ATT_ROOT, 0, 0.0f },
    { P_BATT_2, 0, ATT_BOTTOM, 0, 0.0f },
    { P_ADAPTER_32, 1, ATT_BOTTOM, 0, 0.0f },
    { P_DECOUPLER_3, 2, ATT_BOTTOM, 0, 0.0f },
    { P_FAIRING_3, 3, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_3x8, 4, ATT_BOTTOM, 0, 0.0f },
    { P_ENG_GOLIATH, 5, ATT_BOTTOM, 0, 0.0f },
    { P_FAIRING_SHELL, 4, ATT_SIDE_L, 1, 0.0f },
    { P_LADDER_L, 5, ATT_SIDE_R, 0, 1.0f },
    { P_LADDER, 5, ATT_SIDE_L, 0, 2.0f },
    { P_FLAG_MAST, 5, ATT_SIDE_L, 0, -1.0f },
};

// 3 m lander
static const ShowPart s_show13[] = {
    { P_PROBE, 0, ATT_ROOT, 0, 0.0f },
    { P_NOSE_1, 0, ATT_TOP, 0, 0.0f },
    { P_ADAPTER_31, 0, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_3x2, 2, ATT_BOTTOM, 0, 0.0f },
    { P_FLARE_13, 3, ATT_BOTTOM, 0, 0.0f },
    { P_ENG_PLOVER, 4, ATT_BOTTOM, 0, 0.0f },
    { P_LEGS_L, 3, ATT_SIDE_R, 1, -0.4f },
};

// 3 m to 2 m
static const ShowPart s_show14[] = {
    { P_PROBE_BEACON, 0, ATT_ROOT, 0, 0.0f },
    { P_NOSE_2, 0, ATT_TOP, 0, 0.0f },
    { P_ADAPTER_32, 0, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_3x2, 2, ATT_BOTTOM, 0, 0.0f },
    { P_FLARE_23, 3, ATT_BOTTOM, 0, 0.0f },
    { P_ENG_MAGPIE, 4, ATT_BOTTOM, 0, 0.0f },
    { P_LEGS_SHELL, 3, ATT_SIDE_R, 1, -0.4f },
};

// small plane
static const ShowPart s_show15[] = {
    { P_POD_THIMBLE, 0, ATT_ROOT, 0, 0.0f },
    { P_TANK_1x4, 0, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_1x1, 1, ATT_BOTTOM, 0, 0.0f },
    { P_JET_S, 2, ATT_BOTTOM, 0, 0.0f },
    { P_WING_L, 1, ATT_SIDE_R, 1, 0.1f },
    { P_ELEVATOR, 2, ATT_SIDE_R, 1, 0.0f },
};

// big plane
static const ShowPart s_show16[] = {
    { P_POD_DUET, 0, ATT_ROOT, 0, 0.0f },
    { P_TANK_2x6, 0, ATT_BOTTOM, 0, 0.0f },
    { P_JET_L, 1, ATT_BOTTOM, 0, 0.0f },
    { P_WING_S, 1, ATT_SIDE_R, 1, 0.0f },
    { P_ELEVATOR, 1, ATT_SIDE_R, 1, -2.4f },
};

// plane on wheels (wings on top, wheels on the belly): it starts lying on its wheels (PLANE-1)
static const ShowPart s_show17[] = {
    { P_POD1, 0, ATT_ROOT, 0, 0.0f },
    { P_TANK_1x4, 0, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_1x2, 1, ATT_BOTTOM, 0, 0.0f },
    { P_JET_S, 2, ATT_BOTTOM, 0, 0.0f },
    { P_WING_L, 1, ATT_SIDE_L, 0, -0.2f },
    { P_ELEVATOR, 2, ATT_SIDE_R, 1, -0.3f },
    { P_WHEEL, 1, ATT_SIDE_R, 0, 1.5f },
    { P_WHEEL, 1, ATT_SIDE_R, 0, -1.75f },
};

// moon buggy: a battery and a tank lying on two motor wheels (NEW-7)
static const ShowPart s_show18[] = {
    { P_POD1, 0, ATT_ROOT, 0, 0.0f },
    { P_BATT_1, 0, ATT_BOTTOM, 0, 0.0f },
    { P_TANK_1x4, 1, ATT_BOTTOM, 0, 0.0f },
    { P_ROVER_WHEEL, 2, ATT_SIDE_R, 0, 2.0f },
    { P_ROVER_WHEEL, 2, ATT_SIDE_R, 0, -0.3f },
};

// rover: cab on a battery frame, two motor wheels, a light bar up front (rover bodies batch 2026-12-07).
// The wheels sit where the weight is: one on the cab's side, one on the frame, 2.7 m apart with the
// com within 0.02 m of their midpoint (they used to be 0.64 m off it and the rover flipped on its roof).
static const ShowPart s_show19[] = {
    { P_ROVER_CAB, 0, ATT_ROOT, 0, 0.0f },
    { P_ROVER_CHASSIS, 0, ATT_BOTTOM, 0, 0.0f },
    { P_ROVER_WHEEL, 0, ATT_SIDE_R, 0, 0.5f },
    { P_ROVER_WHEEL, 1, ATT_SIDE_R, 0, -0.5f },
    { P_ROVER_LIGHTBAR, 0, ATT_SIDE_L, 0, 0.5f },
};

// miner: tank, refinery and drill, with a radiator carrying their heat away (radiator 2026-12-07)
static const ShowPart s_show20[] = {
    { P_POD3, 0, ATT_ROOT, 0, 0.0f },
    { P_TANK_2x4, 0, ATT_BOTTOM, 0, 0.0f },
    { P_CONVERTER, 1, ATT_BOTTOM, 0, 0.0f },
    { P_DRILL_S, 1, ATT_SIDE_R, 0, 0.0f },
    { P_RADIATOR, 1, ATT_SIDE_L, 0, 0.0f },
};

#define SHOW(n) { #n, s_##n, (int)(sizeof s_##n / sizeof s_##n[0]) }
static const Show s_shows[] = {
    SHOW(show1), SHOW(show2), SHOW(show3), SHOW(show4), SHOW(show5), SHOW(show6),
    SHOW(show7), SHOW(show8), SHOW(show9), SHOW(show10), SHOW(show11),
    SHOW(show12), SHOW(show13), SHOW(show14), SHOW(show15), SHOW(show16),
    SHOW(show17), SHOW(show18), SHOW(show19), SHOW(show20),
};

int demo_show_count(void) { return (int)(sizeof s_shows / sizeof s_shows[0]); }

const char *demo_show_name(int i) { return i >= 0 && i < demo_show_count() ? s_shows[i].name : ""; }

int demo_show_build(const char *name, Craft *bp, int *bad) {
    int at[32];
    for (int i = 0; i < demo_show_count(); i++) {
        const Show *s = &s_shows[i];
        if (strcmp(name, s->name) != 0) continue;
        for (int k = 0; k < s->n; k++) {
            const ShowPart *q = &s->p[k];
            at[k] = k == 0 ? blueprint_place_root(bp, q->def)
                           : blueprint_attach(bp, q->def, at[q->row], q->att, q->off, q->sym);
            if (at[k] >= 0) continue;
            if (bad) *bad = k;
            return -1;
        }
        return 0;
    }
    return 1;
}
