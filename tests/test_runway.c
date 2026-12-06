// test_runway.c - ASK-A11: the flat runway beside the Earth pad. Flat and level all the way, the pads
// and the rest of the ground unchanged, a fast roll along it breaks nothing, and ships that a 0.2.0
// (version 7) save left standing there are moved onto the new ground.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/blueprint.h"
#include "sim/bodies.h"
#include "sim/runway.h"
#include "sim/simint.h"
#include "sim/terrain.h"
#include "../source/game/worldsave_fmt.h"

static World s_w;
static Craft s_bp;

static double R(void) { return g_bodies[BODY_EARTH].radius; }
static double at(double way) { return TERRAIN_PAD_ANGLE - way / R(); }   // + way = the runway side

// From the pad to TERRAIN_STRIP_LEN: exactly the pad's height, level. Past the blend, and on the other
// side of the pad (where pads 1..3 go), the ground is what it was.
TEST(runway_flat_and_the_rest_unchanged) {
    double h0 = terrain_height(BODY_EARTH, TERRAIN_PAD_ANGLE), d, s, worst = 0.0, bank = 0.0;
    int pads;
    for (d = 0.0; d <= TERRAIN_STRIP_LEN; d += 0.5) {
        double h = terrain_height_slope(BODY_EARTH, at(d), &s);
        if (fabs(h - h0) > worst) worst = fabs(h - h0);
        if (fabs(s) > worst) worst = fabs(s);
    }
    for (d = TERRAIN_STRIP_LEN; d < TERRAIN_STRIP_LEN + 200.0; d += 1.0) {
        terrain_height_slope(BODY_EARTH, at(d), &s);
        if (fabs(atan(s / R())) > bank) bank = fabs(atan(s / R()));
    }
    printf("  runway %.0f m: off flat by %.2g at most, end bank up to %.1f deg\n", TERRAIN_STRIP_LEN, worst, bank * 57.29578);
    CHECK(worst < 1e-6);
    CHECK(bank < 15.0 / 57.29578);
    CHECK(!terrain_sea_at(BODY_EARTH, at(TERRAIN_STRIP_LEN)));
    for (pads = 1; pads <= TERRAIN_MAX_PADS; pads += TERRAIN_MAX_PADS - 1) {
        int moved = 0;
        terrain_set_pads(pads);
        for (d = TERRAIN_STRIP_LEN + 200.0; d < 20000.0; d += 3.0) moved += terrain_strip_rise(at(d)) != 0.0;
        for (d = 0.0; d < 20000.0; d += 3.0) moved += terrain_strip_rise(at(-d)) != 0.0;
        CHECK_MSG(moved == 0, "%d pads: %d places changed outside the runway", pads, moved);
    }
    terrain_set_pads(1);
    CHECK(fabs(terrain_strip_rise(at(600.0))) > 1.0);   // it did change the ground along it
}

// A craft on plain wheels (like a plane on its gear) rolling down the runway fast, no brakes: it stays
// in one piece and on the ground the whole way.
TEST(runway_fast_roll_breaks_nothing) {
    int pod, bat, tank, ci, i, v0;
    for (v0 = 30; v0 <= 50; v0 += 10) {
        Vec2d r;
        double a, far = 0.0;
        int air = 0;
        blueprint_clear(&s_bp);
        pod = blueprint_place_root(&s_bp, P_POD1);
        bat = blueprint_attach(&s_bp, P_BATT_1, pod, ATT_BOTTOM, 0.0f, 0);
        tank = blueprint_attach(&s_bp, P_TANK_1x4, bat, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(&s_bp, P_WHEEL, tank, ATT_SIDE_R, 2.0f, 0);
        blueprint_attach(&s_bp, P_WHEEL, tank, ATT_SIDE_R, -0.3f, 0);
        blueprint_autostage(&s_bp);
        ci = tf_spawn(&s_w, &s_bp);
        s_w.crafts[ci].sas = 0;
        tf_run(&s_w, 2.0);
        r = tf_rel_pos(&s_w, ci);
        a = atan2(r.y, r.x);
        s_w.crafts[ci].vel = v2d_add(s_w.crafts[ci].vel, v2d((double)v0 * sin(a), -(double)v0 * cos(a)));
        for (i = 0; i < 40 * 60 && far < 1100.0; i++) {   // most of the runway
            tf_run(&s_w, TF_DT);
            r = tf_rel_pos(&s_w, ci);
            far = (TERRAIN_PAD_ANGLE - atan2(r.y, r.x)) * R();
            air += s_w.crafts[ci].altitude > 3.0f;
        }
        printf("  %d m/s, no brakes: %.0f m down the runway, %d parts, %d frames off the ground\n", v0, far,
               s_w.crafts[ci].nparts, air);
        CHECK(far > 330.0);
        CHECK(s_w.crafts[ci].alive && s_w.crafts[ci].nparts == 5);
        CHECK(air < 30);
    }
}

// A version-7 file the 0.2.0 code wrote (tests/fixtures/runway_worldsave_v7_gen.c.txt): ships standing
// on the ground along the runway, past it, on the far side of the pad and on the Moon. Each stands just
// as high over the new ground as it stood over the old, stays whole and does not move.
TEST(runway_old_save_ships_stand_on_new_ground) {
    static World got;
    static Craft gbp;
    char name[WSFMT_NAME_LEN];
    unsigned char *buf;
    long len;
    int i, n = 0, moved = 0, parked = 0;
    double was[16], before[16][2];
    int soi[16], k;
    FILE *f = fopen("tests/fixtures/runway_worldsave_v7.txt", "r");
    CHECK(f != NULL);
    if (!f) return;
    while (n < 16 && fscanf(f, "%d %d %*f %lf %*d %*d %*d", &k, &soi[n], &was[n]) == 3) n++;
    fclose(f);
    CHECK(n == 9);
    f = fopen("tests/fixtures/runway_worldsave_v7.sav", "rb");
    CHECK(f != NULL);
    if (!f) return;
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = (unsigned char *)malloc((size_t)len);
    CHECK(buf && fread(buf, 1, (size_t)len, f) == (size_t)len && buf[4] == 7);
    fclose(f);
    CHECK(wsfmt_decode(buf, (size_t)len, &got, &gbp, name) == WSF_OK);
    free(buf);
    CHECK(got.goals[BODY_EARTH] == 3 && got.goals[BODY_MOON] == 7);
    for (i = 0; i < n; i++) {
        const Craft *c = &got.crafts[i];
        Vec2d rel = c->parked ? c->parkRel : v2d_sub(c->pos, body_pos(c->soi, got.time));
        double ang = atan2(rel.y, rel.x), now = v2d_len(rel) - (g_bodies[c->soi].radius + terrain_height(c->soi, ang));
        CHECK(c->soi == soi[i] && c->driveM == 0.0f);
        CHECK_MSG(fabs(now - was[i]) < 0.01, "ship %d: %.3f m over the ground, was %.3f", i, now, was[i]);
        // the position agrees with where it is parked before any step: switching crafts reads it
        if (c->parked)
            CHECK_MSG(v2d_len(v2d_sub(v2d_sub(c->pos, body_pos(c->soi, got.time)), c->parkRel)) < 0.01,
                      "ship %d: position left behind the parking spot", i);
        parked += c->parked != 0;
        before[i][0] = rel.x;
        before[i][1] = rel.y;
    }
    CHECK_MSG(parked > 0, "no parked ship in the file: the position check looked at nothing");
    tf_run(&got, 5.0);
    for (i = 0; i < n; i++) {
        const Craft *c = &got.crafts[i];
        Vec2d rel = c->parked ? c->parkRel : v2d_sub(c->pos, body_pos(c->soi, got.time));
        int j, whole = c->alive && c->nparts == 2;
        for (j = 0; j < c->nparts; j++) whole &= part_alive(&c->parts[j]);
        CHECK_MSG(whole, "ship %d broke", i);
        if (v2d_len(v2d_sub(rel, v2d(before[i][0], before[i][1]))) > 0.3) moved++;
    }
    printf("  %d ships from a version-7 save: %d moved more than 0.3 m in 5 s\n", n, moved);
    CHECK(moved == 0);
}
