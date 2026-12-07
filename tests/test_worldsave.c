// test_worldsave.c - save format: round trip and every refusal path.
// The format code is pure; include it directly (tools/test.sh only compiles
// source/core, source/sim and tests).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "../source/game/worldsave_fmt.c"
#include "../source/game/worldsave_io.c"
#include "../source/game/worldsave_v1.c"
#include "../source/sim/blueprint.h"

static void make(World *w, Craft *bp) {
    blueprint_clear(bp);
    int pod = blueprint_place_root(bp, P_POD1);
    blueprint_attach(bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(bp);
    world_init(w);
    Craft c;
    blueprint_spawn(bp, &c, w->time, w->nextUid++, 0);
    snprintf(c.name, sizeof c.name, "Falcon");
    world_set_active(w, world_add_craft(w, &c));
    w->time = 3725.0;
}

static unsigned char *image(size_t *n) {
    static World w; static Craft bp;
    make(&w, &bp);
    *n = wsfmt_encoded_size(&w, &bp);
    unsigned char *buf = (unsigned char *)malloc(*n);
    CHECK(wsfmt_encode(&w, &bp, "MY ROCKET", buf, *n) == *n);
    return buf;
}

TEST(worldsave_roundtrip) {
    World w, w2; Craft bp, bp2; char name[WSFMT_NAME_LEN];
    make(&w, &bp);
    size_t n = wsfmt_encoded_size(&w, &bp);
    unsigned char *buf = (unsigned char *)malloc(n);
    CHECK(wsfmt_encode(&w, &bp, "MY ROCKET", buf, n) == n);
    memset(&w2, 0x55, sizeof w2);
    CHECK(wsfmt_decode(buf, n, &w2, &bp2, name) == WSF_OK);
    CHECK(w2.active == w.active && w2.nextUid == w.nextUid);
    CHECK_NEAR(w2.time, 3725.0, 0.0);
    CHECK(w2.crafts[w.active].nparts == w.crafts[w.active].nparts);
    CHECK_NEAR(w2.crafts[w.active].pos.y, w.crafts[w.active].pos.y, 0.0);
    CHECK(bp2.nparts == bp.nparts && strcmp(name, "MY ROCKET") == 0);
    char d[WSFMT_DESC_LEN];
    CHECK(wsfmt_peek(buf, n, d, sizeof d) == WSF_OK);
    printf("  desc: %s\n", d);
    CHECK(strncmp(d, "FALCON - EARTH LANDED - T+01:02:05", 34) == 0 ||
          strncmp(d, "FALCON - EARTH FLIGHT - T+01:02:05", 34) == 0);
    free(buf);
}

TEST(worldsave_refuses_bad_files) {
    size_t n; World w; Craft bp; char name[WSFMT_NAME_LEN];
    unsigned char *buf = image(&n);
    unsigned char *c = (unsigned char *)malloc(n);
    memcpy(c, buf, n); c[0] = 'X';
    CHECK(wsfmt_decode(c, n, &w, &bp, name) == WSF_MAGIC);
    memcpy(c, buf, n); c[4] = WSFMT_VERSION + 1;   // a newer game's save
    CHECK(wsfmt_decode(c, n, &w, &bp, name) == WSF_VERSION);
    memcpy(c, buf, n); c[4] = 1;      // claims the raw v1 layout: struct sizes do not match
    CHECK(wsfmt_decode(c, n, &w, &bp, name) == WSF_SIZES);
    memcpy(c, buf, n); c[20] ^= 1;    // payload length word differs from the file
    CHECK(wsfmt_decode(c, n, &w, &bp, name) == WSF_SHORT);
    memcpy(c, buf, n); c[n - 5] ^= 0xFF;   // payload bit flip
    CHECK(wsfmt_decode(c, n, &w, &bp, name) == WSF_CRC);
    CHECK(wsfmt_decode(buf, n - 1, &w, &bp, name) == WSF_SHORT);
    CHECK(wsfmt_decode(buf, n / 2, &w, &bp, name) == WSF_SHORT);
    CHECK(wsfmt_decode(buf, 10, &w, &bp, name) == WSF_SHORT);
    CHECK(wsfmt_decode(buf, 0, &w, &bp, name) != WSF_OK);
    CHECK(wsfmt_decode(buf, n + 3, &w, &bp, name) == WSF_SHORT);
    CHECK(wsfmt_decode("hello world, not a save file at all, really", 44, &w, &bp, name) == WSF_MAGIC);
    char d[WSFMT_DESC_LEN];
    CHECK(wsfmt_peek(buf, n / 2, d, sizeof d) == WSF_SHORT);
    free(c); free(buf);
}

TEST(worldsave_refuses_out_of_range_with_valid_crc) {
    size_t n; World w; Craft bp; char name[WSFMT_NAME_LEN];
    World src; Craft sbp;
    make(&src, &sbp);
    src.active = 99;    // impossible index, but the file is internally consistent
    unsigned char *buf = (unsigned char *)malloc(n = wsfmt_encoded_size(&src, &sbp));
    CHECK(wsfmt_encode(&src, &sbp, "X", buf, n) == n);
    memset(&w, 0x7, sizeof w);
    CHECK(wsfmt_decode(buf, n, &w, &bp, name) == WSF_RANGE);
    CHECK(((unsigned char *)&w)[0] == 7);    // output untouched on refusal
    free(buf);
}

TEST(worldsave_peek_checks_checksum_and_version) {
    size_t n; char d[WSFMT_DESC_LEN];
    unsigned char *buf = image(&n);
    CHECK(wsfmt_peek(buf, n, d, sizeof d) == WSF_OK);
    buf[n - 5] ^= 0xFF;                       // corrupt the payload only
    CHECK(wsfmt_peek(buf, n, d, sizeof d) == WSF_CRC);   // listed as damaged, not as a fine save
    buf[n - 5] ^= 0xFF;
    buf[4] = (unsigned char)(WSFMT_VERSION + 1);   // other version: distinct from damage
    CHECK(wsfmt_peek(buf, n, d, sizeof d) == WSF_VERSION);
    buf[5] = 1; buf[6] = 2; buf[7] = 3;       // junk version word: damage, not "old version"
    CHECK(wsfmt_peek(buf, n, d, sizeof d) == WSF_MAGIC);
    buf[5] = buf[6] = buf[7] = 0;
    buf[4] = 1;                               // v1 header, but not the v1 struct sizes
    CHECK(wsfmt_peek(buf, n, d, sizeof d) == WSF_SIZES);
    free(buf);
}

TEST(worldsave_display_name) {
    char o[17];
    wsfmt_display_name(o, sizeof o, "MY_ROCKET_2", "CRAFT");
    CHECK(strcmp(o, "MY ROCKET 2") == 0);
    wsfmt_display_name(o, sizeof o, "", "CRAFT");
    CHECK(strcmp(o, "CRAFT") == 0);
    wsfmt_display_name(o, 5, "ABCDEFGH", NULL);
    CHECK(strcmp(o, "ABCD") == 0);
}
