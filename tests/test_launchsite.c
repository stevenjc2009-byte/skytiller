// test_launchsite.c - the launch sites (sim/launchsite.h): 3 single pads and the joint pad (2 slots), side by side
// on Earth; the sites ground; the world save that remembers the site (WSFMT 11); old saves and old pads unchanged.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "terrain_hash.h"
#include "../source/game/worldsave_fmt.h"
#include "net/net_proto.h"
#include "sim/blueprint.h"
#include "sim/launchsite.h"
#include "sim/parts.h"
#include "sim/terrain.h"

#define HASH_ONE_PAD 0x892cceffb132932bull   // the same number test_terrain_pads.c holds the one-pad ground to

static double R(void) { return g_bodies[BODY_EARTH].radius; }

TEST(launchsite_table_capacity_and_names) {
    int s;
    CHECK(LAUNCHSITE_COUNT == 4 && LAUNCHSITE_BERTHS == 5 && LAUNCHSITE_DEFAULT == 1);
    CHECK(launchsite_capacity(1) == 1 && launchsite_capacity(2) == 1 && launchsite_capacity(3) == 1);
    CHECK(launchsite_capacity(4) == 2);                                   // the joint pad
    CHECK(launchsite_capacity(0) == 0 && launchsite_capacity(5) == 0 && launchsite_capacity(-1) == 0 && launchsite_capacity(255) == 0);
    for (s = 1; s <= LAUNCHSITE_COUNT; s++) {
        int t;
        CHECK(launchsite_valid(s) && launchsite_name(s)[0] != 0);
        for (t = s + 1; t <= LAUNCHSITE_COUNT; t++) CHECK(strcmp(launchsite_name(s), launchsite_name(t)) != 0);
        CHECK(strlen(launchsite_name(s)) <= 16);                           // fits a menu row
    }
    CHECK(!launchsite_valid(0) && !launchsite_valid(5) && launchsite_name(0)[0] == 0 && launchsite_name(9)[0] == 0);
    CHECK(launchsite_clamp(0) == 1 && launchsite_clamp(7) == 1 && launchsite_clamp(-3) == 1 && launchsite_clamp(3) == 3);
}

TEST(launchsite_slots_and_berths_are_a_bijection) {
    int seen[LAUNCHSITE_BERTHS] = { 0 }, s, k, b;
    for (s = 1; s <= LAUNCHSITE_COUNT; s++)
        for (k = 0; k < LAUNCHSITE_MAX_SLOTS; k++) {
            b = launchsite_berth(s, k);
            if (k < launchsite_capacity(s)) {
                int slot = -1;
                CHECK(launchsite_slot_valid(s, k) && b >= 0 && b < LAUNCHSITE_BERTHS);
                if (b >= 0 && b < LAUNCHSITE_BERTHS) seen[b]++;
                CHECK(launchsite_berth_site(b, &slot) == s && slot == k);   // and back
            } else {
                CHECK(!launchsite_slot_valid(s, k) && b == -1);
            }
        }
    for (b = 0; b < LAUNCHSITE_BERTHS; b++) CHECK(seen[b] == 1);          // every berth belongs to exactly one slot
    CHECK(launchsite_berth(0, 0) == -1 && launchsite_berth(5, 0) == -1 && launchsite_berth(1, -1) == -1 && launchsite_berth(4, 2) == -1);
    CHECK(launchsite_berth_site(-1, NULL) == 0 && launchsite_berth_site(LAUNCHSITE_BERTHS, NULL) == 0);
    CHECK(launchsite_pad_x(0, 0) == 0.0 && launchsite_pad_x(4, 5) == 0.0);   // nothing: 0, never garbage
}

// The relay (no sim) has its own two inline functions with the same numbers: they must not drift.
TEST(launchsite_matches_the_relays_numbers) {
    int s, k;
    CHECK(NET_SITES == LAUNCHSITE_COUNT && NET_BERTHS == LAUNCHSITE_BERTHS);
    for (s = -1; s <= LAUNCHSITE_COUNT + 2; s++) {
        CHECK(net_site_cap(s) == launchsite_capacity(s));
        for (k = -1; k <= LAUNCHSITE_MAX_SLOTS; k++) CHECK(net_site_berth(s, k) == launchsite_berth(s, k));
    }
}

TEST(launchsite_site_1_is_todays_pad_and_the_rest_sit_beside_it) {
    int s, t, k;
    CHECK(launchsite_pad_x(1, 0) == 0.0);
    CHECK(launchsite_angle(1, 0) == TERRAIN_PAD_ANGLE);                    // bit for bit: old saves stand where they stood
    CHECK(launchsite_angle(1, 0) == terrain_pad_angle(0));
    for (s = 1; s <= LAUNCHSITE_COUNT; s++)
        for (k = 0; k < launchsite_capacity(s); k++)
            for (t = 1; t <= LAUNCHSITE_COUNT; t++) {
                int j;
                for (j = 0; j < launchsite_capacity(t); j++) {
                    double d = fabs(launchsite_pad_x(s, k) - launchsite_pad_x(t, j));
                    if (s == t && k == j) CHECK(d == 0.0);
                    else CHECK_MSG(d >= LAUNCHSITE_CRAFT_WIDTH + LAUNCHSITE_GAP, "pads %d/%d and %d/%d are only %.1f m apart", s, k, t, j, d);
                }
            }
    CHECK(launchsite_pad_x(2, 0) == 100.0 && launchsite_pad_x(3, 0) == 200.0);    // the numbers the UI and the report quote
    CHECK(launchsite_pad_x(4, 0) == 300.0 && launchsite_pad_x(4, 1) == 400.0);
    CHECK(launchsite_flat_end() == 440.0);
    CHECK_NEAR((launchsite_angle(4, 1) - launchsite_angle(1, 0)) * R(), 400.0, 1e-6);
}

// Real craft on every berth: neighbours do not touch (widest footprint of the craft stays inside its own 100 m).
TEST(launchsite_craft_on_all_berths_do_not_overlap) {
    static Craft bp, c[LAUNCHSITE_BERTHS];
    int pod, b, s, k;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    terrain_set_sites(1);
    CHECK(terrain_sites() && terrain_pads() == LAUNCHSITE_BERTHS);
    for (s = 1; s <= LAUNCHSITE_COUNT; s++)
        for (k = 0; k < launchsite_capacity(s); k++) {
            b = launchsite_berth(s, k);
            blueprint_spawn(&bp, &c[b], 0.0, b + 1, b);
            { Vec2d rel = v2d_sub(c[b].pos, body_pos(BODY_EARTH, 0.0));
                CHECK_NEAR(atan2(rel.y, rel.x), launchsite_angle(s, k), 1e-9); }   // stands on its berth
        }
    for (b = 1; b < LAUNCHSITE_BERTHS; b++) {
        float x0, y0, x1, y1;
        double gap = v2d_len(v2d_sub(c[b].pos, c[b - 1].pos));
        CHECK_NEAR(gap, LAUNCHSITE_PITCH, 0.5);                                     // chord of a 100 m arc
        craft_bounds(&c[b], &x0, &y0, &x1, &y1);
        CHECK(c[b].halfExtent > 0.0f && (double)(x1 - x0) < LAUNCHSITE_CRAFT_WIDTH);   // the test rocket is well inside the budget
        CHECK(gap - (double)(x1 - x0) >= LAUNCHSITE_GAP);                              // the free gap stays free
    }
    terrain_set_pads(1);
}

TEST(launchsite_ground_is_flat_under_every_berth) {
    int s, k, i;
    double h0;
    terrain_set_sites(1);
    h0 = terrain_height(BODY_EARTH, launchsite_angle(1, 0));
    for (s = 1; s <= LAUNCHSITE_COUNT; s++)
        for (k = 0; k < launchsite_capacity(s); k++)
            for (i = -40; i <= 40; i += 4) {                                // the pad itself: +-40 m
                double h = terrain_height(BODY_EARTH, launchsite_angle(s, k) + (double)i / R());
                CHECK_MSG(h == h0, "site %d slot %d: %.9f m off the pad height at %d m", s, k, h - h0, i);
            }
    for (i = 0; i <= 440; i += 10)                                          // and everything between the berths
        CHECK(terrain_height(BODY_EARTH, TERRAIN_PAD_ANGLE + (double)i / R()) == h0);
    CHECK(terrain_height(BODY_EARTH, TERRAIN_PAD_ANGLE - 1000.0 / R()) == h0);   // the runway as before
    terrain_set_pads(1);
}

// Sites ground is opt-in: everything else keeps the ground it had, bit for bit.
TEST(launchsite_old_ground_is_untouched) {
    int i;
    double want[400];
    CHECK(terrain_pad_hash() == HASH_ONE_PAD);
    for (i = 0; i < 400; i++) want[i] = terrain_height(BODY_EARTH, TERRAIN_PAD_ANGLE + (double)(i - 200) * 7.3 / R());
    terrain_set_sites(1);
    CHECK(terrain_pad_hash() != HASH_ONE_PAD);                              // the strip is longer: the hash sees it
    for (i = 0; i < 200; i++)                                               // runway side and the pad: equal to the one-pad ground
        CHECK(terrain_height(BODY_EARTH, TERRAIN_PAD_ANGLE + (double)(i - 200) * 7.3 / R()) == want[i]);
    terrain_set_pads(1);
    CHECK(!terrain_sites() && terrain_pads() == 1 && terrain_pad_hash() == HASH_ONE_PAD);   // back: exactly the old ground
    terrain_set_sites(1);
    terrain_set_pads(TERRAIN_MAX_PADS);                                     // the old 4 pads, 600 m apart
    CHECK(!terrain_sites() && terrain_pads() == 4 && fabs((terrain_pad_angle(1) - terrain_pad_angle(0)) * R() - 600.0) < 1e-6);
    terrain_set_pads(1);
    for (i = 0; i < 400; i++)
        CHECK(terrain_height(BODY_EARTH, TERRAIN_PAD_ANGLE + (double)(i - 200) * 7.3 / R()) == want[i]);
}

TEST(launchsite_ground_follows_the_world) {
    static World w;
    world_init(&w);
    CHECK(w.site == 0 && w.slot == 0);                                      // a new world / an old save: no site
    terrain_set_pads(1);
    launchsite_set_ground(&w, 0);
    CHECK(!terrain_sites() && terrain_pads() == 1);                         // pad 0: the one-pad ground
    w.pad = 3;
    launchsite_set_ground(&w, 0);
    CHECK(!terrain_sites() && terrain_pads() == 4);                         // an old multi-pad flight
    launchsite_set_ground(&w, 1);
    CHECK(terrain_sites());                                                 // online: always sites
    w.pad = 0;
    launchsite_set_ground(&w, 0);
    CHECK(!terrain_sites() && terrain_pads() == 1);
    w.site = 2;
    launchsite_set_ground(&w, 0);
    CHECK(terrain_sites() && terrain_pads() == LAUNCHSITE_BERTHS);
    terrain_set_pads(1);
}

// ---- the world save: WSFMT 11 ----------------------------------------------------------------------------

static size_t save_world(const World *w, const Craft *bp, unsigned char **out) {
    size_t n = wsfmt_encoded_size(w, bp);
    *out = (unsigned char *)malloc(n);
    CHECK(*out != NULL && wsfmt_encode(w, bp, "SITE", *out, n) == n);
    return n;
}

TEST(launchsite_is_saved_with_the_flight) {
    static World w, got;
    static Craft bp, c, gbp;
    char name[WSFMT_NAME_LEN];
    unsigned char *buf;
    size_t n;
    int s, k;
    blueprint_clear(&bp);
    k = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_TANK_2x4, k, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    CHECK(WSFMT_VERSION == 11 && WSFMT_V_SITE == 11);
    for (s = 1; s <= LAUNCHSITE_COUNT; s++)
        for (k = 0; k < launchsite_capacity(s); k++) {
            world_init(&w);
            blueprint_spawn(&bp, &c, w.time, w.nextUid++, launchsite_berth(s, k));
            world_set_active(&w, world_add_craft(&w, &c));
            w.site = (uint8_t)s;
            w.slot = (uint8_t)k;
            n = save_world(&w, &bp, &buf);
            CHECK(buf[4] == 11);
            memset(&got, 0xA5, sizeof got);
            CHECK(wsfmt_decode(buf, n, &got, &gbp, name) == WSF_OK);
            CHECK_MSG(got.site == s && got.slot == k, "site %d slot %d came back as %d/%d", s, k, got.site, got.slot);
            free(buf);
        }
}

// Nonsense in a file never gives a pad that does not exist: it loads as "before sites".
TEST(launchsite_hostile_save_values_load_as_no_site) {
    static World w, got;
    static Craft bp, c, gbp;
    char name[WSFMT_NAME_LEN];
    static const int bad[][2] = { { 5, 0 }, { 200, 0 }, { 1, 1 }, { 3, 2 }, { 4, 2 }, { 4, 255 }, { 0, 1 }, { 255, 255 } };
    unsigned char *buf;
    size_t n;
    int i, k;
    blueprint_clear(&bp);
    k = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_TANK_2x4, k, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    for (i = 0; i < (int)(sizeof bad / sizeof bad[0]); i++) {
        world_init(&w);
        blueprint_spawn(&bp, &c, w.time, w.nextUid++, 0);
        world_set_active(&w, world_add_craft(&w, &c));
        w.site = (uint8_t)bad[i][0];
        w.slot = (uint8_t)bad[i][1];
        n = save_world(&w, &bp, &buf);
        memset(&got, 0xA5, sizeof got);
        CHECK(wsfmt_decode(buf, n, &got, &gbp, name) == WSF_OK);
        CHECK_MSG(got.site == 0 && got.slot == 0, "site %d slot %d loaded as %d/%d", bad[i][0], bad[i][1], got.site, got.slot);
        free(buf);
    }
}

// A save from before sites (the 0.2.0 fixture, version 7) loads with no site: pad ground, nobody moves.
TEST(launchsite_old_save_loads_with_no_site_and_the_old_ground) {
    static World got;
    static Craft bp;
    unsigned char *buf;
    char name[WSFMT_NAME_LEN];
    long len;
    FILE *f = fopen("tests/fixtures/worldsave_v7_pad.sav", "rb");
    CHECK(f != NULL);
    if (!f) return;
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = (unsigned char *)malloc((size_t)len);
    CHECK(fread(buf, 1, (size_t)len, f) == (size_t)len && buf[4] == 7);
    fclose(f);
    memset(&got, 0x5A, sizeof got);
    CHECK(wsfmt_decode(buf, (size_t)len, &got, &bp, name) == WSF_OK);
    CHECK(got.site == 0 && got.slot == 0 && got.pad == 0);
    launchsite_set_ground(&got, 0);
    CHECK(!terrain_sites() && terrain_pads() == 1 && terrain_pad_hash() == HASH_ONE_PAD);
    free(buf);
}

// The numbers the builder, the relay and the saved worlds agree on, written out (not read from the constants).
TEST(launchsite_the_agreed_numbers) {
    CHECK(launchsite_pad_x(1, 0) == 0.0 && launchsite_pad_x(2, 0) == 100.0 && launchsite_pad_x(3, 0) == 200.0);
    CHECK(launchsite_pad_x(4, 0) == 300.0 && launchsite_pad_x(4, 1) == 400.0);
    CHECK(launchsite_flat_end() == 440.0);
    CHECK(LAUNCHSITE_CRAFT_WIDTH + LAUNCHSITE_GAP == LAUNCHSITE_PITCH);           // two 60 m craft keep 40 m between them
    CHECK(launchsite_capacity(1) == 1 && launchsite_capacity(3) == 1 && launchsite_capacity(4) == 2);
    CHECK(launchsite_angle(1, 0) == TERRAIN_PAD_ANGLE);                           // site 1 is where the pad always was
}
