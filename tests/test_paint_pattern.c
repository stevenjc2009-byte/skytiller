// test_paint_pattern.c - paint stage 3: pure colours, and the patterns (id in bits 3..5 of the paint
// byte, see sim/paint.h). Old values keep their meaning; a pattern survives the byte formats.
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "net/net_craft.h"
#include "net/net_proto.h"
#include "paint_fixture.h"
#include "sim/blueprint.h"
#include "sim/blueprint_qr.h"
#include "sim/paint.h"
#include "../source/game/worldsave_fmt.h"

// ---- colours ---------------------------------------------------------------

TEST(paint_colours_are_pure) {
    int c[3];
    static const char *const names[8] = { "NONE", "RED", "ORANGE", "YELLOW", "GREEN", "BLUE", "PURPLE", "DARK" };
    CHECK(PAINT_COLORS == 7);
    for (int k = 1; k <= 6; k++) {
        paint_rgb((uint8_t)k, 0.0f, c);
        int mx = c[0] > c[1] ? (c[0] > c[2] ? c[0] : c[2]) : (c[1] > c[2] ? c[1] : c[2]);
        int mn = c[0] < c[1] ? (c[0] < c[2] ? c[0] : c[2]) : (c[1] < c[2] ? c[1] : c[2]);
        CHECK_MSG(mx == 255 && mn == 0, "colour %d (%s) is %d %d %d: a pure colour has one full and one zero channel", k,
                  paint_name(k), c[0], c[1], c[2]);
    }
    paint_rgb(1, 0.0f, c);
    CHECK(c[0] == 255 && c[1] == 0 && c[2] == 0);   // red
    paint_rgb(3, 0.0f, c);
    CHECK(c[0] == 255 && c[1] == 255 && c[2] == 0);   // yellow
    paint_rgb(4, 0.0f, c);
    CHECK(c[0] == 0 && c[1] == 255 && c[2] == 0);   // green
    paint_rgb(5, 0.0f, c);
    CHECK(c[0] == 0 && c[2] == 255);   // blue
    paint_rgb(2, 0.0f, c);
    CHECK(c[0] == 255 && c[1] > 80 && c[1] < 180 && c[2] == 0);   // orange between red and yellow
    paint_rgb(6, 0.0f, c);
    CHECK(c[0] > 80 && c[0] < 180 && c[1] == 0 && c[2] == 255);   // purple between blue and red
    paint_rgb(7, 0.0f, c);
    CHECK(c[0] <= 40 && c[1] <= 40 && c[2] <= 40);   // 7 stays the dark one: black
    for (int k = 0; k <= 7; k++) CHECK(strcmp(paint_name(k), names[k]) == 0);   // ids and names unchanged
}

// ---- the byte ----------------------------------------------------------------

TEST(paint_byte_old_values_keep_their_meaning) {
    for (unsigned v = 0; v < 16; v++) {
        int old = v <= 7 || (v >= 9 && v <= 15);
        CHECK_MSG(paint_ok(v) == old, "old value %u", v);
        CHECK(paint_color((uint8_t)v) == (int)(v & 7));
        CHECK(paint_pattern((uint8_t)v) == (v >= 8 ? PAT_STRIPE : PAT_SOLID));
        CHECK(paint_stripe((uint8_t)v) == (v >= 8));
    }
    CHECK(PAINT_STRIPE == 8 && (PAT_STRIPE << PAINT_PATTERN_SHIFT) == PAINT_STRIPE);
}

TEST(paint_byte_patterns_in_range) {
    int good = 0;
    for (unsigned v = 0; v < 256; v++) {
        int pat = (int)(v >> 3), col = (int)(v & 7);
        int want = pat < PAINT_PATTERNS && (v == 0 || col != 0);
        CHECK_MSG(paint_ok(v) == want, "value %u", v);
        good += paint_ok(v);
    }
    CHECK(good == 1 + 7 * PAINT_PATTERNS);
    CHECK(PAINT_PATTERNS == 6);
    for (int pat = 0; pat < PAINT_PATTERNS; pat++)
        for (int col = 1; col <= PAINT_COLORS; col++) {
            uint8_t v = paint_make(col, pat);
            CHECK(paint_ok(v) && paint_color(v) == col && paint_pattern(v) == pat);
            CHECK(paint_stripe(v) == (pat == PAT_STRIPE));   // only the stripe is "a stripe"
        }
    CHECK(paint_make(0, 3) == 0);   // no colour = unpainted, whatever the pattern
    for (int pat = 0; pat < PAINT_PATTERNS; pat++) CHECK(paint_pattern_name(pat)[0] != 0);
}

TEST(paint_patterns_only_on_tanks_and_shells) {
    for (int kind = 0; kind <= PK_WHEEL; kind++)
        for (int pat = 0; pat < PAINT_PATTERNS; pat++) {
            int want = pat <= PAT_STRIPE || kind == PK_TANK || kind == PK_SHELL;
            CHECK_MSG(paint_pattern_for_kind(kind, pat) == want, "kind %d pattern %d", kind, pat);
        }
}

// ---- the pattern function ---------------------------------------------------

#define GRID 64

// The slot at the middle of grid cell (i, j).
static int slot_at(int pat, int i, int j) {
    return paint_pattern_at(pat, ((float)i + 0.5f) / GRID, ((float)j + 0.5f) / GRID);
}

TEST(paint_pattern_is_deterministic_and_total) {
    for (int pat = 0; pat < PAINT_PATTERNS; pat++) {
        int seen[3] = { 0, 0, 0 };
        for (int j = 0; j < GRID; j++)
            for (int i = 0; i < GRID; i++) {
                int a = slot_at(pat, i, j), b = slot_at(pat, i, j);
                CHECK(a == b && a >= PAINT_SLOT_BARE && a <= PAINT_SLOT_DARK);
                seen[a]++;
            }
        if (pat == PAT_SOLID) CHECK(seen[PAINT_SLOT_COLOR] == GRID * GRID);
        else CHECK_MSG(seen[PAINT_SLOT_COLOR] > 0, "pattern %d shows no colour", pat);
        if (pat >= PAT_SPLIT) CHECK_MSG(seen[PAINT_SLOT_DARK] > 0, "pattern %d shows no dark", pat);
        if (pat == PAT_SOLID || pat == PAT_SPLIT) CHECK(seen[PAINT_SLOT_BARE] == 0);   // covers the whole hull
    }
    CHECK(paint_pattern_at(PAT_SOLID, -0.5f, 0.5f) == PAINT_SLOT_BARE);   // outside the art: nothing
    CHECK(paint_pattern_at(PAT_SOLID, 0.5f, 1.5f) == PAINT_SLOT_BARE);
    CHECK(paint_pattern_at(99, 0.5f, 0.5f) == PAINT_SLOT_BARE);
}

TEST(paint_pattern_shapes) {
    // stripe: a band across the middle only
    CHECK(paint_pattern_at(PAT_STRIPE, 0.5f, 0.5f) == PAINT_SLOT_COLOR);
    CHECK(paint_pattern_at(PAT_STRIPE, 0.5f, 0.1f) == PAINT_SLOT_BARE);
    CHECK(paint_pattern_at(PAT_STRIPE, 0.5f, 0.9f) == PAINT_SLOT_BARE);
    // split: colour above, dark below
    CHECK(paint_pattern_at(PAT_SPLIT, 0.5f, 0.2f) == PAINT_SLOT_COLOR);
    CHECK(paint_pattern_at(PAT_SPLIT, 0.5f, 0.8f) == PAINT_SLOT_DARK);
    CHECK(paint_pattern_at(PAT_SPLIT, 0.1f, 0.8f) == PAINT_SLOT_DARK && paint_pattern_at(PAT_SPLIT, 0.9f, 0.2f) == PAINT_SLOT_COLOR);
    // checker: colour body, a band of alternating dark / bare cells in the middle
    CHECK(paint_pattern_at(PAT_CHECKER, 0.5f, 0.1f) == PAINT_SLOT_COLOR);
    CHECK(paint_pattern_at(PAT_CHECKER, 0.5f, 0.95f) == PAINT_SLOT_COLOR);
    int dark = 0, bare = 0, flips = 0, last = -1;
    for (int i = 0; i < 4; i++) {
        int s = paint_pattern_at(PAT_CHECKER, ((float)i + 0.5f) / 4.0f, 0.45f);   // the band's upper row
        dark += s == PAINT_SLOT_DARK;
        bare += s == PAINT_SLOT_BARE;
        flips += last >= 0 && s != last;
        last = s;
    }
    CHECK(dark == 2 && bare == 2 && flips == 3);
    // a cell's neighbour below has the other slot
    CHECK(paint_pattern_at(PAT_CHECKER, 0.125f, 0.45f) != paint_pattern_at(PAT_CHECKER, 0.125f, 0.55f));
    // sides: dark stripes at both edges, colour between
    CHECK(paint_pattern_at(PAT_SIDES, 0.16f, 0.5f) == PAINT_SLOT_DARK && paint_pattern_at(PAT_SIDES, 0.84f, 0.5f) == PAINT_SLOT_DARK);
    CHECK(paint_pattern_at(PAT_SIDES, 0.5f, 0.5f) == PAINT_SLOT_COLOR && paint_pattern_at(PAT_SIDES, 0.5f, 0.02f) == PAINT_SLOT_COLOR);
    CHECK(paint_pattern_at(PAT_SIDES, 0.16f, 0.02f) == PAINT_SLOT_DARK);   // all the way up
    // patches: three dark blocks on the colour
    CHECK(paint_pattern_at(PAT_PATCHES, 0.3f, 0.2f) == PAINT_SLOT_DARK);
    CHECK(paint_pattern_at(PAT_PATCHES, 0.7f, 0.5f) == PAINT_SLOT_DARK);
    CHECK(paint_pattern_at(PAT_PATCHES, 0.3f, 0.8f) == PAINT_SLOT_DARK);
    CHECK(paint_pattern_at(PAT_PATCHES, 0.7f, 0.2f) == PAINT_SLOT_COLOR && paint_pattern_at(PAT_PATCHES, 0.3f, 0.5f) == PAINT_SLOT_COLOR);
}

// The list of rectangles the renderer draws gives the same picture as the per-point function: painted
// in order, a later rectangle over an earlier one.
TEST(paint_pattern_rects_match_the_function) {
    for (int pat = 0; pat < PAINT_PATTERNS; pat++) {
        PaintRect r[PAINT_RECTS_MAX];
        int n = paint_pattern_rects(pat, r);
        CHECK_MSG(n >= 1 && n <= PAINT_RECTS_MAX, "pattern %d: %d rectangles", pat, n);
        for (int k = 0; k < n; k++)
            CHECK(r[k].u0 >= 0.0f && r[k].v0 >= 0.0f && r[k].u1 <= 1.0f && r[k].v1 <= 1.0f && r[k].u0 < r[k].u1 && r[k].v0 < r[k].v1);
        for (int j = 0; j < GRID; j++)
            for (int i = 0; i < GRID; i++) {
                float u = ((float)i + 0.5f) / GRID, v = ((float)j + 0.5f) / GRID;
                int s = PAINT_SLOT_BARE;
                for (int k = 0; k < n; k++)
                    if (u >= r[k].u0 && u < r[k].u1 && v >= r[k].v0 && v < r[k].v1) s = r[k].slot;
                CHECK_MSG(s == slot_at(pat, i, j), "pattern %d at %d,%d", pat, i, j);
            }
    }
    PaintRect r[PAINT_RECTS_MAX];
    CHECK(paint_pattern_rects(99, r) == 0);
}

TEST(paint_dark_is_a_dark_colour) {
    int c[3];
    paint_dark_rgb(c);
    CHECK(c[0] <= 40 && c[1] <= 40 && c[2] <= 44);
}

// ---- the byte through the formats -------------------------------------------

static Craft s_a, s_b, s_g;
static uint8_t s_net[NET_MSG_MAX];
static unsigned char s_save[40000];
static World s_w, s_got;

static void two_parts(Craft *c) {
    blueprint_clear(c);
    blueprint_place_root(c, P_POD1);
    blueprint_attach(c, P_TANK_1x2, 0, ATT_BOTTOM, 0.0f, 0);
    strcpy(c->name, "PAT");
}

TEST(paint_pattern_round_trips_net_and_save) {
    for (int pat = 0; pat < PAINT_PATTERNS; pat++)
        for (int col = 1; col <= PAINT_COLORS; col += 3) {
            uint8_t v = paint_make(col, pat);
            // network craft bytes
            NetW w;
            NetR r;
            double t;
            two_parts(&s_a);
            s_a.parts[1].paint = v;
            blueprint_spawn(&s_a, &s_b, 1000.0, 1001, 0);
            nw_init(&w, s_net, sizeof s_net);
            CHECK(net_craft_write(&w, &s_b, 1000.0) == 0 && !w.err);
            nr_init(&r, s_net, w.n);
            memset(&s_g, 0xA5, sizeof s_g);
            CHECK_MSG(net_craft_read(&r, &s_g, &t) == 0 && s_g.parts[1].paint == v, "net pattern %d colour %d", pat, col);
            // world save (a design and the active craft)
            char name[WSFMT_NAME_LEN];
            paintfix_fill(&s_w, &s_a);
            s_a.parts[1].paint = v;
            s_w.crafts[s_w.active].parts[1].paint = v;
            size_t n = wsfmt_encode(&s_w, &s_a, "G", s_save, sizeof s_save);
            CHECK(n > 0);
            CHECK_MSG(wsfmt_decode(s_save, n, &s_got, &s_g, name) == WSF_OK && s_g.parts[1].paint == v &&
                          s_got.crafts[s_got.active].parts[1].paint == v,
                      "save pattern %d colour %d", pat, col);
        }
}

#define PTXT "build-host/test_paint_pattern.txt"

TEST(paint_pattern_round_trips_design_text) {
    for (int pat = 0; pat < PAINT_PATTERNS; pat++) {
        two_parts(&s_a);
        s_a.parts[1].paint = paint_make(5, pat);
        CHECK(blueprint_save(&s_a, PTXT) == 0);
        memset(&s_g, 0xA5, sizeof s_g);
        CHECK_MSG(blueprint_load(&s_g, PTXT) == 0 && s_g.parts[1].paint == paint_make(5, pat), "text pattern %d", pat);
    }
}

// The QR code keeps the whole paint byte (format 5 when a pattern past the stripe is used, 2026-12-07):
// every pattern and colour comes back as it was, never as another colour or a bad code.
TEST(paint_pattern_in_a_qr_code_keeps_the_colour) {
    static char text[BPQR_TEXT_MAX];
    for (int pat = 0; pat < PAINT_PATTERNS; pat++)
        for (int col = 1; col <= PAINT_COLORS; col++) {
            two_parts(&s_a);
            s_a.parts[1].paint = paint_make(col, pat);
            int n = bpqr_pack(&s_a, NULL, text, sizeof text);
            CHECK_MSG(n > 0 && bpqr_unpack(text, n, &s_g) == 0, "qr pattern %d colour %d", pat, col);
            int want = paint_make(col, pat);
            CHECK_MSG(s_g.parts[1].paint == want, "qr pattern %d colour %d came back as %d", pat, col, s_g.parts[1].paint);
            CHECK(s_a.parts[1].paint == paint_make(col, pat));   // the design itself is not touched
        }
}
