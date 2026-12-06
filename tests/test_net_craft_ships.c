// test_net_craft_ships.c - net_craft.h: the end of the bytes (what the ship has done, the ships docked on it):
// the biggest craft fits a message, junk is refused, bytes from before they existed are still read.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "test_net_craft_util.h"
#include "sim/bodies.h"
#include "sim/dock.h"
#include "sim/dock_ships.h"
#include "net/net_sync_int.h"

static World w;
static uint8_t buf[MSG_CAP * 2];

// 120 parts of 13 ships, every optional number there.
static Craft *biggest(void) {
    static Craft bp;
    Craft *c;
    int ia, i, k;
    big(&bp, CRAFT_MAX_PARTS);
    ia = tf_spawn(&w, &bp);
    tf_place(&w, ia, BODY_EARTH, 0.3, 300000.0, 0, 0.0, 7000.0);
    c = &w.crafts[ia];
    strcpy(c->name, "FIFTEEN LETTERS");
    c->been = (1u << BODY_COUNT) - 1;
    c->rec = rec_like(4, BODY_MARS);
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        p->owner = 4;
        p->ship = (uint8_t)(i % (CRAFT_SHIPS + 1));
        p->fuel = p->anim = p->aux = p->attOff = p->sizeW = p->sizeH = p->heatFlux = 0.5f;
        p->emptyFrac = 0.5f;
    }
    for (k = 0; k < CRAFT_SHIPS; k++) {
        strcpy(c->ships[k].name, "FOURTEEN NAME1");
        c->ships[k].name[14] = (char)('A' + k);
        c->ships[k].been = 1u << k;
        c->ships[k].rec = rec_like(1 + k % 4, k - 1);
    }
    craft_recompute(c);
    return c;
}

TEST(net_ships_biggest_fits_a_message) {
    static Craft got;
    Craft *c = biggest();
    size_t n = 0;
    int i, bad = 0;
    CHECK(c->nparts == CRAFT_MAX_PARTS);
    CHECK(bytes_of(c, 0.0, buf, &n) == 0);
    printf("    biggest craft: %u bytes\n", (unsigned)n);
    CHECK_MSG(n > 7000 && n + 8 <= NET_MSG_MAX, "%u bytes", (unsigned)n);
    CHECK(n + 8 <= sizeof ((NetSync *)0)->buf);   // uid and version go in front
    CHECK(read_back(buf, n, &got, NULL) == 0);
    CHECK(got.been == c->been && same_rec(&got.rec, &c->rec));
    for (i = 0; i < CRAFT_SHIPS; i++)
        bad += strcmp(got.ships[i].name, c->ships[i].name) != 0 || got.ships[i].been != c->ships[i].been || !same_rec(&got.ships[i].rec, &c->ships[i].rec);
    for (i = 0; i < c->nparts; i++) bad += got.parts[i].ship != c->parts[i].ship || got.parts[i].owner != 4;
    CHECK_MSG(bad == 0, "%d differ", bad);
}

// A craft with nothing docked: 4 + 51 bytes of its own and one for "no ships" at the end.
TEST(net_ships_refuses_junk) {
    static Craft bp, got;
    static const struct { int from, len, val; const char *what; } bad[] = {
        { 3, 1, 0xFF, "been: a body that does not exist" }, { 4, 1, 4, "flags" }, { 5, 1, BODY_COUNT, "launch body" },
        { 6, 1, NET_PLAYERS + 1, "whose" }, { 7, 8, 0xFF, "NaN angle" }, { 15, 8, 0xFF, "NaN time" }, { 23, 8, 0xFF, "NaN height" },
        { 31, 8, 0xFF, "NaN speed" }, { 39, 8, 0xFF, "NaN longest" }, { 47, 8, 0xFF, "NaN landing" },
        { 23, 8, 0x7E, "huge height" }, { 47, 8, 0x7E, "huge landing" }, { 55, 1, 1, "a ship that is not there" }, { 55, 1, CRAFT_SHIPS + 1, "too many ships" } };
    size_t n = 0, e, k;
    Craft *c;
    int ia, i, j;
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_POD1);
    ia = tf_spawn(&w, &bp);
    tf_place(&w, ia, BODY_EARTH, 0.3, 300000.0, 0, 0.0, 7000.0);
    c = &w.crafts[ia];
    CHECK(bytes_of(c, 0.0, buf, &n) == 0 && read_back(buf, n, &got, NULL) == 0);
    e = n - 57;   // the records, the ship count and the one part's paint byte
    for (i = 0; i < (int)(sizeof bad / sizeof bad[0]); i++) {
        uint8_t keep[8];
        memcpy(keep, buf + e + bad[i].from, 8);
        for (j = 0; j < bad[i].len; j++) buf[e + (size_t)bad[i].from + (size_t)j] = (uint8_t)bad[i].val;
        CHECK_MSG(read_back(buf, n, &got, NULL) == -1, "took %s", bad[i].what);
        memcpy(buf + e + bad[i].from, keep, (size_t)bad[i].len);
    }
    buf[e + 5] = 255;
    CHECK(read_back(buf, n, &got, NULL) == 0 && got.rec.body == -1);   // not known where from: fine
    for (k = e; k < n; k++) CHECK(read_back(buf, k, &got, NULL) == -1);
    c->parts[0].owner = NET_PLAYERS + 1;
    CHECK(bytes_of(c, 0.0, buf, &n) == 0 && read_back(buf, n, &got, NULL) == -1);
    // a part of a ship that was not sent
    c = biggest();
    CHECK(bytes_of(c, 0.0, buf, &n) == 0 && read_back(buf, n, &got, NULL) == 0);
    buf[n - 1 - (size_t)c->nparts] = CRAFT_SHIPS + 1;   // the last Part.ship; the paint bytes follow
    CHECK(read_back(buf, n, &got, NULL) == -1);
    c->ships[3].rec.topAlt = NAN;
    CHECK(bytes_of(c, 0.0, buf, &n) == 0 && read_back(buf, n, &got, NULL) == -1);
}

// Written by the build before (two pods docked, parts of players 1 and 2): a server's world still holds such crafts.
TEST(net_ships_old_bytes_still_read) {
    static Craft got;
    size_t n, i;
    int k, own = 0;
    FILE *f = fopen("tests/fixtures/net_craft_fmt1.bin", "rb");
    CHECK(f != NULL);
    if (!f) return;
    n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    CHECK(n == 300 && buf[0] == 1);
    CHECK(read_back(buf, n, &got, NULL) == 0);
    CHECK(strcmp(got.name, "ALPHA") == 0 && dock_pairs(&got) == 1 && got.been == 0 && !got.rec.flown && dock_ships_used(&got) == 0);
    for (k = 0; k < got.nparts; k++) own += got.parts[k].owner == (k < 4 ? 1 : 2);
    CHECK(own == got.nparts && own > 4);
    for (i = 0; i < n; i++) CHECK(read_back(buf, i, &got, NULL) == -1);
    buf[0] = 3;
    CHECK(read_back(buf, n, &got, NULL) == -1);
    buf[0] = 0;
    CHECK(read_back(buf, n, &got, NULL) == -1);
}
