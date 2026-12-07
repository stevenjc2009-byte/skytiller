// test_sabfix_autq2.c - survivors of the second test-quality (sabotage) pass over tonight's tests (agent -autq2).
// Part 1: the game-side fixes whose pure helper is host-tested but whose CALL is in a file no host test links
//   (netteam.c, netgame.c, debugmenu.c, netplay.c, netteam_draw.c, builder_*.c). Deleting or reverting the call leaves the
//   helper tests green, so these read the source text and require the call. This proves the wiring is present, not that
//   the 3DS scene behaves: that stays a playtest.
// Part 2: behaviour tests for fixes the first tests did not pin.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "game/debugmenu_msg.h"
#include "game/flight_fmt.h"
#include "net/ngteam.h"
#include "sim/bld_pure.h"
#include "sim/bodies.h"
#include "sim/craft.h"
#include "sim/heat.h"
#include "sim/orbit.h"
#include "sim/parts.h"
#include "sim/world_int.h"

// How many times `needle` occurs in the file (-1 = unreadable, -2 = file longer than the buffer: grow it).
static int has(const char *path, const char *needle) {
    static char src[200000];
    FILE *f = fopen(path, "rb");
    size_t n;
    int k = 0;
    const char *p;
    if (!f) return -1;
    n = fread(src, 1, sizeof src - 1, f);
    if (fgetc(f) != EOF) { fclose(f); return -2; }
    fclose(f);
    src[n] = 0;
    for (p = strstr(src, needle); p; p = strstr(p + 1, needle)) k++;
    return k;
}

#define WIRED(path, needle) CHECK_MSG(has(path, needle) >= 1, "%s no longer contains: %s", path, needle)
#define WIRED_N(path, needle, n) CHECK_MSG(has(path, needle) == (n), "%s should contain %d of: %s", path, (n), needle)

TEST(sabfix_wiring_of_the_game_side_fixes) {
    // aumpx
    WIRED("source/game/netteam.c", "ng_session_is_new(&g_nt.raceOf, netgame_serial())");
    WIRED("source/game/netteam.c", "ng_ask_frame(&g_nt.ask, 1, what, from)");
    WIRED_N("source/game/netteam.c", "ng_ask_frame(&g_nt.ask, 0, 0, 0)", 2);   // no session, and link lost / syncing
    WIRED("source/game/netteam.c", "ng_race_cheats(g_game.world.dbgCheat, netsync_race(s), st.player) == 0");
    WIRED("source/game/netteam.c", "g_game.world.dbgCheat = 0;");
    WIRED("source/game/netgame.c", "if (++g_ng.serial == 0) g_ng.serial = 1;");
    WIRED("source/game/netgame.c", "uint32_t netgame_serial(void) { return g_ng.serial; }");
    WIRED("source/game/debugmenu.c", "n.raceMine = ng_race_mine(q, me);");
    // aumpg: the page change refuses while not joined (the test's show_result copies this line), BACK uses the helper
    WIRED("source/game/netteam.c", "if (page && !netgame_joined()) return;");
    WIRED("source/game/netteam_draw.c", "netteam_show(ntg_back_target(g_nt.page, netgame_joined()))");
    WIRED("source/game/netplay.c", "if (!npl_on_site(netgame_joined(), netgame_berth())) return 0;");
    WIRED("source/game/netplay.c", "npl_link(st.state) == NPL_LINK_REFUSED");
    WIRED("source/game/netplay.c", "npl_link(st.state) == NPL_LINK_LOST");
    WIRED("source/game/builder_site.c", "what = bsa_decide(act, g_game.online != 0);");
    WIRED("source/game/builder_site.c", "if (what == BSA_SET_SITE)");
    WIRED("source/game/builder_site.c", "else if (what == BSA_RESTORE_SITE)");
    WIRED("source/game/builder_site.c", "else if (what == BSA_CLOSE)");
    // aubx
    WIRED("source/game/builder_edit.c", "bld_flip_pair(bp, i, m);");
    WIRED("source/game/builder_undo.c", "s_seal = bld_design_sig(&g_game.blueprint);");
    WIRED("source/game/builder_undo.c", "if (bld_design_sig(&g_game.blueprint) != s_seal) undo_clear(&s_ring);");
    // auui2: the wrapped text is what is drawn, and the message rises one row per extra line
    WIRED("source/game/debugmenu.c", "FONT_CENTER, shown);");
    WIRED("source/game/debugmenu.c", "MSG_Y - 9.0f * (float)(lines - 1)");
    WIRED("source/game/debugmenu.c", "i < (lines > 1 ? 2 : 3)");
}

// ---- part 2: behaviour tests for survivors ----

static void two_tanks(Craft *c) {
    memset(c, 0, sizeof *c);
    c->nparts = 2;
    c->parts[0].def = P_TANK_1x2; c->parts[0].parent = -1;
    c->parts[1].def = P_TANK_1x2; c->parts[1].parent = 0; c->parts[1].attach = ATT_TOP;
}

// The undo seal must see the VALUE of every edit, not only that one was made: two designs that differ only in the
// width, length, fill or paint of a part (both nonzero) have different signatures. (aubx's test compared with the
// untouched design, which the "is a size set" test alone already changes.)
TEST(sabfix_design_sig_sees_the_value_of_each_edit) {
    static Craft a, b;
    two_tanks(&a);
    a.parts[1].sizeW = 0.8f; a.parts[1].sizeH = 1.5f; a.parts[1].emptyFrac = 0.4f; a.parts[1].paint = 3;
    b = a; b.parts[1].sizeW = 0.9f;     CHECK_MSG(bld_design_sig(&b) != bld_design_sig(&a), "sizeW 0.8 vs 0.9 not told apart");
    b = a; b.parts[1].sizeH = 1.6f;     CHECK_MSG(bld_design_sig(&b) != bld_design_sig(&a), "sizeH 1.5 vs 1.6 not told apart");
    b = a; b.parts[1].emptyFrac = 0.5f; CHECK_MSG(bld_design_sig(&b) != bld_design_sig(&a), "emptyFrac 0.4 vs 0.5 not told apart");
    b = a; b.parts[1].paint = 4;        CHECK_MSG(bld_design_sig(&b) != bld_design_sig(&a), "paint 3 vs 4 not told apart");
    b = a; b.parts[1].flip = 1;         CHECK(bld_design_sig(&b) != bld_design_sig(&a));
    b = a;                              CHECK(bld_design_sig(&b) == bld_design_sig(&a));
}

// A session that ends (serial 0 = no sync) is not "new" and is forgotten, so the next real one is.
TEST(sabfix_session_end_is_not_a_new_session) {
    uint32_t seen = 5;
    CHECK_MSG(ng_session_is_new(&seen, 0) == 0, "serial 0 (no session) counted as a new session");
    CHECK(seen == 0);
    CHECK(ng_session_is_new(&seen, 5) == 1);   // the same number again, after the gap, is a new session
}

// HUD distance: the Tm -> Pm hand-over is at 999.995 Tm; a value just under 1 Pm must not print "1000.00 Tm" (10
// characters, wider than the 9 the HUD box holds).
TEST(sabfix_dist_hands_over_to_petametres_at_the_rounding_edge) {
    static const double v[] = { 9.99995e14, 9.99996e14, 9.999999e14, -9.99996e14 };
    char b[32];
    unsigned i;
    for (i = 0; i < sizeof v / sizeof v[0]; i++) {
        ffmt_dist(b, sizeof b, v[i]);
        CHECK_MSG(strstr(b, "Pm") != NULL && strlen(b) <= 9, "ffmt_dist(%.7g) = \"%s\"", v[i], b);
    }
    ffmt_dist(b, sizeof b, 9.99994e14);
    CHECK_MSG(strcmp(b, "999.99 Tm") == 0, "ffmt_dist(9.99994e14) = \"%s\"", b);
}

// dbgm_wrap, as a property: a result of 2 lines has a first line of at most `cols` letters, the text rejoined is the
// original, and a result of 1 line for a too-long text means there was truly no space to break at within `cols`.
TEST(sabfix_dbgm_wrap_first_line_never_longer_than_the_column) {
    static const char *const t[] = {
        "AAAAAAAAAAAAAAAAAAAAAAAAAAAA BB",          // the only space is 3 past the column
        "AAAAAAAAAAAAAAAAAAAAAAAAAA BB",            // space at exactly cols
        "AAAAAAAAAAAAAAAAAAAAAAAAAAA BB",           // space at cols + 1
        "AAAAAAAAAAAAAAAAAAAAAAAAAAAA B C D E F",
        "ONE TWO THREE FOUR FIVE SIX SEVEN EIGHT",
        "NO PLAYER IS ON THE PAD OF THE OTHER",
        "ANOTHER PLAYER'S PARTS ON BOARD",
    };
    unsigned k;
    int cols;
    for (cols = 10; cols <= 30; cols++) {
        for (k = 0; k < sizeof t / sizeof t[0]; k++) {
            char o[96], *nl;
            int n = dbgm_wrap(o, sizeof o, t[k], cols), i, spaceWithin = 0, len = (int)strlen(t[k]);
            for (i = 1; i <= cols && i < len; i++) if (t[k][i] == ' ') spaceWithin = 1;
            if (len <= cols) {
                CHECK(n == 1 && strcmp(o, t[k]) == 0);
                continue;
            }
            nl = strchr(o, '\n');
            if (n == 2) {
                CHECK_MSG(nl != NULL && (int)(nl - o) <= cols, "\"%s\" at %d columns: first line is %d letters", t[k], cols, nl ? (int)(nl - o) : -1);
                if (nl) { *nl = ' '; CHECK(strcmp(o, t[k]) == 0); }
            } else {
                CHECK_MSG(!spaceWithin && nl == NULL, "\"%s\" at %d columns: a space within the column was not used", t[k], cols);
            }
        }
    }
}

// A craft PARKED on an airless body's sunlit ground sits at the ground's day temperature, read at the pad's place
// for the same instant as the body (parkRel), not at c->pos, which is still one warp step behind.
// (aufiz checked this on Earth only, where the air's own temperature hides the position.)
static World s_w;

static void rails_ready(Craft *c, float temp) {
    int i;
    for (i = 0; i < c->nparts; i++) {
        c->parts[i].state &= (uint8_t)~PS_DESTROYED;
        c->parts[i].temp = temp;
        c->parts[i].exposed = 1.0f;
    }
    c->needSplit = 0;
}

TEST(sabfix_parked_craft_on_the_moon_day_side_reads_the_day_temperature) {
    Craft bp;
    Craft *c;
    int ci;
    double t1, want, lit;
    Vec2d b0, b1, up, rel;
    tf_ref2(&bp);
    ci = tf_spawn(&s_w, &bp);
    c = &s_w.crafts[ci];
    rails_ready(c, 100.0f);
    t1 = s_w.time + 1.0e6;
    b0 = body_pos(BODY_MOON, s_w.time);
    b1 = body_pos(BODY_MOON, t1);
    up = v2d_scale(b1, -1.0 / v2d_len(b1));                 // toward the Sun at the NEW time: the pad is under the Sun then
    rel = v2d_scale(up, g_bodies[BODY_MOON].radius + 1.0);
    c->soi = BODY_MOON;
    c->parked = 1;
    c->onRails = 0;
    c->parkRel = rel;
    c->pos = v2d_add(b0, rel);                               // where the last move left it: a warp step behind
    s_w.time = t1;
    heat_cool_rails(&s_w, ci, 1.0e6);
    want = heat_ambient(BODY_MOON, b1, v2d_add(b1, rel), 0.0, 0);
    lit = heat_ambient(BODY_MOON, b1, v2d_add(b1, v2d_scale(up, 1.0e9)), 0.0, 0);   // far out, sunlit: the plain space value
    CHECK_MSG(want > lit * 1.3, "setup: the day side %.1f K should be well above sunlit space %.1f K", want, lit);
    CHECK_MSG(fabs((double)c->parts[0].temp - want) < 0.5, "parked on the Moon's day side: part %.2f K, ground at its place %.2f K (space %.2f K)", (double)c->parts[0].temp, want, lit);
}

// A rails craft that leaves a SOI inside one long warp step is cooled up to the crossing with the outside
// temperature at the craft's place AT the crossing (position and body position for the same instant).
TEST(sabfix_rails_craft_leaving_a_soi_cools_with_the_crossing_place) {
    Craft bp, cb;
    Craft *c;
    int ia, ib;
    double R = g_bodies[BODY_MOON].radius + 100000.0, vesc = sqrt(2.0 * g_bodies[BODY_MOON].gm / R);
    double t0, te, ts, want, got;
    Vec2d r, v;
    tf_ref2(&bp);
    ia = tf_spawn(&s_w, &bp);
    blueprint_spawn(&bp, &cb, 0.0, 77, 0);
    ib = world_add_craft(&s_w, &cb);
    s_w.active = ia;
    tf_place(&s_w, ib, BODY_MOON, 0.4, 100000.0, 0, 0.0, 1.001 * vesc);
    c = &s_w.crafts[ib];
    CHECK(world_put_on_rails(&s_w, c) && c->soi == BODY_MOON);
    rails_ready(c, 100.0f);
    t0 = s_w.time;
    te = orbit_time_to_radius(&c->orbit, t0, g_bodies[BODY_MOON].soi, 1);
    CHECK_MSG(te >= t0, "setup: the escape orbit never reaches the SOI edge");
    ts = te + 0.01;
    orbit_state_at(&c->orbit, ts, &r, &v);
    want = heat_ambient(BODY_MOON, body_pos(BODY_MOON, ts), v2d_add(body_pos(BODY_MOON, ts), r), 0.0, 1);
    s_w.time = ts + 3.0;                                      // 3 s past the crossing
    world_move_rails(&s_w, ib, t0);
    CHECK_MSG(c->soi == BODY_EARTH, "setup: the craft did not change SOI (now %d)", c->soi);
    got = (double)c->parts[0].temp;
    CHECK_MSG(fabs(got - want) < 0.3, "rails craft ends at %.2f K, the crossing-place ambient is %.2f K", got, want);
}
