// test_flightlog.c - flight log of records (GAME-7): what a flight writes down, the list per craft
// name with the best of all, the file text, the save.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/dock.h"
#include "sim/flightlog.h"
#include "sim/terrain.h"
#include "../source/game/worldsave_fmt.h"

static World w;

static int near(double a, double b, double tol) { return fabs(a - b) <= tol; }

static int pod_ship(void) {
    Craft bp;
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_POD1);
    return tf_spawn(&w, &bp);
}

TEST(flightlog_standing_on_the_pad_is_no_flight) {
    int ci = pod_ship();
    tf_run(&w, 4.0);
    CHECK(w.crafts[ci].rec.flown == 0 && w.crafts[ci].rec.topAlt == 0.0 && w.crafts[ci].rec.longest == 0.0);
}

// Straight up and down again: the tops are the real ones and do not shrink on the way down.
TEST(flightlog_tops_of_a_fall) {
    int ci = pod_ship(), i;
    double alt = 0.0, sp = 0.0, t0;
    FlightRec *r = &w.crafts[ci].rec;
    tf_run(&w, 1.0);
    tf_place(&w, ci, BODY_EARTH, TERRAIN_PAD_ANGLE, 3000.0, 1, 60.0, 0.0);
    t0 = w.time;
    for (i = 0; i < 60 * 12; i++) {
        double h, s;
        world_step(&w, TF_DT);
        h = v2d_len(tf_rel_pos(&w, ci)) - g_bodies[BODY_EARTH].radius;
        s = v2d_len(tf_rel_vel(&w, ci));
        if (h > alt) alt = h;
        if (s > sp) sp = s;
    }
    CHECK(r->flown && r->flying);
    CHECK_MSG(near(r->topAlt, alt, 0.01) && alt > 2900.0, "top %g seen %g", r->topAlt, alt);
    CHECK_MSG(near(r->topSpeed, sp, 0.01) && sp >= 59.0, "speed %g seen %g", r->topSpeed, sp);
    CHECK_MSG(near(r->longest, w.time - t0, 0.05), "air %g", r->longest);
    CHECK(near(flightrec_air_time(&w, &w.crafts[ci]), r->longest, 0.05));
}

// Farthest landing: along the ground from the launch place; a nearer one later does not replace
// it, the flight clock stops on the ground and starts again for the next flight. The pod comes down
// on the pad; the launch place is moved instead (the ground far away is steep).
static int pod_lands(int ci) {
    int i, up = 0;
    FlightRec *r = &w.crafts[ci].rec;
    tf_place(&w, ci, BODY_EARTH, TERRAIN_PAD_ANGLE, 3.2, 1, 0.0, 0.0);
    w.crafts[ci].restFrames = 0;
    w.crafts[ci].parked = 0;
    for (i = 0; i < 60 * 40 && !(up && !r->flying); i++) { world_step(&w, TF_DT); up |= r->flying; }
    return up && !r->flying && w.crafts[ci].alive;
}

TEST(flightlog_landing_distance_and_flight_time) {
    int ci = pod_ship();
    double R = g_bodies[BODY_EARTH].radius, air;
    FlightRec *r = &w.crafts[ci].rec;
    tf_run(&w, 1.0);
    CHECK(r->body == BODY_EARTH && near(r->ang, TERRAIN_PAD_ANGLE, 1e-3));
    r->ang = TERRAIN_PAD_ANGLE - 6000.0 / R;
    CHECK(pod_lands(ci) && r->flown);
    CHECK_MSG(near(r->farLand, 6000.0, 60.0), "landed %g", r->farLand);
    air = r->longest;
    CHECK(air > 0.1 && air < 40.0);
    tf_run(&w, 30.0);
    CHECK(r->longest == air);                                           // standing still adds nothing
    CHECK(near(r->ang, TERRAIN_PAD_ANGLE - 6000.0 / R, 1e-9));          // still the first launch place
    r->ang = TERRAIN_PAD_ANGLE - 1000.0 / R;
    CHECK(pod_lands(ci));
    CHECK_MSG(near(r->farLand, 6000.0, 60.0), "landed %g", r->farLand);
    r->ang = TERRAIN_PAD_ANGLE + 9000.0 / R;                            // the other way round: farther
    CHECK(pod_lands(ci));
    CHECK_MSG(near(r->farLand, 9000.0, 60.0), "landed %g", r->farLand);
}

TEST(flightlog_landing_on_another_body_is_the_straight_line) {
    int ci = pod_ship(), i;
    double want;
    FlightRec *r = &w.crafts[ci].rec;
    tf_run(&w, 1.0);
    tf_place(&w, ci, BODY_MOON, 0.3, 8.0, 1, 0.0, 0.0);
    w.crafts[ci].restFrames = 0;
    for (i = 0; i < 60 * 60 && !(r->flown && !r->flying); i++) world_step(&w, TF_DT);
    CHECK(r->flown && !r->flying);
    want = v2d_len(v2d_sub(w.crafts[ci].pos, body_pos(BODY_EARTH, w.time)));
    CHECK_MSG(near(r->farLand, want, g_bodies[BODY_EARTH].radius * 1.1) && r->farLand > 1e6, "%g want %g", r->farLand, want);
    CHECK(near(r->topAlt, want - g_bodies[BODY_EARTH].radius, want * 0.01));
}

TEST(flightlog_only_my_rockets) {
    FlightLog L;
    int ci = pod_ship();
    memset(&L, 0, sizeof L);
    tf_run(&w, 0.5);
    tf_place(&w, ci, BODY_EARTH, 1.45, 3000.0, 1, 60.0, 0.0);
    w.crafts[ci].altitude = 3000.0f;
    w.crafts[ci].remote = 2;
    flightrec_step(&w);
    CHECK(!w.crafts[ci].rec.flown && flog_from_world(&L, &w) == 0);
    w.crafts[ci].remote = 0;
    w.crafts[ci].kind = CRAFT_DEBRIS;
    flightrec_step(&w);
    CHECK(!w.crafts[ci].rec.flown);
    w.crafts[ci].kind = CRAFT_ROCKET;
    flightrec_step(&w);
    CHECK(w.crafts[ci].rec.flown && flog_from_world(&L, &w) == 1 && L.n == 1);
    CHECK(flog_from_world(&L, &w) == 0);          // nothing new: no write needed
    w.crafts[ci].remote = 2;
    w.crafts[ci].rec.topAlt = 9e9;
    CHECK(flog_from_world(&L, &w) == 0 && L.best[FLOG_ALT].v[FLOG_ALT] < 9e9);
}

TEST(flightlog_list_per_name_and_best_of_all) {
    FlightLog L;
    double a[4] = { 100.0, 50.0, 10.0, 0.0 }, b[4] = { 80.0, 90.0, 5.0, 700.0 }, c[4] = { 90.0, 60.0, 12.0, 0.0 };
    int i;
    char nm[16];
    memset(&L, 0, sizeof L);
    CHECK(flog_add(&L, "ALPHA", a) == 1 && flog_add(&L, "BETA", b) == 1 && L.n == 2);
    CHECK(strcmp(L.row[0].name, "BETA") == 0);               // newest first
    CHECK(flog_add(&L, "ALPHA", c) == 1 && L.n == 2);
    CHECK(strcmp(L.row[0].name, "ALPHA") == 0);
    CHECK(L.row[0].v[0] == 100.0 && L.row[0].v[1] == 60.0 && L.row[0].v[2] == 12.0);   // biggest of each
    CHECK(flog_add(&L, "ALPHA", c) == 0);
    CHECK(strcmp(L.best[FLOG_ALT].name, "ALPHA") == 0 && L.best[FLOG_ALT].v[FLOG_ALT] == 100.0);
    CHECK(strcmp(L.best[FLOG_SPEED].name, "BETA") == 0 && strcmp(L.best[FLOG_LAND].name, "BETA") == 0);
    b[0] = NAN; b[1] = INFINITY; b[2] = -5.0; b[3] = 1e300;
    CHECK(flog_add(&L, "BETA", b) == 0);                     // junk is no record
    for (i = 0; i < FLOG_MAX + 5; i++) {
        snprintf(nm, sizeof nm, "SHIP %d", i);
        CHECK(flog_add(&L, nm, c) == 1);
    }
    CHECK(L.n == FLOG_MAX && strcmp(L.row[0].name, "SHIP 36") == 0);
    for (i = 0; i < L.n; i++) CHECK(strcmp(L.row[i].name, "ALPHA") != 0);   // pushed out ...
    CHECK(strcmp(L.best[FLOG_ALT].name, "ALPHA") == 0);      // ... but its record stands
}

TEST(flightlog_file_text_roundtrip_and_junk) {
    static char buf[FLOG_TEXT_MAX];
    static const char bad[] = "SKYLOG 1\nR 1 2 x 4 NOPE\nR 5 6 7\nhello\nR nan inf 3 4 ODD\nB 9 0 0 0 GHOST\nR 1 2 3 4 OK SHIP\n";
    FlightLog L, M;
    size_t n;
    int i, k;
    memset(&L, 0, sizeof L);
    for (i = 0; i < FLOG_MAX + 3; i++) {
        double v[4] = { 1000.5 * i + 1.0, 1e9 / (i + 1), 86400.0 * i + 2.0, 12.0 * i + 3.0 };
        char nm[16];
        snprintf(nm, sizeof nm, "MY SHIP %d", i);
        flog_add(&L, nm, v);
    }
    n = flog_write(&L, buf, sizeof buf);
    CHECK(n > 0 && n < sizeof buf && flog_read(&M, buf, n) == FLOG_MAX && M.n == L.n);
    for (i = 0; i < L.n; i++) {
        CHECK(strcmp(L.row[i].name, M.row[i].name) == 0);
        for (k = 0; k < 4; k++) CHECK(near(L.row[i].v[k], M.row[i].v[k], 0.001));
    }
    for (k = 0; k < 4; k++)
        CHECK(strcmp(L.best[k].name, M.best[k].name) == 0 && near(L.best[k].v[k], M.best[k].v[k], 0.001));
    CHECK(strcmp(M.best[FLOG_SPEED].name, "MY SHIP 0") == 0);   // its row is gone, its record is not
    CHECK(flog_write(&L, buf, 200) == 0);                       // too small: says so
    CHECK(flog_read(&M, bad, sizeof bad - 1) == 2);             // ODD and OK SHIP
    CHECK(strcmp(M.row[0].name, "OK SHIP") == 0 && M.row[0].v[3] == 4.0);
    CHECK(M.best[FLOG_ALT].v[FLOG_ALT] == 9.0 && strcmp(M.best[FLOG_ALT].name, "GHOST") == 0);
    CHECK(isfinite(M.best[FLOG_SPEED].v[FLOG_SPEED]));
    CHECK(flog_read(&M, "garbage\nR 1 2 3 4 A\n", 20) == 0 && M.n == 0);
    CHECK(flog_read(&M, "", 0) == 0 && M.n == 0);
}

TEST(flightlog_text) {
    char b[24];
    flog_text(b, sizeof b, FLOG_ALT, 0.0); CHECK(strcmp(b, "-") == 0);
    flog_text(b, sizeof b, FLOG_ALT, 950.0); CHECK(strcmp(b, "950 M") == 0);
    flog_text(b, sizeof b, FLOG_ALT, 31234.0); CHECK(strcmp(b, "31.2 KM") == 0);
    flog_text(b, sizeof b, FLOG_SPEED, 7800.0); CHECK(strcmp(b, "7800 M/S") == 0);
    flog_text(b, sizeof b, FLOG_TIME, 65.4); CHECK(strcmp(b, "1M 05S") == 0);
    flog_text(b, sizeof b, FLOG_TIME, 3725.0); CHECK(strcmp(b, "1H 02M") == 0);
    flog_text(b, sizeof b, FLOG_TIME, 2.0 * 86400.0 + 7200.0); CHECK(strcmp(b, "2D 02H") == 0);
    flog_text(b, sizeof b, FLOG_LAND, 1.25e10); CHECK(strcmp(b, "12.50 M KM") == 0);
}

// Found already flying (a world from before the records): nobody knows where it was launched, so no landing is far.
TEST(flightlog_launch_place_unknown) {
    static World got;
    static Craft bp, gbp;
    char name[WSFMT_NAME_LEN];
    unsigned char *buf;
    size_t n;
    int ci = pod_ship(), i;
    FlightRec *r = &w.crafts[ci].rec;
    memset(r, 0, sizeof *r);
    tf_place(&w, ci, BODY_MOON, 0.3, 80000.0, 0, 0.0, 1500.0);
    world_step(&w, TF_DT);
    CHECK(r->flown && r->flying);
    tf_place(&w, ci, BODY_EARTH, TERRAIN_PAD_ANGLE, 3.2, 1, 0.0, 0.0);
    w.crafts[ci].restFrames = 0;
    for (i = 0; i < 60 * 40 && r->flying; i++) world_step(&w, TF_DT);
    CHECK(!r->flying && r->longest > 0.1);
    CHECK_MSG(r->farLand == 0.0, "landed %g m from a place nobody knows", r->farLand);
    CHECK(pod_lands(ci) && r->farLand == 0.0);              // nor is the place it stood on since
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_POD1);
    n = wsfmt_encoded_size(&w, &bp);
    buf = (unsigned char *)malloc(n);
    CHECK(wsfmt_encode(&w, &bp, "L", buf, n) == n && wsfmt_decode(buf, n, &got, &gbp, name) == WSF_OK);
    CHECK(got.crafts[ci].rec.body == r->body && got.crafts[ci].rec.flown);
    free(buf);
}

TEST(flightlog_docked_ships_keep_their_own_records) {
    static Craft a, b;
    Craft cb;
    int ia, ib, r;
    blueprint_clear(&a);
    r = blueprint_place_root(&a, P_POD1);
    blueprint_attach(&a, P_DOCK_1, r, ATT_TOP, 0.0f, 0);
    b = a;
    ia = tf_spawn(&w, &a);
    blueprint_spawn(&b, &cb, 0.0, 77, 0);
    ib = world_add_craft(&w, &cb);
    strcpy(w.crafts[ia].name, "ONE");
    strcpy(w.crafts[ib].name, "TWO");
    tf_place(&w, ia, BODY_EARTH, 0.4, 300000.0, 0, 0.0, 900.0);
    tf_place(&w, ib, BODY_EARTH, 0.4, 300010.0, 0, 0.0, 900.0);
    w.crafts[ia].rec.flown = w.crafts[ib].rec.flown = 1;
    w.crafts[ia].rec.topSpeed = 5000.0;
    w.crafts[ib].rec.topSpeed = 70.0;
    CHECK(dock_merge(&w, ia, 1, ib, 1) == 1);
    CHECK(w.crafts[ia].rec.topSpeed == 5000.0);
    ib = world_undock(&w, ia, -1);
    CHECK(ib >= 0 && strcmp(w.crafts[ib].name, "TWO") == 0);
    CHECK(w.crafts[ib].rec.topSpeed == 70.0 && w.crafts[ia].rec.topSpeed == 5000.0);
}

static int same_rec(const FlightRec *a, const FlightRec *b) {   // field by field: padding is not saved
    return a->flown == b->flown && a->flying == b->flying && a->body == b->body && a->ang == b->ang &&
           a->t0 == b->t0 && a->topAlt == b->topAlt && a->topSpeed == b->topSpeed &&
           a->longest == b->longest && a->farLand == b->farLand && a->by == b->by;
}

TEST(flightlog_saved_with_the_flight) {
    static World got;
    static Craft bp, gbp;
    char name[WSFMT_NAME_LEN];
    size_t n;
    unsigned char *buf;
    int ci = pod_ship();
    FlightRec r = { 1, 1, BODY_EARTH, 1.25, 12.5, 3000.0, 450.0, 99.0, 1234.0, 0 };
    w.crafts[ci].rec = r;
    r.topAlt = 7.0;
    r.by = 2;
    w.crafts[ci].parts[0].ship = 2;
    w.crafts[ci].ships[1].rec = r;
    strcpy(w.crafts[ci].ships[1].name, "GUEST");
    w.crafts[ci].ships[1].been = 0x21;
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_POD1);
    n = wsfmt_encoded_size(&w, &bp);
    buf = (unsigned char *)malloc(n);
    CHECK(wsfmt_encode(&w, &bp, "L", buf, n) == n);
    CHECK(wsfmt_decode(buf, n, &got, &gbp, name) == WSF_OK);
    CHECK(same_rec(&got.crafts[ci].rec, &w.crafts[ci].rec));
    CHECK(same_rec(&got.crafts[ci].ships[1].rec, &r) && got.crafts[ci].ships[1].been == 0x21 && got.crafts[ci].parts[0].ship == 2);
    CHECK(strcmp(got.crafts[ci].ships[1].name, "GUEST") == 0 && !got.crafts[ci].ships[0].name[0]);
    w.crafts[ci].ships[1].rec.farLand = NAN;   // a damaged number is refused, there too
    CHECK(wsfmt_encode(&w, &bp, "L", buf, n) == n);
    CHECK(wsfmt_decode(buf, n, &got, &gbp, name) == WSF_RANGE);
    w.crafts[ci].ships[1].rec.farLand = 1.0;
    w.crafts[ci].rec.topSpeed = NAN;   // a damaged number is refused
    CHECK(wsfmt_encode(&w, &bp, "L", buf, n) == n);
    CHECK(wsfmt_decode(buf, n, &got, &gbp, name) == WSF_RANGE);
    free(buf);
}
