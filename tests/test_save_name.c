// test_save_name.c - the saves list name and little picture (NEW-13, NEW-14): save format v8
// (World.saveName), version-7 files from 0.2.0 (tests/fixtures/worldsave_v7.sav, written by the
// version-7 writer) and older ones still load and can be renamed, and which craft the picture shows.
// The format .c files are compiled in test_worldsave.c.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "../source/game/savename.c"
#include "../source/game/savethumb.c"
#include "sim/starters.h"

static unsigned char *fixture(const char *path, size_t *n) {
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

TEST(save_name_v7_file_loads_with_no_name) {
    static World w;
    static Craft bp;
    char bpName[WSFMT_NAME_LEN], desc[WSFMT_DESC_LEN];
    size_t n;
    unsigned char *buf = fixture("tests/fixtures/worldsave_v7.sav", &n);
    CHECK(buf != NULL && buf[4] == 7);
    if (!buf) return;
    memset(&w, 0xA5, sizeof w);
    CHECK(wsfmt_peek(buf, n, desc, (int)sizeof desc) == WSF_OK);
    int ok = wsfmt_decode(buf, n, &w, &bp, bpName) == WSF_OK;
    CHECK(ok);
    if (!ok) { free(buf); return; }   // nothing below is safe to read
    CHECK(w.saveName[0] == 0);
    CHECK_NEAR(w.time, 5025.0, 0.0);
    CHECK(w.crafts[w.active].alive && w.crafts[w.active].nparts == 15 && w.crafts[w.active].soi == BODY_EARTH);
    CHECK(w.nflags == 1 && strcmp(w.flags[0].label, "OLD FLAG") == 0);
    CHECK(w.goals[BODY_EARTH] == 1 && w.goals[BODY_MOON] == 6);
    CHECK(strcmp(bpName, "ORBITER") == 0 && bp.nparts == 15);
    free(buf);
}

TEST(save_name_v8_roundtrip) {
    static World w, got;
    static Craft bp, gbp;
    size_t n, n7;
    unsigned char *buf, *old = fixture("tests/fixtures/worldsave_v7.sav", &n7);
    CHECK(old && wsfmt_decode(old, n7, &w, &bp, NULL) == WSF_OK);
    if (!old) return;
    n7 = wsfmt_encoded_size(&w, &bp);   // as v8, still without a name
    snprintf(w.saveName, sizeof w.saveName, "ABCDEFGHIJKLMNOPQRST");   // all 20
    n = wsfmt_encoded_size(&w, &bp);
    buf = (unsigned char *)malloc(n);
    CHECK(n == n7 + 20);   // the name costs its characters only (its length byte is always there)
    CHECK(wsfmt_encode(&w, &bp, "X", buf, n) == n && buf[4] == WSFMT_VERSION && WSFMT_VERSION >= 8);
    memset(&got, 0xA5, sizeof got);
    CHECK(wsfmt_decode(buf, n, &got, &gbp, NULL) == WSF_OK);
    CHECK(strcmp(got.saveName, "ABCDEFGHIJKLMNOPQRST") == 0);
    free(buf);
    free(old);
}

static void clean(const char *in, const char *want) {
    char s[64];
    snprintf(s, sizeof s, "%s", in);
    int n = savename_clean(s, sizeof s);
    CHECK_MSG(strcmp(s, want) == 0 && n == (int)strlen(want), "clean '%s' gave '%s', want '%s'", in, s, want);
}

TEST(save_name_is_cleaned) {
    clean("moon trip", "MOON TRIP");
    clean("  Moon trip  ", "MOON TRIP");
    clean("caf\xc3\xa9\n2", "CAF2");
    clean("abcdefghijklmnopqrstuvwxyz", "ABCDEFGHIJKLMNOPQRST");
    clean("abcdefghijklmnopqrs tuv", "ABCDEFGHIJKLMNOPQRS");   // no space left at the cut
    clean("    ", "");
    clean("", "");
}

// Renaming rewrites the whole file: everything but the name must come back as before, for
// the 0.2.0 version and every older one (their upgrades must not run twice).
TEST(save_name_rename_keeps_the_flight) {
    static const char *const files[] = {
        "tests/fixtures/worldsave_v1.sav", "tests/fixtures/worldsave_v2.sav",
        "tests/fixtures/worldsave_v3.sav", "tests/fixtures/worldsave_v4.sav",
        "tests/fixtures/goal_worldsave_v6.sav", "tests/fixtures/worldsave_v7.sav" };
    static World a, b;
    static Craft abp, bbp;
    for (unsigned k = 0; k < sizeof files / sizeof files[0]; k++) {
        char an[WSFMT_NAME_LEN], bn[WSFMT_NAME_LEN];
        size_t n, nn = 0, nc = 0;
        unsigned char *old = fixture(files[k], &n), *named, *cleared;
        CHECK_MSG(old != NULL, "missing %s", files[k]);
        if (!old) continue;
        named = (unsigned char *)savename_rewrite(old, n, "moon trip", &nn);
        CHECK_MSG(named != NULL && named[4] == WSFMT_VERSION, "rename %s", files[k]);
        if (!named) { free(old); continue; }
        memset(&a, 0, sizeof a);
        memset(&b, 0, sizeof b);
        CHECK(wsfmt_decode(old, n, &a, &abp, an) == WSF_OK);
        CHECK(wsfmt_decode(named, nn, &b, &bbp, bn) == WSF_OK);
        CHECK_MSG(strcmp(b.saveName, "MOON TRIP") == 0, "%s name '%s'", files[k], b.saveName);
        memcpy(a.saveName, b.saveName, sizeof a.saveName);
        CHECK_MSG(memcmp(&a, &b, sizeof a) == 0, "%s: world changed by the rename", files[k]);
        CHECK_MSG(memcmp(&abp, &bbp, sizeof abp) == 0, "%s: design changed by the rename", files[k]);
        CHECK(strcmp(an, bn) == 0);
        cleared = (unsigned char *)savename_rewrite(named, nn, "", &nc);
        CHECK(cleared && wsfmt_decode(cleared, nc, &b, &bbp, NULL) == WSF_OK && b.saveName[0] == 0);
        free(cleared);
        free(named);
        free(old);
    }
    size_t nn = 0;
    CHECK(savename_rewrite("junk that is no save", 20, "X", &nn) == NULL);
}

static int add(World *w, int starter, CraftKind kind, int body, double x) {
    static Craft bp, c;
    starter_build(starter, &bp);
    blueprint_spawn(&bp, &c, 0.0, w->nextUid++, 0);
    c.kind = kind;
    c.soi = body;
    c.pos = v2d(x, 0.0);
    return world_add_craft(w, &c);
}

TEST(save_thumb_shows_the_rocket) {
    static World w;
    world_init(&w);
    int astro = add(&w, 0, CRAFT_ASTRONAUT, BODY_MOON, 0.0);
    int farMoon = add(&w, 0, CRAFT_ROCKET, BODY_MOON, 5000.0);
    int earth = add(&w, 1, CRAFT_ROCKET, BODY_EARTH, 1.0);
    int nearMoon = add(&w, 2, CRAFT_ROCKET, BODY_MOON, -40.0);
    int junk = add(&w, 2, CRAFT_DEBRIS, BODY_MOON, 2.0);
    w.active = earth;
    CHECK(savethumb_pick(&w) == earth);       // flying a rocket: that one
    w.active = astro;
    CHECK(savethumb_pick(&w) == nearMoon);    // walking: the nearest rocket here
    w.active = junk;
    CHECK(savethumb_pick(&w) == nearMoon);
    w.crafts[nearMoon].alive = 0;
    CHECK(savethumb_pick(&w) == farMoon);
    w.crafts[farMoon].alive = 0;
    CHECK(savethumb_pick(&w) == earth);       // none at this body: any rocket
    w.crafts[earth].alive = 0;
    w.active = astro;
    CHECK(savethumb_pick(&w) == astro);       // only the astronaut: draw him
    w.crafts[astro].alive = 0;
    CHECK(savethumb_pick(&w) == -1);
}

TEST(save_thumb_from_a_file) {
    static World w;
    static SaveThumb t;
    static Craft bp;
    size_t n, k;
    unsigned char *old = fixture("tests/fixtures/worldsave_v7.sav", &n), *buf;
    CHECK(old && savethumb_make(old, n, &t) == 1);
    CHECK(t.ok && t.body == BODY_EARTH && t.craft.nparts == 15 && t.name[0] == 0);
    // the box holds the whole rocket and it fills one side of it
    float s = savethumb_scale(&t, 22.0f, 27.0f);
    CHECK(s > 0.0f && t.w * s <= 22.01f && t.h * s <= 27.01f);
    CHECK(t.w * s >= 21.9f || t.h * s >= 26.9f);
    CHECK(t.h > t.w);   // an upright rocket

    // open canopy and wings are folded away; the picture's planet is where the player is
    CHECK(wsfmt_decode(old, n, &w, &bp, NULL) == WSF_OK);
    Craft *c = &w.crafts[w.active];
    c->soi = BODY_SATURN;
    int chute = -1;
    for (int i = 0; i < c->nparts; i++)
        if (g_parts[c->parts[i].def].kind == PK_CHUTE) chute = i;
    CHECK(chute >= 0);
    if (chute < 0) { free(old); return; }
    c->parts[chute].state |= PS_ACTIVE | PS_CHUTE_FULL;
    c->parts[chute].anim = 1.0f;
    c->parts[c->nparts - 1].state |= PS_DEPLOYED;
    snprintf(w.saveName, sizeof w.saveName, "RINGS");
    k = wsfmt_encoded_size(&w, &bp);
    buf = (unsigned char *)malloc(k);
    CHECK(wsfmt_encode(&w, &bp, "T", buf, k) == k);
    CHECK(savethumb_make(buf, k, &t) == 1);
    CHECK(t.body == BODY_SATURN && strcmp(t.name, "RINGS") == 0);
    CHECK((t.craft.parts[chute].state & (PS_ACTIVE | PS_CHUTE_FULL | PS_ARMED)) == 0);
    CHECK((t.craft.parts[t.craft.nparts - 1].state & PS_DEPLOYED) == 0);
    buf[k - 1] ^= 1;   // damaged: nothing to draw, and the old picture is not kept
    CHECK(savethumb_make(buf, k, &t) == 0 && !t.ok && t.name[0] == 0);
    free(buf);
    free(old);
}

// a tall thin rocket is widened to a visible picture, a stubby one keeps its shape
TEST(save_thumb_thin_rocket_is_widened) {
    static SaveThumb t;
    for (int h = 5; h <= 200; h += 5) {
        t.w = 1.25f;
        t.h = (float)h;
        float s = savethumb_scale(&t, 22.0f, 27.0f), k = savethumb_stretch(&t, s);
        float px = t.w * s * k;
        CHECK_MSG(k >= 1.0f && px >= 5.99f && px <= 22.01f, "height %d: picture %.2f px wide, stretch %.2f", h,
                  (double)px, (double)k);
    }
    t.w = 8.0f;
    t.h = 10.0f;
    CHECK(savethumb_stretch(&t, savethumb_scale(&t, 22.0f, 27.0f)) == 1.0f);
}
