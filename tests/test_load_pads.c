// test_load_pads.c - reading a save puts its ships on the ground of that save's own pads, not on
// whatever pads the flight before it had on.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/terrain.h"
#include "sim/simint.h"
#include "../source/game/worldsave_fmt.h"

static World s_a, s_b;
static Craft s_bpa, s_bpb;

// A lander with its legs out, standing at angle a on the ground of the pads now on.
static int stand(World *w, double a) {
    Craft bp, *c;
    int p, t, j, ci;
    Vec2f f;
    blueprint_clear(&bp);
    p = blueprint_place_root(&bp, P_POD1);
    t = blueprint_attach(&bp, P_TANK_2x2, p, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_LEGS_L, t, ATT_SIDE_R, 0.0f, 1);
    blueprint_attach(&bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    s_bpa = bp;
    ci = tf_spawn(w, &bp);
    c = &w->crafts[ci];
    j = tf_find(c, P_LEGS_L);
    c->parts[j].state |= PS_ACTIVE;
    c->parts[j].anim = 1.0f;
    craft_recompute(c);
    f = part_leg_foot(&c->parts[j]);
    tf_place(w, ci, BODY_EARTH, a, (double)(c->com.y - f.y), 1, 0.0, 0.0);
    c->grounded = 1;
    return ci;
}

#define NSPOT 31

// Saved with the pads of `saved` (w->pad), read while `live` pads are on: where each ship near pad
// `at` ends up, from the pad out to 150 m either way.
static void read_spots(int saved, int live, int at, Vec2d *out) {
    int k, savedOn = saved ? TERRAIN_MAX_PADS : 1;
    for (k = 0; k < NSPOT; k++) {
        double a = terrain_pad_angle(at) + (double)(10 * k - 150) / g_bodies[BODY_EARTH].radius;
        unsigned char *buf;
        size_t len;
        char name[WSFMT_NAME_LEN];
        int ci;
        terrain_set_pads(savedOn);
        ci = stand(&s_a, a);
        s_a.pad = (uint8_t)saved;
        len = wsfmt_encoded_size(&s_a, &s_bpa);
        buf = (unsigned char *)malloc(len);
        CHECK(wsfmt_encode(&s_a, &s_bpa, "PAD", buf, len) == len);
        terrain_set_pads(live);
        CHECK(wsfmt_decode(buf, len, &s_b, &s_bpb, name) == WSF_OK);
        CHECK(terrain_pads() == live);   // reading a file leaves the ground of the flight in play alone
        free(buf);
        out[k] = tf_rel_pos(&s_b, ci);
    }
    terrain_set_pads(1);
}

// How many spots read differently with the wrong pads on than with the save's own.
static int differ(int saved, int wrong, int at) {
    Vec2d good[NSPOT], bad[NSPOT];
    double worst = 0.0;
    int k, n = 0, own = saved ? TERRAIN_MAX_PADS : 1;
    read_spots(saved, own, at, good);
    read_spots(saved, wrong, at, bad);
    for (k = 0; k < NSPOT; k++) {
        double d = v2d_len(v2d_sub(good[k], bad[k]));
        if (d > worst) worst = d;
        if (d > 0.01) n++;
    }
    printf("  saved with %d pad(s), read with %d on: %d of %d spots differ, worst %.2f m", own, wrong, n,
           NSPOT, worst);
    puts("");
    return n;
}

TEST(loadpads_four_pad_save_read_with_one) {
    CHECK(differ(3, 1, 2) == 0);
}

TEST(loadpads_one_pad_save_read_with_four) {
    CHECK(differ(0, TERRAIN_MAX_PADS, 1) == 0);
}
