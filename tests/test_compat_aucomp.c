// test_compat_aucomp.c - files written by the published 0.3.0 / 0.3.1 sources (git 3a035c8; 0.3.0 differs from
// 0.3.1 only in version.h and the autopilot) load in this version, part for part.
// tests/data/aucomp/ holds the files and, next to each, what 0.3.1 ITSELF read back from it (made by
// build/aucomp_old/gen_old.c, built against the 0.3.1 sources; regenerate with build/aucomp_old/gen_old.sh):
//   d_*.txt   builder design files (text v2, v3, v4)       q_*.txt  the same designs as QR text (formats 2, 3, 4)
//   allparts  one small design per part id 0..126 (bundle: "@@@ <id> <sprite>" starts each one)
//   world_*.sav  flights saved by 0.3.1 (WSFMT_VERSION 8), pad 0 and pad 2;  settings_*.txt;  tables.txt
// Changed on purpose and so normalised in the expectation (see keep_flip): before text v5 / QR 6 / WSFMT 10 a flip
// on a stack part was a left-right mirror; it is cleared on load. Side parts keep theirs (= the side they sit on).
// worldsave_load_buf, g_game and the save stubs come from test_worldsave_slots.c.
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "aucomp_dump.h"
#include "test_flight_util.h"
#include "core/settings_text.h"
#include "sim/blueprint.h"
#include "sim/blueprint_qr.h"
#include "sim/launchsite.h"
#include "sim/part_flip.h"
#include "sim/paint.h"
#include "../source/game/game.h"
#include "../source/game/worldsave.h"
#include "../source/game/worldsave_fmt.h"

#define AC_DIR "tests/data/aucomp/"
#define AC_CAP 400000
#define AC_OLD_PARTS 127   // P_COUNT of 0.3.1: ids below it keep their meaning

// The file (slot 0, 1 or 2 = static buffers) with a 0 after it.
static char *ac_slurp(int slot, const char *name, size_t *len) {
    static char buf[3][AC_CAP];
    char path[128];
    snprintf(path, sizeof path, AC_DIR "%s", name);
    FILE *f = fopen(path, "rb");
    size_t n = f ? fread(buf[slot], 1, AC_CAP - 1, f) : 0;
    if (f) fclose(f);
    CHECK_MSG(n > 0, "cannot read %s", path);
    buf[slot][n] = 0;
    if (len) *len = n;
    return buf[slot];
}

static const char *ac_next_line(const char *p, char *line, size_t cap) {
    size_t n = strcspn(p, "\r\n");
    snprintf(line, cap, "%.*s", (int)(n < cap - 1 ? n : cap - 1), p);
    p += n;
    while (*p == '\r' || *p == '\n') p++;
    return p;
}

// An old dump line "<tag> p<i> <def> <sprite> par .. att .. flip <f> ..." as this version must read it: a flip on a
// stack part is gone (part_flip.h: flip_clear_part). Returns 1 when the line was changed.
static int ac_keep_flip(char *line) {
    char *f = strstr(line, " flip 1 xy ");
    int def, idx;
    char tag[16];
    if (!f || sscanf(line, "%15s p%d %d ", tag, &idx, &def) != 3 || def < 0 || def >= P_COUNT) return 0;
    if (g_parts[def].nodes & (NODE_RADIAL | NODE_SHELL)) return 0;
    f[6] = '0';
    return 1;
}

// Line by line against the old reader's dump; `skip` = lines that changed on purpose (checked elsewhere).
// Returns the number of differing lines.
static int ac_same_text(const char *what, const char *want, const char *got, int (*skip)(const char *), int *flips) {
    char a[600], b[600];
    int bad = 0;
    while (*want || *got) {
        want = ac_next_line(want, a, sizeof a);
        got = ac_next_line(got, b, sizeof b);
        if (ac_keep_flip(a) && flips) (*flips)++;
        if (strcmp(a, b) && !(skip && skip(a)) && ++bad <= 6)
            printf("  %s differs\n    0.3.1: %s\n    new:   %s\n", what, a, b);
    }
    return bad;
}

static char s_dump[AC_CAP];

// ---- the part table: ids never move ----

TEST(aucomp_part_ids_and_shapes_unchanged) {
    const char *p = ac_slurp(0, "tables.txt", NULL);
    char line[256], sprite[64];
    int i, parts = 0, bodies = 0;
    while (*p) {
        p = ac_next_line(p, line, sizeof line);
        int kind, nodes, stage, crew;
        float w, h, top, bot;
        if (sscanf(line, "part %d %63s kind %d w %f h %f top %f bot %f nodes %d stage %d crew %d", &i, sprite, &kind, &w,
                   &h, &top, &bot, &nodes, &stage, &crew) == 10) {
            parts++;
            CHECK_MSG(i < P_COUNT && !strcmp(g_parts[i].sprite, sprite), "part %d was %s", i, sprite);
            if (i >= P_COUNT) continue;
            const PartDef *d = &g_parts[i];
            CHECK_MSG((int)d->kind == kind && d->nodes == nodes && d->stageable == stage && d->crew == crew,
                      "part %d %s: kind / nodes / stage / crew changed", i, sprite);
            CHECK_MSG(d->w == w && d->h == h && d->topW == top && d->botW == bot,
                      "part %d %s: size %g x %g (top %g bot %g) was %g x %g (top %g bot %g)", i, sprite, (double)(d->w), (double)(d->h),
                      (double)(d->topW), (double)(d->botW), (double)w, (double)h, (double)top, (double)bot);
        } else if (sscanf(line, "body %d %63[^\n]", &i, sprite) == 2) {
            bodies++;
            CHECK_MSG(i < BODY_COUNT && !strcmp(g_bodies[i].name, sprite), "body %d was %s", i, sprite);
        }
    }
    CHECK(parts == AC_OLD_PARTS && bodies == 18);
    // the new parts were appended: nothing of the old range is a new part
    CHECK(P_COUNT > AC_OLD_PARTS && !strcmp(g_parts[AC_OLD_PARTS].sprite, "radiator"));
}

// ---- builder design files ----

static void ac_check_design(const char *file, int wantFlips) {
    static Craft d;
    char path[128], expect[64];
    int flips = 0;
    snprintf(path, sizeof path, AC_DIR "%s", file);
    CHECK_MSG(blueprint_load(&d, path) == 0, "%s does not load", file);
    C020Out o = { s_dump, 0, sizeof s_dump };
    ac_craft(&o, "d", &d);
    snprintf(expect, sizeof expect, "%s.expect", file);
    CHECK_MSG(ac_same_text(file, ac_slurp(1, expect, NULL), s_dump, NULL, &flips) == 0, "%s differs from what 0.3.1 read", file);
    CHECK_MSG(flips == wantFlips, "%s: %d stack flips cleared, expected %d", file, flips, wantFlips);
}

TEST(aucomp_text_designs_load_as_0_3_1_read_them) {
    ac_check_design("d_big.txt", 3);   // tank, engine and adapter carried the old left-right flip
    ac_check_design("d_legacy.txt", 0);
    ac_check_design("d_paint.txt", 0);
    ac_check_design("d_fairing.txt", 0);
    ac_check_design("d_two.txt", 0);
    ac_check_design("d_two_paint.txt", 0);
    ac_check_design("d_ref2.txt", 0);
}

// A design written by 0.3.1 and saved again by this version is the same design (and still readable text).
TEST(aucomp_text_designs_resave_same) {
    static const char *const f[] = { "d_big.txt", "d_legacy.txt", "d_paint.txt", "d_fairing.txt", "d_two.txt", "d_two_paint.txt", "d_ref2.txt" };
    static Craft a, b;
    for (unsigned i = 0; i < sizeof f / sizeof f[0]; i++) {
        char path[128];
        snprintf(path, sizeof path, AC_DIR "%s", f[i]);
        CHECK(blueprint_load(&a, path) == 0);
        CHECK(blueprint_save(&a, "build/aucomp_resave.txt") == 0 && blueprint_load(&b, "build/aucomp_resave.txt") == 0);
        C020Out o = { s_dump, 0, sizeof s_dump };
        static char first[AC_CAP];
        ac_craft(&o, "d", &a);
        memcpy(first, s_dump, o.n + 1);
        o.n = 0;
        ac_craft(&o, "d", &b);
        CHECK_MSG(ac_same_text(f[i], first, s_dump, NULL, NULL) == 0, "%s changed by a save / load", f[i]);
        CHECK_MSG(blueprint_text_ver(&a) <= 4, "%s: an old design is written as text v%d", f[i], blueprint_text_ver(&a));
    }
    remove("build/aucomp_resave.txt");
}

// ---- every part id of 0.3.1, one small design each ----

TEST(aucomp_every_old_part_loads_the_same) {
    const char *want = ac_slurp(1, "allparts.expect", NULL), *got;
    static char text[AC_CAP];
    static Craft d;
    int designs = 0, bad = 0, flips = 0;
    snprintf(text, sizeof text, "%s", ac_slurp(0, "allparts.txt", NULL));
    // split both at the "@@@" marks
    char *a = text, *w = (char *)want;
    while ((a = strstr(a, "@@@ ")) != NULL) {
        char *an = strstr(a + 4, "@@@ "), *wn;
        int id;
        char *body = strchr(a, '\n');
        CHECK(body != NULL && sscanf(a, "@@@ %d", &id) == 1);
        if (!body) break;
        body++;
        w = strstr(w, "@@@ ");
        CHECK(w != NULL);
        if (!w) break;
        wn = strstr(w + 4, "@@@ ");
        size_t blen = (size_t)((an ? an : a + strlen(a)) - body), wlen = (size_t)((wn ? wn : w + strlen(w)) - strchr(w, '\n') - 1);
        FILE *f = fopen("build/aucomp_part.txt", "wb");
        CHECK(f != NULL);
        if (!f) return;
        fwrite(body, 1, blen, f);
        fclose(f);
        CHECK_MSG(blueprint_load(&d, "build/aucomp_part.txt") == 0, "part %d (%s) design does not load", id, g_parts[id].sprite);
        C020Out o = { s_dump, 0, sizeof s_dump };
        ac_craft(&o, "d", &d);
        static char one[40000];
        snprintf(one, sizeof one, "%.*s", (int)(wlen < sizeof one - 1 ? wlen : sizeof one - 1), strchr(w, '\n') + 1);
        got = s_dump;
        char what[48];
        snprintf(what, sizeof what, "part %d %s", id, g_parts[id].sprite);
        if (ac_same_text(what, one, got, NULL, &flips)) bad++;
        designs++;
        a = an ? an : a + strlen(a);
        w = wn ? wn : w + strlen(w);
    }
    remove("build/aucomp_part.txt");
    CHECK_MSG(designs == AC_OLD_PARTS - 1, "%d designs in the bundle (every part but the EVA astronaut)", designs);
    CHECK_MSG(bad == 0, "%d of %d part designs differ", bad, designs);
}

// ---- QR codes made by the 0.3.1 encoder (formats 2, 3, 4) ----

static void ac_check_qr(const char *file, int wantFlips) {
    static Craft d;
    char expect[64];
    int flips = 0;
    const char *t = ac_slurp(0, file, NULL);
    CHECK_MSG(bpqr_unpack(t, (int)strlen(t), &d) == 0, "%s does not decode", file);
    C020Out o = { s_dump, 0, sizeof s_dump };
    ac_craft(&o, "d", &d);
    snprintf(expect, sizeof expect, "%s.expect", file);
    CHECK_MSG(ac_same_text(file, ac_slurp(1, expect, NULL), s_dump, NULL, &flips) == 0, "%s differs from what 0.3.1 read", file);
    CHECK_MSG(flips == wantFlips, "%s: %d stack flips cleared, expected %d", file, flips, wantFlips);
}

TEST(aucomp_old_qr_codes_decode_to_the_same_design) {
    ac_check_qr("q_big.txt", 3);
    ac_check_qr("q_legacy.txt", 0);
    ac_check_qr("q_paint.txt", 0);
    ac_check_qr("q_fairing.txt", 0);
    ac_check_qr("q_two.txt", 0);
    ac_check_qr("q_two_paint.txt", 0);
    ac_check_qr("q_ref2.txt", 0);
}

// The format number of each old code, so the right readers were covered (2 = whole, 3 = pieces, 4 = painted).
TEST(aucomp_old_qr_formats_covered) {
    static const struct { const char *f; int fmt; } k[] = { { "q_big.txt", 2 }, { "q_two.txt", 3 }, { "q_paint.txt", 4 }, { "q_two_paint.txt", 4 } };
    static const char *const a45 = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";
    for (unsigned i = 0; i < sizeof k / sizeof k[0]; i++) {
        const char *t = ac_slurp(0, k[i].f, NULL) + strlen(BPQR_PREFIX);
        // base45: 3 chars -> 2 bytes; the first byte's high nibble is the format number
        int c = (int)(strchr(a45, t[0]) - a45), d = (int)(strchr(a45, t[1]) - a45), e = (int)(strchr(a45, t[2]) - a45);
        int v = c + d * 45 + e * 45 * 45;
        CHECK_MSG((v >> 12) == k[i].fmt, "%s: format %d, expected %d", k[i].f, v >> 12, k[i].fmt);
    }
}

// ---- settings ----

TEST(aucomp_settings_of_0_3_1) {
    Settings s, back;
    char text[256];
    memset(&s, 0, sizeof s);
    s.soundVol = 5;
    s.musicVol = 5;
    settings_parse(ac_slurp(0, "settings_full.txt", NULL), &s);
    CHECK(s.showFps == 1 && s.fpsMode == 30 && s.invertRotate == 1 && s.debugMenu == 1 && s.soundVol == 4 &&
          s.musicVol == 7 && s.noShake == 1 && s.leftHand == 1 && s.bigText == 1 && s.dimPanels == 1);
    CHECK(s.noNavball == 0 && s.noVelArrow == 0);   // keys the old file does not have: the defaults
    CHECK(settings_format(&s, text, sizeof text) > 0);
    memset(&back, 0, sizeof back);
    settings_parse(text, &back);
    CHECK(memcmp(&back, &s, sizeof s) == 0);
    memset(&s, 0, sizeof s);
    s.soundVol = 5;
    s.musicVol = 5;
    settings_parse(ac_slurp(0, "settings_min.txt", NULL), &s);
    CHECK(s.showFps == 0 && s.fpsMode == 60 && s.soundVol == 10 && s.musicVol == 0 && s.noNavball == 0 && s.noVelArrow == 0);
}

// ---- flights saved by 0.3.1 (WSFMT_VERSION 8) ----

static int ac_load_world(const char *stem, int *pads, int *sites) {
    char file[64];
    size_t n;
    snprintf(file, sizeof file, "%s.sav", stem);
    const char *d = ac_slurp(0, file, &n);
    *pads = terrain_pads();
    *sites = terrain_sites();
    memset(&g_game, 0, sizeof g_game);
    int r = worldsave_load_buf(0, d, n);
    CHECK_MSG(r == 0, "%s refused", stem);
    return r == 0;
}

// Give the terrain back as it was before a load.
static void ac_restore_ground(int pads, int sites) {
    if (sites) terrain_set_sites(1);
    else { terrain_set_sites(0); terrain_set_pads(pads); }
}

static int ac_moved_on_purpose(const char *line) {
    (void)line;
    return 0;
}

static void ac_check_world(const char *stem, int pad) {
    char file[64];
    int pads, sites, flips = 0;
    size_t n;
    if (!ac_load_world(stem, &pads, &sites)) return;
    C020Out o = { s_dump, 0, sizeof s_dump };
    ac_world(&o, &g_game.world, &g_game.launched);
    CHECK(o.n < o.cap);
    snprintf(file, sizeof file, "%s.txt", stem);
    CHECK_MSG(ac_same_text(stem, ac_slurp(1, file, NULL), s_dump, ac_moved_on_purpose, &flips) == 0, "%s differs from what 0.3.1 read", stem);
    // the launch site fields: older files have none (ground by pad)
    CHECK(g_game.world.site == 0 && g_game.world.slot == 0 && g_game.world.pad == pad);
    // saves list text and header
    snprintf(file, sizeof file, "%s.sav", stem);
    const char *d = ac_slurp(0, file, &n);
    char desc[WSFMT_DESC_LEN];
    CHECK(d[4] == 8);
    CHECK(worldsave_info_buf(0, d, n, true, desc, sizeof desc) == 0);
    ac_restore_ground(pads, sites);
}

TEST(aucomp_world_saves_of_0_3_1_load_the_same) {
    ac_check_world("world_pad0", 0);
    ac_check_world("world_pad2", 2);
}

// The landed crafts stand where they stood (height over the ground now vs as 0.3.1 read it), and the player flies on.
static void ac_check_ground(const char *stem) {
    char line[128], name[32], file[64];
    int pads, sites, i, parked, seen = 0;
    double clear;
    snprintf(file, sizeof file, "%s.clear", stem);
    static char clears[4096];
    snprintf(clears, sizeof clears, "%s", ac_slurp(1, file, NULL));
    if (!ac_load_world(stem, &pads, &sites)) return;
    const char *p = clears;
    const World *w = &g_game.world;
    while (*p) {
        p = ac_next_line(p, line, sizeof line);
        if (sscanf(line, "%d %lf %d [%31[^]]]", &i, &clear, &parked, name) != 4) continue;
        const Craft *c = &w->crafts[i];
        CHECK(c->alive && c->parked == parked && !strcmp(c->name, name));
        if (c->onRails || clear > 100.0) continue;
        double now = c020_clear(w, c);
        seen++;
        CHECK_MSG(fabs(now - clear) < 0.02, "%s: %s is %.3f m over the ground, 0.3.1 read %.3f", stem, name, now, clear);
    }
    CHECK_MSG(seen >= 3, "%s: %d landed crafts checked", stem, seen);
    ac_restore_ground(pads, sites);
}

TEST(aucomp_world_saves_keep_the_ground) {
    ac_check_ground("world_pad0");
    ac_check_ground("world_pad2");
}

TEST(aucomp_world_saves_fly_on_and_resave) {
    static World w, again;
    static Craft bp;
    static char first[AC_CAP], second[AC_CAP];
    static const char *const stem[] = { "world_pad0", "world_pad2" };
    for (int s = 0; s < 2; s++) {
        int pads, sites;
        if (!ac_load_world(stem[s], &pads, &sites)) continue;
        for (int i = 0; i < WORLD_MAX_CRAFTS; i++) {
            if (!g_game.world.crafts[i].alive) continue;
            w = g_game.world;
            w.warpIndex = 0;
            world_set_active(&w, i);
            const Craft *c = &w.crafts[i], *was = &g_game.world.crafts[i];
            int landed = was->grounded;
            Vec2d r0 = was->parked ? was->parkRel : v2d_sub(was->pos, body_pos(was->soi, g_game.world.time));
            tf_run(&w, 5.0);
            CHECK_MSG(c->alive && c->nparts == was->nparts && !c->destroyedFlag, "%s %s broke", stem[s], was->name);
            if (!landed || c->kind == CRAFT_ASTRONAUT) continue;
            double moved = v2d_len(v2d_sub(v2d_sub(c->pos, body_pos(c->soi, w.time)), r0));
            CHECK_MSG(moved < 0.6, "%s %s moved %.3f m in 5 s", stem[s], was->name, moved);
        }
        // saved again by this version and loaded back: nothing changes
        size_t n = wsfmt_encoded_size(&g_game.world, &g_game.launched);
        unsigned char *buf = (unsigned char *)malloc(n);
        C020Out a = { first, 0, sizeof first }, b = { second, 0, sizeof second };
        ac_world(&a, &g_game.world, &g_game.launched);
        CHECK(wsfmt_encode(&g_game.world, &g_game.launched, "X", buf, n) == n && buf[4] == WSFMT_VERSION);
        CHECK(wsfmt_decode(buf, n, &again, &bp, NULL) == WSF_OK);
        ac_world(&b, &again, &bp);
        CHECK_MSG(ac_same_text("resave", first, second, NULL, NULL) == 0, "%s changed by a save / load", stem[s]);
        free(buf);
        ac_restore_ground(pads, sites);
    }
}

// ---- refused cleanly: a file this version cannot read leaves the running game alone ----

static unsigned long long ac_hash(const void *p, size_t n) {
    const unsigned char *b = (const unsigned char *)p;
    unsigned long long h = 1469598103934665603ull;
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 1099511628211ull;
    return h;
}

static void ac_refused(const char *what, const void *buf, size_t n) {
    int pads = terrain_pads(), sites = terrain_sites();
    memset(&g_game, 0, sizeof g_game);
    snprintf(g_game.bpName, sizeof g_game.bpName, "KEEP ME");
    g_game.worldSlot = 7;
    unsigned long long before = ac_hash(&g_game, sizeof g_game);
    CHECK_MSG(worldsave_load_buf(0, buf, n) == -1, "%s: not refused", what);
    CHECK_MSG(ac_hash(&g_game, sizeof g_game) == before, "%s: g_game was touched by a refused load", what);
    CHECK_MSG(terrain_pads() == pads && terrain_sites() == sites, "%s: terrain ground changed", what);
}

TEST(aucomp_unreadable_world_saves_are_refused_whole) {
    static unsigned char buf[40000];
    size_t n;
    const char *src = ac_slurp(0, "world_pad0.sav", &n);
    memcpy(buf, src, n);
    unsigned char *bad = buf;
    ac_refused("empty buffer", buf, 0);
    // the next version: version word 12 (decode refuses on the version before the checksum)
    bad[4] = WSFMT_VERSION + 1;
    ac_refused("version above this build", bad, n);
    CHECK(wsfmt_decode(bad, n, &g_game.world, &g_game.launched, NULL) == WSF_VERSION);
    bad[4] = 8;
    // cut off anywhere
    ac_refused("half a file", bad, n / 2);
    ac_refused("header only", bad, 60);
    // a flipped payload byte
    bad[n / 2] ^= 0x40;
    ac_refused("flipped byte", bad, n);
    bad[n / 2] ^= 0x40;
    // and the untouched copy still loads
    int pads = terrain_pads(), sites = terrain_sites();
    memset(&g_game, 0, sizeof g_game);
    CHECK(worldsave_load_buf(0, bad, n) == 0);
    ac_restore_ground(pads, sites);
}

// Designs of a newer version are refused, never half-loaded (the builder keeps its design).
TEST(aucomp_unreadable_designs_are_refused_whole) {
    static Craft d;
    FILE *f = fopen("build/aucomp_new.txt", "wb");
    CHECK(f != NULL);
    if (!f) return;
    fputs("SKYTILLER_CRAFT 6\nname X\nparts 1\npod1 -1 0 0 0.0000 -1 0.000 0.000 0.000 0.0000 0.0000 0\n", f);
    fclose(f);
    CHECK(blueprint_load(&d, "build/aucomp_new.txt") == -1 && d.nparts == 0);
    f = fopen("build/aucomp_new.txt", "wb");
    fputs("SKYTILLER_CRAFT 2\nname X\nparts 2\npod1 -1 0 0 0.0000 -1 0.000 0.000 0.000\nsprite_of_a_newer_part 0 2 0 0.0000 -1 0.000 0.000 0.000\n", f);
    fclose(f);
    CHECK(blueprint_load(&d, "build/aucomp_new.txt") == -1 && d.nparts == 0);
    remove("build/aucomp_new.txt");
    static const char *const q[] = { "SKYT1:", "SKYT1:+F4QD16UFUAT", "SKYT1:" "ZZZZZZZZZZ" };
    for (unsigned i = 0; i < sizeof q / sizeof q[0]; i++) CHECK(bpqr_unpack(q[i], (int)strlen(q[i]), &d) == -1 && d.nparts == 0);
}
