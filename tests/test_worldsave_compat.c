// test_worldsave_compat.c - saves survive format changes: the version-1 file written by
// commit bfd7412 (tests/fixtures/worldsave_v1.sav) and the first version-2 file
// (tests/fixtures/worldsave_v2.sav) load back byte-identical (except that command parts,
// which held no charge before v3, load full: parts.c ecMax), the version-3 file
// (tests/fixtures/worldsave_v3.sav) loads exactly; non-finite numbers and
// damaged streams are refused, never loaded. The format .c files are compiled in
// test_worldsave.c; this file only calls them.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "worldsave_fixture.h"
#include "../source/game/worldsave_fmt.h"
#include "../source/sim/goals.h"
#include "../source/sim/part_flip.h"
#include "../source/game/worldsave_int.h"

static unsigned char *read_fixture(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    unsigned char *buf = NULL;
    long len;
    *n = 0;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) == 0 && (len = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0) {
        buf = (unsigned char *)malloc((size_t)len);
        if (buf && fread(buf, 1, (size_t)len, f) == (size_t)len) *n = (size_t)len;
    }
    fclose(f);
    return buf;
}

// Files before v3 kept no charge: pods (defs 0, 1) and the probe (def 2) load full of
// charge (parts.c ecMax, written out here so the check does not share the loader's code);
// the fixture's other parts (defs 3, 4: tanks) keep their saved fuel.
static void want_old_defaults(Craft *c) {
    static const float ecMax[3] = { 50.0f, 150.0f, 30.0f };   // POD1, POD3, PROBE
    for (int i = 0; i < c->nparts; i++)
        if (c->parts[i].def <= 2) c->parts[i].fuel = ecMax[c->parts[i].def];
}

// Since world save v10 the loader clears the stack-part flips of older files (they were left-right mirrors), so the
// expectation gets the same clearing (side / shell flips stay). A v1 file goes through the raw-struct decoder
// (worldsave_v1.c); wsio_upgrade clears its stack flips the same way (every version 1..9, none from 10).
static void want_flips_cleared(World *w, Craft *bp, int ver) {
    if (!flip_legacy_clear(FLIPSRC_WORLD, ver)) return;
    for (int k = 0; k < WORLD_MAX_CRAFTS; k++) flip_clear_stack(&w->crafts[k]);
    flip_clear_stack(bp);
}

// Every byte of the decoded World / blueprint equals the fixture content.
static void check_fixture_file(const char *path) {
    static World want, got; static Craft wbp, gbp;
    char name[WSFMT_NAME_LEN], desc[WSFMT_DESC_LEN];
    size_t n;
    unsigned char *buf = read_fixture(path, &n);
    CHECK_MSG(buf != NULL, "missing %s", path);
    if (!buf) return;
    wsfix_fill(&want, &wbp);
    for (int k = 0; k < WORLD_MAX_CRAFTS; k++) want_old_defaults(&want.crafts[k]);
    want_old_defaults(&wbp);
    want_flips_cleared(&want, &wbp, buf[4]);
    memset(&got, 0x5A, sizeof got);
    memset(&gbp, 0x5A, sizeof gbp);
    CHECK(wsfmt_peek(buf, n, desc, sizeof desc) == WSF_OK);
    CHECK(strcmp(desc, "FIX CRAFT 1 - MERCURY ORBIT - T+1D 10:17") == 0);
    CHECK(wsfmt_decode(buf, n, &got, &gbp, name) == WSF_OK);
    CHECK(strcmp(name, "FIX_DESIGN") == 0);
    CHECK(memcmp(&want, &got, sizeof want) == 0);
    CHECK(memcmp(&wbp, &gbp, sizeof wbp) == 0);
    CHECK(isinf(got.crafts[3].orbit.ra) && got.crafts[3].nparts == 6);
    CHECK_NEAR(got.crafts[1].parts[2].fuel, 200.5, 0.0);
    CHECK_NEAR(got.crafts[0].parts[0].fuel, 50.0, 0.0);    // Acorn Pod: full charge
    CHECK_NEAR(got.crafts[1].parts[1].fuel, 30.0, 0.0);    // probe (def 2): full charge
    CHECK(got.crafts[2].sasMode == 0 && got.crafts[2].rcsOn == 0);   // v3 fields: defaults
    CHECK_NEAR(got.time, 123456.789, 0.0);
    CHECK(got.crafts[5].uid == 55 && got.nflags == 2 && strcmp(got.flags[1].label, "MUN_2") == 0);
    free(buf);
}

TEST(worldsave_v1_fixture_loads_identical) {
    check_fixture_file("tests/fixtures/worldsave_v1.sav");
}

// The first field-by-field file: every later version must still load it unchanged.
TEST(worldsave_v2_fixture_loads_identical) {
    check_fixture_file("tests/fixtures/worldsave_v2.sav");
}

// The first file with power / RCS / SAS fields: loads exactly, charge as saved.
TEST(worldsave_v3_fixture_loads_identical) {
    static World want, got; static Craft wbp, gbp;
    char name[WSFMT_NAME_LEN];
    size_t n;
    unsigned char *buf = read_fixture("tests/fixtures/worldsave_v3.sav", &n);
    CHECK_MSG(buf != NULL, "missing %s", "tests/fixtures/worldsave_v3.sav");
    if (!buf) return;
    CHECK(buf[4] == 3);
    wsfix_fill_v3(&want, &wbp);
    want_flips_cleared(&want, &wbp, buf[4]);
    memset(&got, 0x5A, sizeof got);
    memset(&gbp, 0x5A, sizeof gbp);
    CHECK(wsfmt_decode(buf, n, &got, &gbp, name) == WSF_OK);
    CHECK(memcmp(&want, &got, sizeof want) == 0);
    CHECK(memcmp(&wbp, &gbp, sizeof wbp) == 0);
    CHECK_NEAR(got.crafts[0].parts[0].fuel, 7.25, 0.0);    // saved charge, not refilled
    CHECK(got.crafts[2].sasMode == 3 && got.crafts[1].rcsOn == 1 && got.crafts[3].resWhy == 0x126);
    CHECK_NEAR(got.crafts[1].ecIn, 2.5, 0.0);
    free(buf);
}

// Writing now and reading back gives the same bytes (no field forgotten either way).
TEST(worldsave_current_roundtrip_identical) {
    static World w, got; static Craft bp, gbp;
    char name[WSFMT_NAME_LEN];
    wsfix_fill_v3(&w, &bp);
    size_t n = wsfmt_encoded_size(&w, &bp);
    unsigned char *buf = (unsigned char *)malloc(n);
    CHECK(n > 1000 && n < 62452);   // smaller than the raw v1 file: only used parts are written
    CHECK(wsfmt_encode(&w, &bp, "FIX_DESIGN", buf, n) == n);
    CHECK(wsfmt_encode(&w, &bp, "FIX_DESIGN", buf, n - 1) == 0);   // too small a buffer
    CHECK(buf[4] == WSFMT_VERSION);
    memset(&got, 0xA5, sizeof got);
    CHECK(wsfmt_decode(buf, n, &got, &gbp, name) == WSF_OK);
    CHECK(memcmp(&w, &got, sizeof w) == 0);
    CHECK(memcmp(&bp, &gbp, sizeof bp) == 0);
    // one-off: how tests/fixtures/worldsave_v3.sav was made (v2 the same way, with
    // SKY_WRITE_V2_FIXTURE and wsfix_fill, by the version-2 writer)
    if (getenv("SKY_WRITE_V3_FIXTURE")) {
        FILE *f = fopen("tests/fixtures/worldsave_v3.sav", "wb");
        if (f) { fwrite(buf, 1, n, f); fclose(f); }
    }
    free(buf);
}

static uint32_t fnv(const unsigned char *p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}
static void put32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24);
}
#define HDR 116   // header size (worldsave_int.h WSH_SIZE)

// Damage with a VALID checksum (so only the payload checks can catch it).
TEST(worldsave_refuses_damaged_payload_with_valid_crc) {
    static World w, out; static Craft bp, obp;
    char name[WSFMT_NAME_LEN];
    wsfix_fill(&w, &bp);
    size_t n = wsfmt_encoded_size(&w, &bp);
    unsigned char *buf = (unsigned char *)malloc(n), *c = (unsigned char *)malloc(n);
    CHECK(wsfmt_encode(&w, &bp, "X", buf, n) == n);
    // Blueprint part count (after alive, kind, uid, name length + 11 name bytes) = 200.
    memcpy(c, buf, n);
    CHECK(c[HDR + 12] == 11 && c[HDR + 24] == 3 + 7);
    c[HDR + 24] = 200;
    put32(c + 24, fnv(c + HDR, n - HDR));
    memset(&out, 0x7, sizeof out);
    CHECK(wsfmt_decode(c, n, &out, &obp, name) == WSF_RANGE);
    CHECK(((unsigned char *)&out)[0] == 7);   // output untouched on refusal
    // Cut-off payload with a matching length word and checksum: runs out, refused.
    memcpy(c, buf, n);
    put32(c + 20, (uint32_t)(n - HDR - 9));
    put32(c + 24, fnv(c + HDR, n - HDR - 9));
    CHECK(wsfmt_decode(c, n - 9, &out, &obp, name) == WSF_SHORT);
    // Extra bytes after a complete payload: not what this version wrote.
    unsigned char *big = (unsigned char *)calloc(1, n + 4);
    memcpy(big, buf, n);
    put32(big + 20, (uint32_t)(n + 4 - HDR));
    put32(big + 24, fnv(big + HDR, n + 4 - HDR));
    CHECK(wsfmt_decode(big, n + 4, &out, &obp, name) == WSF_RANGE);
    // Random damage, checksum fixed up each time: never a crash, never a bad world.
    int ok = 0, refused = 0;
    srand(12345);
    for (int k = 0; k < 400; k++) {
        memcpy(c, buf, n);
        for (int j = 0; j < 4; j++) c[HDR + (size_t)rand() % (n - HDR)] = (unsigned char)rand();
        put32(c + 24, fnv(c + HDR, n - HDR));
        int r = wsfmt_decode(c, n, &out, &obp, name);
        if (r == WSF_OK) {
            ok++;
            CHECK(out.active >= 0 && out.active < WORLD_MAX_CRAFTS && out.nflags <= WORLD_MAX_FLAGS);
        } else refused++;
    }
    printf("  random damage: %d loaded, %d refused\n", ok, refused);
    CHECK(refused > 0 && ok + refused == 400);
    free(big); free(c); free(buf);
}

// Version-1 files are still refused when damaged or written with another layout.
TEST(worldsave_v1_damaged_refused) {
    static World out; static Craft obp;
    char name[WSFMT_NAME_LEN], d[WSFMT_DESC_LEN];
    size_t n;
    unsigned char *buf = read_fixture("tests/fixtures/worldsave_v1.sav", &n);
    CHECK(buf != NULL && n == 62452);
    if (!buf) return;
    unsigned char *c = (unsigned char *)malloc(n);
    memcpy(c, buf, n); c[n - 5] ^= 0xFF;
    CHECK(wsfmt_decode(c, n, &out, &obp, name) == WSF_CRC);
    CHECK(wsfmt_peek(c, n, d, sizeof d) == WSF_CRC);
    CHECK(wsfmt_decode(buf, n - 1, &out, &obp, name) == WSF_SHORT);
    CHECK(wsfmt_decode(buf, n / 2, &out, &obp, name) == WSF_SHORT);
    memcpy(c, buf, n); c[8] ^= 4;   // sizeof(World) of some other build
    CHECK(wsfmt_decode(c, n, &out, &obp, name) == WSF_SIZES);
    memcpy(c, buf, n); c[16] ^= 1;  // sizeof(Part) of some other build
    CHECK(wsfmt_peek(c, n, d, sizeof d) == WSF_SIZES);
    free(c); free(buf);
}

// Encoding a world with an impossible count fails instead of writing a file that
// cannot load, and leaves the world as it was.
TEST(worldsave_encode_refuses_bad_counts) {
    static World w; static Craft bp;
    unsigned char buf[64];
    wsfix_fill(&w, &bp);
    w.crafts[2].nparts = CRAFT_MAX_PARTS + 1;
    CHECK(wsfmt_encoded_size(&w, &bp) == 0);
    CHECK(wsfmt_encode(&w, &bp, "X", buf, sizeof buf) == 0);
    CHECK(w.crafts[2].nparts == CRAFT_MAX_PARTS + 1);
}

// Encodes the fixture world after `poke` changed it; returns the decode result.
static int decode_poked(void (*poke)(World *w, Craft *bp)) {
    static World w, out; static Craft bp, obp;
    char name[WSFMT_NAME_LEN];
    wsfix_fill(&w, &bp);
    poke(&w, &bp);
    size_t n = wsfmt_encoded_size(&w, &bp);
    unsigned char *buf = (unsigned char *)malloc(n);
    size_t got = wsfmt_encode(&w, &bp, "X", buf, n);
    int r = got == n ? wsfmt_decode(buf, got, &out, &obp, name) : -100;
    free(buf);
    return r;
}

static void nan_pos(World *w, Craft *bp) { (void)bp; w->crafts[1].pos.x = NAN; }
static void inf_vel(World *w, Craft *bp) { (void)bp; w->crafts[0].vel.y = -INFINITY; }
static void nan_rot(World *w, Craft *bp) { (void)bp; w->crafts[2].rot = NAN; }
static void nan_part(World *w, Craft *bp) { (void)bp; w->crafts[3].parts[4].fuel = NAN; }
static void inf_bp_part(World *w, Craft *bp) { (void)w; bp->parts[0].x = INFINITY; }
static void nan_flag(World *w, Craft *bp) { (void)bp; w->flags[1].ang = NAN; }
static void nan_rails_orbit(World *w, Craft *bp) { (void)bp; w->crafts[1].orbit.e = NAN; }
static void nan_park(World *w, Craft *bp) { (void)bp; w->crafts[2].parkRel.y = NAN; }
static void nan_time(World *w, Craft *bp) { (void)bp; w->time = NAN; }
static void inf_mass(World *w, Craft *bp) { (void)bp; w->crafts[0].mass = INFINITY; }
static void nan_throttle(World *w, Craft *bp) { (void)bp; w->crafts[3].throttle = NAN; }
static void nan_bp_alt(World *w, Craft *bp) { (void)w; bp->altitude = NAN; }
static void nan_rcs(World *w, Craft *bp) { (void)bp; w->crafts[1].rcsX = NAN; }
static void inf_ec(World *w, Craft *bp) { (void)bp; w->crafts[0].ecOut = INFINITY; }
static void bad_sas_mode(World *w, Craft *bp) { (void)bp; w->crafts[2].sasMode = 6; }
static void nan_dead(World *w, Craft *bp) { (void)bp; w->crafts[9].pos.x = NAN; }
static void nothing(World *w, Craft *bp) { (void)w; (void)bp; }

TEST(worldsave_refuses_non_finite) {
    CHECK(decode_poked(nothing) == WSF_OK);   // the same file without the bad number loads
    CHECK(decode_poked(nan_pos) == WSF_RANGE);
    CHECK(decode_poked(inf_vel) == WSF_RANGE);
    CHECK(decode_poked(nan_rot) == WSF_RANGE);
    CHECK(decode_poked(nan_part) == WSF_RANGE);
    CHECK(decode_poked(inf_bp_part) == WSF_RANGE);
    CHECK(decode_poked(nan_flag) == WSF_RANGE);
    CHECK(decode_poked(nan_rails_orbit) == WSF_RANGE);
    CHECK(decode_poked(nan_park) == WSF_RANGE);
    CHECK(decode_poked(nan_time) == WSF_RANGE);
    CHECK(decode_poked(inf_mass) == WSF_RANGE);
    CHECK(decode_poked(nan_throttle) == WSF_RANGE);
    CHECK(decode_poked(nan_bp_alt) == WSF_RANGE);
    CHECK(decode_poked(nan_rcs) == WSF_RANGE);
    CHECK(decode_poked(inf_ec) == WSF_RANGE);
    CHECK(decode_poked(bad_sas_mode) == WSF_RANGE);
    CHECK(decode_poked(nan_dead) == WSF_OK);   // an empty slot's leftovers are never used
}

// v4 added the goal list (one bit mask per body). It round-trips; a v3 file has none (all
// zero) but a flag it planted still counts as the flag goal; junk bits are masked off.
TEST(worldsave_goals_roundtrip_and_old_file_has_none) {
    static World w, got, old; static Craft bp, gbp, obp;
    char name[WSFMT_NAME_LEN];
    size_t n, on;
    unsigned char *buf, *ob;
    wsfix_fill_v3(&w, &bp);
    w.goals[BODY_EARTH] = 0x03;     // orbit + land
    w.goals[BODY_MOON] = 0x07;
    w.goals[BODY_SUN] = 0x01;
    n = wsfmt_encoded_size(&w, &bp);
    buf = (unsigned char *)malloc(n);
    CHECK(wsfmt_encode(&w, &bp, "G", buf, n) == n);
    memset(&got, 0xA5, sizeof got);
    CHECK(wsfmt_decode(buf, n, &got, &gbp, name) == WSF_OK);
    CHECK(got.goals[BODY_EARTH] == 0x03 && got.goals[BODY_MOON] == 0x07 && got.goals[BODY_SUN] == 0x01);
    CHECK(got.goals[BODY_MARS] == 0 && memcmp(&w, &got, sizeof w) == 0);
    free(buf);

    // the checked-in v3 file: goals stay empty, whatever the planted flags say
    ob = read_fixture("tests/fixtures/worldsave_v3.sav", &on);
    CHECK(ob != NULL);
    if (!ob) return;
    memset(&old, 0x5A, sizeof old);
    CHECK(wsfmt_decode(ob, on, &old, &obp, name) == WSF_OK);
    CHECK(old.goals[BODY_EARTH] == 0 && old.goals[BODY_MOON] == 0);
    if (old.nflags > 0) CHECK(goals_done(&old, old.flags[0].body, GOAL_FLAG));
    free(ob);
}

TEST(worldsave_goals_junk_bits_masked) {
    static World w, got; static Craft bp, gbp;
    char name[WSFMT_NAME_LEN];
    size_t n;
    unsigned char *buf;
    wsfix_fill_v3(&w, &bp);
    w.goals[BODY_SUN] = 0x07;       // land + flag can't happen at the Sun
    w.goals[BODY_EARTH] = 0xF9;     // has RETURN: never possible on Earth, which is home
    n = wsfmt_encoded_size(&w, &bp);
    buf = (unsigned char *)malloc(n);
    CHECK(wsfmt_encode(&w, &bp, "G", buf, n) == n);
    CHECK(wsfmt_decode(buf, n, &got, &gbp, name) == WSF_OK);
    CHECK(got.goals[BODY_SUN] == 0x01 && got.goals[BODY_EARTH] == (0xF9 & ~(1 << GOAL_RETURN)));
    free(buf);
}

// A version-1 world (raw structs, worldsave_v1.c) clears the old left-right stack flips in wsio_upgrade, like the
// field-by-field path does in io_part: a stack part loses it, a side part keeps it (it is the side it sits on), and
// the flying half of a pre-v4 fairing (PS_HALF, still its base def then) keeps it too. Version 10 data is left alone.
TEST(worldsave_v1_upgrade_clears_stack_flips_keeps_side_and_halves) {
    static World w; static Craft bp;
    int vers[2] = { 1, 10 };   // 2..9 are cleared on read (io_part), not here
    for (int v = 0; v < 2; v++) {
        memset(&w, 0, sizeof w);
        memset(&bp, 0, sizeof bp);
        for (int k = 0; k < 2; k++) {
            Craft *c = k ? &bp : &w.crafts[0];
            c->nparts = 3;
            c->parts[0].def = P_TANK_2x4;  c->parts[0].flip = 1;                       // stack part
            c->parts[1].def = P_TANK_2x4;  c->parts[1].flip = 1; c->parts[1].state = PS_HALF;   // flying half: keeps it
            c->parts[2].def = P_FIN;       c->parts[2].flip = 1;                       // side part: the side it sits on
        }
        wsio_upgrade(&bp, &w, vers[v]);
        for (int k = 0; k < 2; k++) {
            Craft *c = k ? &bp : &w.crafts[0];
            int old = vers[v] < 10;
            CHECK_MSG(c->parts[0].flip == (old ? 0 : 1), "ver %d: stack flip %d", vers[v], c->parts[0].flip);
            CHECK_MSG(c->parts[1].flip == 1, "ver %d: PS_HALF flip %d", vers[v], c->parts[1].flip);
            CHECK_MSG(c->parts[2].flip == 1, "ver %d: side flip %d", vers[v], c->parts[2].flip);
        }
    }
}
