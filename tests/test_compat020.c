// test_compat020.c - SD card files written by the published 0.2.0 sources load in this version.
// tests/data/compat020/: the files, and *.txt / *.expect = what 0.2.0 itself read back from them
// (made by build/compat020/gen.c): world = a craft mid-ascent is active; runway / legs = the same
// flight saved while a landed craft is the one flown. worldsave_load_buf, g_game and the save stubs come from
// test_worldsave_slots.c.
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "compat020_dump.h"
#include "test_flight_util.h"
#include "core/settings_text.h"
#include "core/snd_logic.h"
#include "sim/blueprint.h"
#include "net/ngcfg.h"
#include "sim/flightlog.h"
#include "../source/game/game.h"
#include "../source/game/worldsave.h"
#include "../source/game/worldsave_fmt.h"

#define DIR_ "tests/data/compat020/"
#define TEXT_CAP 200000

// The file with a 0 after it (static buffers: slot 0 = file, slot 1 = expected text).
static char *slurp(int slot, const char *name, size_t *len) {
    static char buf[2][TEXT_CAP];
    char path[128];
    snprintf(path, sizeof path, DIR_ "%s", name);
    FILE *f = fopen(path, "rb");
    size_t n = f ? fread(buf[slot], 1, TEXT_CAP - 1, f) : 0;
    if (f) fclose(f);
    CHECK_MSG(n > 0, "cannot read %s", path);
    buf[slot][n] = 0;
    if (len) *len = n;
    return buf[slot];
}

static const char *next_line(const char *p, char *line, size_t cap) {
    size_t n = strcspn(p, "\r\n");
    snprintf(line, cap, "%.*s", (int)(n < cap - 1 ? n : cap - 1), p);
    p += n;
    while (*p == '\r' || *p == '\n') p++;
    return p;
}

// Line by line; `skip` says which lines are changed on purpose (checked elsewhere).
static void same_text(const char *what, const char *want, const char *got, int (*skip)(const char *)) {
    char a[400], b[400];
    int bad = 0, lines = 0;
    while (*want || *got) {
        want = next_line(want, a, sizeof a);
        got = next_line(got, b, sizeof b);
        lines++;
        if (strcmp(a, b) && !(skip && skip(a)) && ++bad <= 12)
            printf("  %s differs\n    0.2.0: %s\n    new:   %s\n", what, a, b);
    }
    CHECK_MSG(bad == 0, "%s: %d of %d lines differ", what, bad, lines);
}

static char s_dump[TEXT_CAP];

static int load_world(const char *stem) {
    char file[64];
    size_t n;
    snprintf(file, sizeof file, "%s.sav", stem);
    const char *d = slurp(0, file, &n);
    memset(&g_game, 0, sizeof g_game);
    int r = worldsave_load_buf(0, d, n);
    CHECK(r == 0);
    return r == 0;
}

// Changed on purpose when an older flight loads: the runway beside the pad moved the ground
// under STUMP WEST (c1, runway.c), the longer legs lift standing hoppers (c4, c5, legs_unbury)
// and every craft with legs gets a larger halfExtent (c4, c5, c6). compat020_world_moves bounds these.
static int moved_on_purpose(const char *line) {
    static const char *const k[] = { "c1 pos ", "c1 parkRel ", "c4 pos ", "c4 parkRel ", "c4 ext ",
                                     "c5 pos ", "c5 parkRel ", "c5 ext ", "c6 ext " };
    for (unsigned i = 0; i < sizeof k / sizeof k[0]; i++)
        if (!strncmp(line, k[i], strlen(k[i]))) return 1;
    return 0;
}

// The value pair of the line "<tag> <key> x y" in a 0.2.0 dump.
static Vec2d want_pair(const char *text, int craft, const char *key) {
    char find[32], line[400];
    int n = snprintf(find, sizeof find, "c%d %s ", craft, key);
    Vec2d v = v2d(0.0, 0.0);
    while (*text) {
        text = next_line(text, line, sizeof line);
        if (!strncmp(line, find, (size_t)n)) { CHECK(sscanf(line + n, "%lf %lf", &v.x, &v.y) == 2); return v; }
    }
    CHECK_MSG(0, "no line '%s'", find);
    return v;
}

// A landed craft: where it is against its body, now and as 0.2.0 had it.
static void check_moves(const char *stem) {
    char file[64], line[128], name[32];
    snprintf(file, sizeof file, "%s.txt", stem);
    const char *txt = slurp(0, file, NULL);
    static char values[TEXT_CAP];
    snprintf(values, sizeof values, "%s", txt);
    snprintf(file, sizeof file, "%s.clear", stem);
    const char *p = slurp(1, file, NULL);
    static char clears[2048];
    snprintf(clears, sizeof clears, "%s", p);
    p = clears;
    if (!load_world(stem)) return;
    const World *w = &g_game.world;
    int i, parked, seen = 0;
    double clear;
    while (*p) {
        p = next_line(p, line, sizeof line);
        if (sscanf(line, "%d %lf %d [%31[^]]]", &i, &clear, &parked, name) != 4) continue;
        const Craft *c = &w->crafts[i];
        if (c->onRails || clear > 100.0) continue;   // the flying ones: same_text compares them exactly
        seen++;
        CHECK(c->alive && c->parked == parked && !strcmp(c->name, name));
        Vec2d was = parked ? want_pair(values, i, "parkRel")
                           : v2d_sub(want_pair(values, i, "pos"), body_pos(c->soi, w->time));
        Vec2d now = parked ? c->parkRel : v2d_sub(c->pos, body_pos(c->soi, w->time));
        double up = v2d_len(now) - v2d_len(was);
        double side = fabs(v2d_cross(was, now)) / v2d_len(was);
        double clearNow = c020_clear(w, c);
        printf("  %s: %-13s up %+.3f m, sideways %.4f m, over ground %.3f -> %.3f m\n", stem, c->name, up,
               side, clear, clearNow);
        CHECK_MSG(side < 0.02, "%s moved sideways %.3f m", c->name, side);
        if (i == 4 || i == 5) {   // hoppers on deployed legs: lifted by about the extra reach, never lowered
            CHECK_MSG(up > 0.3 && up < 1.2, "%s lifted %.3f m", c->name, up);
            CHECK_NEAR(clearNow - clear, up, 0.02);
        } else {                  // everything else keeps its height over the ground
            CHECK_MSG(fabs(clearNow - clear) < 0.02, "%s: %.3f m over the ground, was %.3f", c->name, clearNow, clear);
            if (i != 1) CHECK_NEAR(up, 0.0, 0.001);
        }
    }
    CHECK(seen == 8);
}

static void check_values(const char *stem) {
    char file[64], desc[WSFMT_DESC_LEN], want[200], got[200], name[WSFMT_NAME_LEN];
    size_t n;
    if (!load_world(stem)) return;
    C020Out o = { s_dump, 0, sizeof s_dump };
    c020_world(&o, &g_game.world, &g_game.launched);
    CHECK(o.n < o.cap);
    snprintf(file, sizeof file, "%s.txt", stem);
    same_text(stem, slurp(1, file, NULL), s_dump, moved_on_purpose);
    // the saves list and the stored names
    snprintf(file, sizeof file, "%s.sav", stem);
    const char *d = slurp(0, file, &n);
    CHECK(d[4] == 7);
    CHECK(worldsave_info_buf(0, d, n, true, desc, sizeof desc) == 0);
    static World w;
    static Craft bp;
    memset(&w, 0xA5, sizeof w);
    memset(&bp, 0xA5, sizeof bp);
    CHECK(wsfmt_decode(d, n, &w, &bp, name) == WSF_OK);
    snprintf(want, sizeof want, "name %s\ndesc %s\n", name, desc);
    snprintf(file, sizeof file, "%s.head", stem);
    snprintf(got, sizeof got, "%s", slurp(1, file, NULL));
    same_text("head", got, want, NULL);
    // what 0.2.0 did not have: the defaults, over memory that was full of junk
    CHECK(w.pad == 0 && w.saveName[0] == 0);
    for (int i = C020_BODIES; i < BODY_COUNT; i++) CHECK(w.goals[i] == 0);
    for (int i = 0; i < w.nflags; i++) CHECK(w.flags[i].noGoal == 0);
    int paint = 0, fields = 0;
    for (int i = -1; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = i < 0 ? &bp : &w.crafts[i];
        if (i >= 0 && !c->alive) continue;
        if (i >= 0) fields += c->teleported != 0 || c->driveM != 0.0f || c->driveBody != 0;
        for (int k = 0; k < c->nparts; k++) paint += c->parts[k].paint != 0;
    }
    CHECK(paint == 0 && fields == 0);
}

TEST(compat020_world_values) {
    int pads = terrain_pads();
    check_values("world");
    check_values("runway");
    check_values("legs");
    CHECK(terrain_pads() == 1);   // an old flight gets the old single pad
    terrain_set_pads(pads);
}

TEST(compat020_world_moves) {
    int pads = terrain_pads();
    check_moves("world");
    check_moves("runway");
    check_moves("legs");
    terrain_set_pads(pads);
}

// The player goes on flying: every craft survives and the landed ones stay where they stand.
TEST(compat020_world_flies_on) {
    static World w;
    static const char *const stem[] = { "world", "runway", "legs" };
    int pads = terrain_pads();
    for (int s = 0; s < 3; s++) {
        if (!load_world(stem[s])) continue;
        for (int i = 0; i < 10; i++) {
            w = g_game.world;
            if (!w.crafts[i].alive) { CHECK_MSG(0, "no craft %d", i); continue; }
            w.warpIndex = 0;
            world_set_active(&w, i);
            const Craft *c = &w.crafts[i], *was = &g_game.world.crafts[i];
            int landed = was->grounded;
            Vec2d r0 = was->parked ? was->parkRel : v2d_sub(was->pos, body_pos(was->soi, g_game.world.time));
            tf_run(&w, 5.0);
            CHECK_MSG(c->alive && c->nparts == was->nparts && !c->destroyedFlag, "%s %s broke", stem[s], was->name);
            if (!landed) continue;
            Vec2d r1 = v2d_sub(c->pos, body_pos(c->soi, w.time));
            double moved = v2d_len(v2d_sub(r1, r0));
            CHECK_MSG(moved < 0.6, "%s %s moved %.3f m in 5 s", stem[s], was->name, moved);
            if (moved > 0.1) printf("  %s: %s settles %.3f m\n", stem[s], was->name, moved);
        }
        // saving it again (as version 8) and loading that changes nothing
        size_t n = wsfmt_encoded_size(&g_game.world, &g_game.launched);
        unsigned char *buf = (unsigned char *)malloc(n);
        static World again;
        static Craft bp;
        static char first[TEXT_CAP];
        C020Out a = { first, 0, sizeof first }, b = { s_dump, 0, sizeof s_dump };
        c020_world(&a, &g_game.world, &g_game.launched);
        CHECK(wsfmt_encode(&g_game.world, &g_game.launched, "X", buf, n) == n && buf[4] == WSFMT_VERSION);
        CHECK(wsfmt_decode(buf, n, &again, &bp, NULL) == WSF_OK && again.pad == 0);
        c020_world(&b, &again, &bp);
        same_text("resave", first, s_dump, NULL);
        free(buf);
    }
    terrain_set_pads(pads);
}

static void check_design(const char *file, int launch) {
    static Craft d, flown;
    static World w;
    char path[128], expect[64];
    snprintf(path, sizeof path, DIR_ "%s", file);
    CHECK(blueprint_load(&d, path) == 0);
    C020Out o = { s_dump, 0, sizeof s_dump };
    c020_craft(&o, "d", &d);
    snprintf(expect, sizeof expect, "%s.expect", file);
    same_text(file, slurp(1, expect, NULL), s_dump, NULL);
    for (int i = 0; i < d.nparts; i++) CHECK(d.parts[i].paint == 0);
    if (!launch) return;
    char msg[96] = "";
    CHECK_MSG(blueprint_validate(&d, msg, sizeof msg), "%s cannot launch: %s", file, msg);
    int pads = terrain_pads();
    terrain_set_pads(TERRAIN_MAX_PADS);   // as game_launch does now
    for (int pad = 0; pad < TERRAIN_MAX_PADS; pad++) {
        world_init(&w);
        blueprint_spawn(&d, &flown, 0.0, 1, pad);
        w.active = world_add_craft(&w, &flown);
        tf_run(&w, 3.0);
        CHECK_MSG(w.crafts[w.active].alive && w.crafts[w.active].nparts == d.nparts, "%s broke on pad %d", file, pad);
    }
    terrain_set_pads(pads);
}

TEST(compat020_designs) {
    check_design("slot1.txt", 1);
    check_design("slot2.txt", 0);   // two pieces: not meant to launch
    check_design("autosave.txt", 1);
}

static void check_settings(const char *file, const int v[7]) {
    Settings s, back;
    memset(&s, 0, sizeof s);   // game_init: zeros, then the default volumes, then the file
    s.soundVol = SND_VOL_SOUND;
    s.musicVol = SND_VOL_MUSIC;
    settings_parse(slurp(0, file, NULL), &s);
    const int got[7] = { s.showFps, s.fpsMode, s.invertRotate, s.debugMenu, s.soundVol, s.musicVol, s.noShake };
    for (int i = 0; i < 7; i++) CHECK_MSG(got[i] == v[i], "%s value %d: %d, saved %d", file, i, got[i], v[i]);
    CHECK(s.leftHand == 0 && s.bigText == 0 && s.dimPanels == 0);
    char text[256];
    CHECK(settings_format(&s, text, sizeof text) > 0);
    memset(&back, 0, sizeof back);
    settings_parse(text, &back);
    CHECK(memcmp(&back, &s, sizeof s) == 0);
}

TEST(compat020_settings) {
    static const int a[7] = { 1, 30, 0, 1, 3, 9, 0 }, b[7] = { 0, 60, 1, 0, 0, 10, 1 };
    check_settings("settings_a.txt", a);
    check_settings("settings_b.txt", b);
}

TEST(compat020_flight_log) {
    static FlightLog L;
    static char out[FLOG_TEXT_MAX];
    size_t n;
    const char *d = slurp(0, "flightlog.txt", &n);
    CHECK(flog_read(&L, d, n) == 3 && L.n == 3);
    CHECK(!strcmp(L.row[0].name, "MOON HOPPER") && !strcmp(L.row[1].name, "STUMP") &&
          !strcmp(L.row[2].name, "ORBITER ONE"));
    CHECK_NEAR(L.row[2].v[FLOG_ALT], 91234.5, 0.001);
    CHECK_NEAR(L.row[2].v[FLOG_SPEED], 2456.125, 0.001);
    CHECK_NEAR(L.row[2].v[FLOG_TIME], 3730.5, 0.001);
    CHECK_NEAR(L.row[2].v[FLOG_LAND], 812.0, 0.001);
    CHECK_NEAR(L.best[FLOG_ALT].v[FLOG_ALT], 400000.0, 0.001);
    CHECK(!strcmp(L.best[FLOG_ALT].name, "MOON HOPPER") && !strcmp(L.best[FLOG_SPEED].name, "ORBITER ONE"));
    CHECK(flog_write(&L, out, sizeof out) == n && !memcmp(out, d, n));
}

TEST(compat020_saved_servers) {
    static NgCfg c;
    static char out[NGCFG_TEXT_MAX];
    size_t n;
    const char *d = slurp(0, "net.cfg", &n);
    CHECK(ngcfg_parse(&c, d, n) == 0);
    CHECK(!strcmp(c.name, "PILOT_7") && c.clientId == 0x1a2b3c4du && c.nsrv == 3 && c.pick == 1);
    CHECK(!strcmp(c.addr, "second.example") && !strcmp(c.code, ""));
    CHECK(!strcmp(c.srv[0].addr, "first.example:1111") && !strcmp(c.srv[0].code, "AAA1"));
    CHECK(!strcmp(c.srv[2].addr, "third.example:3333") && !strcmp(c.srv[2].code, "CCC3"));
    CHECK(ngcfg_write(&c, out, sizeof out) == n && !memcmp(out, d, n));
    CHECK(ngcfg_bake(&c, "new-baked.example:25580", "NEWCODE") == 1);   // a build with another built-in server
    CHECK(c.nsrv == 4 && !strcmp(c.srv[1].addr, "first.example:1111") && !strcmp(c.srv[3].code, "CCC3"));
}

TEST(compat020_tables_keep_their_numbers) {
    const char *p = slurp(0, "tables.txt", NULL);
    char line[128], name[64];
    int i, parts = 0, bodies = 0;
    while (*p) {
        p = next_line(p, line, sizeof line);
        if (sscanf(line, "part %d %63s", &i, name) == 2) {
            parts++;
            CHECK_MSG(i < P_COUNT && !strcmp(g_parts[i].sprite, name), "part %d was %s", i, name);
        } else if (sscanf(line, "body %d %63[^\n]", &i, name) == 2) {
            bodies++;
            CHECK_MSG(i < BODY_COUNT && !strcmp(g_bodies[i].name, name), "body %d was %s", i, name);
        }
    }
    CHECK(parts > 60 && bodies == C020_BODIES);
}
