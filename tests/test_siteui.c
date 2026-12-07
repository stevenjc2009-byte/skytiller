// test_siteui.c - the builder's CHANGE LAUNCH SITE screen without a screen (core/siteui.c), plus the three risk fixes
// that ride with it: dbg_pad_zone in sites mode, near_pad on a neighbouring berth, the 60 m craft budget.
// Every layout rule is a check of its own so a sabotage arm can break exactly one.
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "core/siteui.h"
#include "game/netplay_logic.h"
#include "game/debugmenu_net.h"
#include "sim/blueprint.h"
#include "sim/terrain.h"

#define SW 320.0f
#define SH 240.0f
#define GLYPH_W 6.0f   // the small font (gfx/font.h: 6x8)

static int overlap(const SuRect *a, const SuRect *b) {
    return a->x < b->x + b->w && b->x < a->x + a->w && a->y < b->y + b->h && b->y < a->y + a->h;
}
static int inside(const SuRect *r, float x0, float y0, float x1, float y1) {
    return r->x >= x0 && r->y >= y0 && r->x + r->w <= x1 && r->y + r->h <= y1;
}

// ---- bottom screen layout ----
TEST(siteui_controls_inside_the_screen) {
    int left, c;
    for (left = 0; left < 2; left++)
        for (c = 0; c < SU_CONTROLS; c++) {
            SuRect r;
            siteui_rect(c, left, &r);
            CHECK_MSG(inside(&r, 0.0f, 28.0f, SW, SH), "control %d left=%d at %.0f,%.0f %.0fx%.0f", c, left, r.x, r.y, r.w, r.h);
        }
    {
        SuRect f, n;
        siteui_joint_frame(&f);
        siteui_note_rect(&n);
        CHECK(inside(&f, 0.0f, 28.0f, SW, SH));
        CHECK(inside(&n, 0.0f, 28.0f, SW, SH));
    }
}

TEST(siteui_controls_do_not_overlap) {
    int left, a, b;
    for (left = 0; left < 2; left++)
        for (a = 0; a < SU_CONTROLS; a++)
            for (b = a + 1; b < SU_CONTROLS; b++) {
                SuRect ra, rb;
                siteui_rect(a, left, &ra);
                siteui_rect(b, left, &rb);
                CHECK_MSG(!overlap(&ra, &rb), "controls %d and %d overlap (left=%d)", a, b, left);
            }
}

TEST(siteui_note_and_frame_overlap_nothing_they_should_not) {
    SuRect f, n;
    int left, c;
    siteui_joint_frame(&f);
    siteui_note_rect(&n);
    CHECK(!overlap(&f, &n));
    for (left = 0; left < 2; left++)
        for (c = 0; c < SU_CONTROLS; c++) {
            SuRect r;
            siteui_rect(c, left, &r);
            CHECK(!overlap(&n, &r));
            if (c == 3 || c == 4) CHECK(inside(&r, f.x, f.y, f.x + f.w, f.y + f.h));   // the slot buttons sit in their frame
            else CHECK(!overlap(&f, &r));
        }
}

TEST(siteui_min_target_size) {
    int left, c;
    for (left = 0; left < 2; left++)
        for (c = 0; c < SU_CONTROLS; c++) {
            SuRect r;
            siteui_rect(c, left, &r);
            CHECK_MSG(r.w >= SU_MIN_TARGET && r.h >= SU_MIN_TARGET, "control %d is %.0fx%.0f", c, r.w, r.h);
        }
}

TEST(siteui_neighbours_are_not_touching) {
    // a thumb that misses by a pixel must land on a gap, not on the next row: 2 px at least between any two
    int a, b;
    for (a = 0; a < SU_CONTROLS; a++)
        for (b = a + 1; b < SU_CONTROLS; b++) {
            SuRect ra, rb, ga;
            siteui_rect(a, 0, &ra);
            siteui_rect(b, 0, &rb);
            ga = ra;
            ga.x -= 2.0f; ga.y -= 2.0f; ga.w += 4.0f; ga.h += 4.0f;
            CHECK_MSG(!overlap(&ga, &rb), "controls %d and %d closer than 2 px", a, b);
        }
}

TEST(siteui_hit_finds_each_control) {
    int left, c;
    for (left = 0; left < 2; left++)
        for (c = 0; c < SU_CONTROLS; c++) {
            SuRect r;
            siteui_rect(c, left, &r);
            CHECK(siteui_hit(r.x + r.w * 0.5f, r.y + r.h * 0.5f, left) == c);
            CHECK(siteui_hit(r.x + 0.5f, r.y + 0.5f, left) == c);
            CHECK(siteui_hit(r.x + r.w - 0.5f, r.y + r.h - 0.5f, left) == c);
            CHECK(siteui_hit(r.x - 1.0f, r.y + r.h * 0.5f, left) != c);
            CHECK(siteui_hit(r.x + r.w + 0.5f, r.y + r.h * 0.5f, left) != c);
        }
    CHECK(siteui_hit(5.0f, 5.0f, 0) == -1);
    CHECK(siteui_hit(160.0f, 238.0f, 0) == -1);
}

TEST(siteui_joint_pad_has_two_slot_buttons_between_them_nothing) {
    SuRect a, b;
    siteui_rect(3, 0, &a);
    siteui_rect(4, 0, &b);
    CHECK(a.x + a.w < b.x);    // A left of B, a gap between
    CHECK(a.y == b.y && a.h == b.h);
    CHECK(siteui_hit((a.x + a.w + b.x) * 0.5f, a.y + a.h * 0.5f, 0) == -1);   // between the two: nothing
    CHECK(siteui_hit(a.x - 20.0f, a.y + a.h * 0.5f, 0) == -1);                // the joint pad's label side: nothing
    // the three single pads are whole rows
    {
        int k;
        for (k = 0; k < 3; k++) {
            SuRect r;
            siteui_rect(k, 0, &r);
            CHECK(r.w >= 280.0f);
        }
    }
}

TEST(siteui_left_handed_swaps_ok_and_cancel_only) {
    SuRect okR, okL, caR, caL;
    int c;
    siteui_rect(SU_OK, 0, &okR);
    siteui_rect(SU_OK, 1, &okL);
    siteui_rect(SU_CANCEL, 0, &caR);
    siteui_rect(SU_CANCEL, 1, &caL);
    CHECK(okR.x > caR.x);          // right-handed: OK under the right thumb
    CHECK(okL.x < caL.x);          // left-handed: OK under the left thumb
    CHECK_NEAR(okL.x, SW - okR.x - okR.w, 0.01);
    CHECK_NEAR(caL.x, SW - caR.x - caR.w, 0.01);
    CHECK(okL.y == okR.y && okL.w == okR.w && okL.h == okR.h);
    for (c = 0; c < SU_OK; c++) {  // the berth rows do not move
        SuRect a, b;
        siteui_rect(c, 0, &a);
        siteui_rect(c, 1, &b);
        CHECK(a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h);
    }
    CHECK(siteui_hit(okL.x + 5.0f, okL.y + 5.0f, 1) == SU_OK);
    CHECK(siteui_hit(okL.x + 5.0f, okL.y + 5.0f, 0) == SU_CANCEL);
}

TEST(siteui_rect_out_of_range_is_empty) {
    SuRect r;
    siteui_rect(-1, 0, &r);
    CHECK(r.w == 0.0f && r.h == 0.0f);
    siteui_rect(SU_CONTROLS, 0, &r);
    CHECK(r.w == 0.0f && r.h == 0.0f);
}

// ---- the builder menu ----
TEST(siteui_menu_eight_rows_keep_the_old_geometry) {
    int k;
    for (k = 0; k < 8; k++) {
        SuRect r;
        siteui_menu_rect(k, 8, &r);
        CHECK(r.x == 85.0f && r.w == 150.0f && r.h == 22.0f);
        CHECK(r.y == 28.0f + 25.0f * (float)k);
    }
}

TEST(siteui_menu_nine_rows_fit_the_panel) {
    int k, rows;
    for (rows = 8; rows <= 9; rows++)
        for (k = 0; k < rows; k++) {
            SuRect r, nx;
            siteui_menu_rect(k, rows, &r);
            CHECK(r.h >= 22.0f && r.w == 150.0f);                       // never shrunk below the existing minimum
            CHECK(r.y >= 24.0f);                                        // under the title
            CHECK_MSG(r.y + r.h <= SU_MENU_PANEL_BOTTOM - 4.0f, "row %d of %d ends at %.0f", k, rows, r.y + r.h);
            if (k + 1 < rows) {
                siteui_menu_rect(k + 1, rows, &nx);
                CHECK_MSG(nx.y >= r.y + r.h + 1.0f, "rows %d and %d of %d touch", k, k + 1, rows);
            }
        }
}

// ---- state: single player ----
typedef struct { int claims, releases, lastSite, rest, relRest; } Fake;
static int fk_claim(void *u, int site) {
    Fake *f = u;
    if (f->rest > 0) { f->rest--; return 0; }
    f->claims++;
    f->lastSite = site;
    return 1;
}
static int fk_release(void *u) {
    Fake *f = u;
    if (f->relRest > 0) { f->relRest--; return 0; }
    f->releases++;
    return 1;
}
static SiteNet fk_net(Fake *f) {
    SiteNet n;
    memset(f, 0, sizeof *f);
    n.claim = fk_claim;
    n.release = fk_release;
    n.user = f;
    return n;
}

static void view_set(SiteView *v, int joined, int mySite, int mySlot) {
    memset(v, 0, sizeof *v);
    v->joined = joined;
    v->online = joined;
    v->mySite = mySite;
    v->mySlot = mySlot;
}
static void view_hold(SiteView *v, int berth, int player, const char *name) {
    v->holder[berth] = player;
    siteui_name_clean(v->name[berth], sizeof v->name[berth], name);   // the way game/builder_site.c copies them in
}

TEST(siteui_open_clamps_single_player_choice) {
    SiteUi u;
    siteui_open(&u, 0, 0, 0);
    CHECK(u.spSite == LAUNCHSITE_DEFAULT && u.spSlot == 0);
    siteui_open(&u, 0, 9, 1);
    CHECK(u.spSite == LAUNCHSITE_DEFAULT && u.spSlot == 0);   // slot 1 exists only on the joint pad
    siteui_open(&u, 0, 4, 1);
    CHECK(u.spSite == 4 && u.spSlot == 1 && u.entrySite == 4 && u.entrySlot == 1);
}

TEST(siteui_single_player_selects_freely) {
    SiteUi u;
    SiteView v;
    int b;
    view_set(&v, 0, 0, 0);
    siteui_open(&u, 0, 1, 0);
    for (b = 0; b < SU_BERTHS; b++) CHECK(siteui_selectable(&u, &v, b));
    CHECK(siteui_tap(&u, &v, 1, NULL) == SU_ACT_SELECT);
    CHECK(u.spSite == 2 && u.spSlot == 0);
    CHECK(siteui_tap(&u, &v, 2, NULL) == SU_ACT_SELECT);
    CHECK(u.spSite == 3 && u.spSlot == 0);
    CHECK(siteui_tap(&u, &v, 3, NULL) == SU_ACT_SELECT);
    CHECK(u.spSite == 4 && u.spSlot == 0);
    CHECK(siteui_tap(&u, &v, 4, NULL) == SU_ACT_SELECT);
    CHECK(u.spSite == 4 && u.spSlot == 1);
    CHECK(siteui_tap(&u, &v, 0, NULL) == SU_ACT_SELECT);
    CHECK(u.spSite == 1 && u.spSlot == 0);
    CHECK(siteui_my_berth(&u, &v) == 0);
    CHECK(siteui_tap(&u, &v, 4, NULL) == SU_ACT_SELECT);
    CHECK(siteui_my_berth(&u, &v) == 4);
    CHECK(siteui_state(&u, &v, 4) == SU_MINE && siteui_state(&u, &v, 0) == SU_FREE);
}

TEST(siteui_single_player_ok_and_cancel) {
    SiteUi u;
    SiteView v;
    view_set(&v, 0, 0, 0);
    siteui_open(&u, 0, 2, 0);
    siteui_tap(&u, &v, 4, NULL);
    CHECK(siteui_tap(&u, &v, SU_OK, NULL) == SU_ACT_CLOSE);
    CHECK(u.spSite == 4 && u.spSlot == 1);
    siteui_open(&u, 0, 2, 0);
    siteui_tap(&u, &v, 4, NULL);
    CHECK(siteui_tap(&u, &v, SU_CANCEL, NULL) == SU_ACT_CANCEL);
    CHECK(u.spSite == 2 && u.spSlot == 0);          // CANCEL puts the old choice back
    CHECK(siteui_update(&u, &v, NULL, 0.016f) == 1);   // and the screen may close at once
}

TEST(siteui_single_player_words) {
    SiteUi u;
    SiteView v;
    char t[40];
    view_set(&v, 0, 0, 0);
    siteui_open(&u, 0, 3, 0);
    siteui_row_text(&u, &v, 2, t, sizeof t);
    CHECK(strcmp(t, "SELECTED") == 0);
    siteui_row_text(&u, &v, 0, t, sizeof t);
    CHECK(t[0] == 0);
    siteui_note(&u, &v, t, sizeof t);
    CHECK(t[0] != 0);
}

// ---- state: online ----
TEST(siteui_online_not_joined_selects_nothing) {
    SiteUi u;
    SiteView v;
    Fake f;
    SiteNet n = fk_net(&f);
    char t[48];
    int b;
    view_set(&v, 0, 0, 0);
    siteui_open(&u, 1, 0, 0);
    for (b = 0; b < SU_BERTHS; b++) CHECK(!siteui_selectable(&u, &v, b));
    CHECK(siteui_tap(&u, &v, 1, &n) == SU_ACT_REFUSED);
    CHECK(f.claims == 0);
    siteui_note(&u, &v, t, sizeof t);
    CHECK(strstr(t, "NOT CONNECTED") != NULL);
}

TEST(siteui_taken_sites_are_unselectable) {
    SiteUi u;
    SiteView v;
    Fake f;
    SiteNet n = fk_net(&f);
    char t[48];
    view_set(&v, 1, 1, 0);
    view_hold(&v, 0, 3, "ME");
    view_hold(&v, 1, 7, "bob");
    view_hold(&v, 2, 8, "Al");
    siteui_open(&u, 1, 1, 0);
    CHECK(siteui_state(&u, &v, 0) == SU_MINE);
    CHECK(siteui_state(&u, &v, 1) == SU_TAKEN && siteui_state(&u, &v, 2) == SU_TAKEN);
    CHECK(!siteui_selectable(&u, &v, 1) && !siteui_selectable(&u, &v, 2));
    CHECK(siteui_selectable(&u, &v, 0));     // my own: a tap is allowed (and does nothing)
    CHECK(siteui_tap(&u, &v, 1, &n) == SU_ACT_REFUSED);
    CHECK(f.claims == 0);                    // a taken site is never even asked for
    siteui_note(&u, &v, t, sizeof t);
    CHECK_MSG(strcmp(t, "PAD 2 TAKEN BY BOB") == 0, "note is \"%s\"", t);
    siteui_row_text(&u, &v, 1, t, sizeof t);
    CHECK_MSG(strcmp(t, "TAKEN BY BOB") == 0, "row is \"%s\"", t);
}

TEST(siteui_taken_note_is_complete_for_the_longest_names) {
    SiteUi u;
    SiteView v;
    char t[64], nm[SU_NAME_LEN];
    view_set(&v, 1, 1, 0);
    siteui_name_clean(nm, sizeof nm, "ABCDEFGHIJKLMNOP");
    view_hold(&v, 3, 5, nm);                 // joint pad slot A held
    siteui_open(&u, 1, 1, 0);
    CHECK(siteui_tap(&u, &v, 3, NULL) == SU_ACT_REFUSED);
    siteui_note(&u, &v, t, sizeof t);
    CHECK_MSG(strncmp(t, "JOINT PAD TAKEN BY ABCDEFGHIJK", 30) == 0 && strlen(t) == 30, "note is \"%s\"", t);
}

TEST(siteui_free_site_sends_one_claim_and_waits_for_the_table) {
    SiteUi u;
    SiteView v;
    Fake f;
    SiteNet n = fk_net(&f);
    view_set(&v, 1, 1, 0);
    siteui_open(&u, 1, 1, 0);
    CHECK(siteui_tap(&u, &v, 2, &n) == SU_ACT_CLAIM);
    CHECK(f.claims == 1 && f.lastSite == 3);
    CHECK(siteui_tap(&u, &v, SU_OK, &n) == SU_ACT_NONE);   // OK waits for the answer
    CHECK(siteui_update(&u, &v, &n, 0.1f) == 0);
    CHECK(f.claims == 1);                                  // not sent twice
    CHECK(siteui_tap(&u, &v, SU_OK, &n) == SU_ACT_NONE);
    v.mySite = 3;                                          // the next table shows me on PAD 3
    siteui_update(&u, &v, &n, 0.1f);
    CHECK(siteui_my_berth(&u, &v) == 2);
    CHECK(siteui_tap(&u, &v, SU_OK, &n) == SU_ACT_CLOSE);
    CHECK(siteui_tap(&u, &v, 2, &n) == SU_ACT_NONE);       // already mine: nothing is sent
    CHECK(f.claims == 1);
}

TEST(siteui_claim_waits_out_the_rest_between_two) {
    SiteUi u;
    SiteView v;
    Fake f;
    SiteNet n = fk_net(&f);
    char t[48];
    view_set(&v, 1, 1, 0);
    siteui_open(&u, 1, 1, 0);
    f.rest = 2;
    CHECK(siteui_tap(&u, &v, 1, &n) == SU_ACT_CLAIM);
    CHECK(f.claims == 0 && u.want == 2);
    siteui_note(&u, &v, t, sizeof t);
    CHECK(strstr(t, "ASKING") != NULL);
    CHECK(siteui_tap(&u, &v, SU_OK, &n) == SU_ACT_NONE);   // not sent yet: OK waits
    siteui_update(&u, &v, &n, 0.3f);
    CHECK(f.claims == 0);
    siteui_update(&u, &v, &n, 0.3f);
    CHECK(f.claims == 1 && f.lastSite == 2 && u.want == 0);
}

TEST(siteui_claim_that_never_goes_out_is_given_up) {
    SiteUi u;
    SiteView v;
    Fake f;
    SiteNet n = fk_net(&f);
    char t[48];
    int i;
    view_set(&v, 1, 1, 0);
    siteui_open(&u, 1, 1, 0);
    f.rest = 1000;
    siteui_tap(&u, &v, 1, &n);
    for (i = 0; i < 5; i++) siteui_update(&u, &v, &n, 0.3f);
    CHECK(u.want == 0 && f.claims == 0);
    CHECK(siteui_tap(&u, &v, SU_OK, &n) == SU_ACT_CLOSE);   // nothing pending any more
    siteui_note(&u, &v, t, sizeof t);
    CHECK(strstr(t, "TAP AGAIN") != NULL);
}

TEST(siteui_unanswered_claim_is_forgotten) {
    SiteUi u;
    SiteView v;
    Fake f;
    SiteNet n = fk_net(&f);
    int i;
    view_set(&v, 1, 1, 0);
    siteui_open(&u, 1, 1, 0);
    siteui_tap(&u, &v, 1, &n);
    CHECK(u.waiting);
    for (i = 0; i < 30; i++) siteui_update(&u, &v, &n, 0.1f);
    CHECK(!u.waiting);
    CHECK(siteui_tap(&u, &v, SU_OK, &n) == SU_ACT_CLOSE);
}

TEST(siteui_denied_names_the_holder_and_stops_waiting) {
    SiteUi u;
    SiteView v;
    Fake f;
    SiteNet n = fk_net(&f);
    char t[64];
    view_set(&v, 1, 1, 0);
    siteui_open(&u, 1, 1, 0);
    siteui_tap(&u, &v, 1, &n);
    siteui_denied(&u, 2, 7, "bob");
    CHECK(!u.waiting && u.want == 0);
    siteui_note(&u, &v, t, sizeof t);
    CHECK_MSG(strcmp(t, "PAD 2 TAKEN BY BOB") == 0, "note is \"%s\"", t);
    CHECK(siteui_tap(&u, &v, SU_OK, &n) == SU_ACT_CLOSE);
    siteui_denied(&u, 3, 0, "");
    siteui_note(&u, &v, t, sizeof t);
    CHECK_MSG(strcmp(t, "PAD 3 IS TAKEN") == 0, "note is \"%s\"", t);
    siteui_denied(&u, 9, 0, NULL);
    siteui_note(&u, &v, t, sizeof t);
    CHECK_MSG(strcmp(t, "NO SUCH SITE") == 0, "note is \"%s\"", t);
    siteui_update(&u, &v, &n, 5.0f);   // it fades
    siteui_note(&u, &v, t, sizeof t);
    CHECK(strstr(t, "TAKEN") == NULL && strstr(t, "NO SUCH") == NULL);
}

TEST(siteui_joint_pad_first_free_space_rule) {
    SiteUi u;
    SiteView v;
    Fake f;
    SiteNet n = fk_net(&f);
    // I am on PAD 1; nobody on the joint pad: the relay gives me space A, B cannot be chosen
    view_set(&v, 1, 1, 0);
    siteui_open(&u, 1, 1, 0);
    CHECK(siteui_selectable(&u, &v, 3) && !siteui_selectable(&u, &v, 4));
    CHECK(siteui_tap(&u, &v, 4, &n) == SU_ACT_REFUSED && f.claims == 0);
    CHECK(siteui_tap(&u, &v, 3, &n) == SU_ACT_CLAIM && f.lastSite == 4);
    // someone has A: B is the free one now, A is taken
    view_hold(&v, 3, 5, "AMY");
    CHECK(!siteui_selectable(&u, &v, 3) && siteui_selectable(&u, &v, 4));
    // both taken: neither
    view_hold(&v, 4, 6, "CAL");
    CHECK(!siteui_selectable(&u, &v, 3) && !siteui_selectable(&u, &v, 4));
}

TEST(siteui_joint_pad_when_i_am_on_it) {
    SiteUi u;
    SiteView v;
    Fake f;
    SiteNet n = fk_net(&f);
    view_set(&v, 1, 4, 0);
    view_hold(&v, 3, 3, "ME");
    siteui_open(&u, 1, 4, 0);
    CHECK(siteui_my_berth(&u, &v) == 3);
    CHECK(siteui_state(&u, &v, 3) == SU_MINE && siteui_state(&u, &v, 4) == SU_FREE);
    CHECK(!siteui_selectable(&u, &v, 4));                   // the relay never moves me inside the pad
    CHECK(siteui_tap(&u, &v, 3, &n) == SU_ACT_NONE && f.claims == 0);
    CHECK(siteui_selectable(&u, &v, 0) && siteui_selectable(&u, &v, 1));   // leaving for a free pad is fine
    view_set(&v, 1, 4, 1);                                  // I am in space B
    view_hold(&v, 3, 5, "AMY");
    view_hold(&v, 4, 3, "ME");
    CHECK(siteui_my_berth(&u, &v) == 4 && siteui_state(&u, &v, 4) == SU_MINE && siteui_state(&u, &v, 3) == SU_TAKEN);
}

// ---- CANCEL online ----
TEST(siteui_cancel_claims_the_entry_site_back) {
    SiteUi u;
    SiteView v;
    Fake f;
    SiteNet n = fk_net(&f);
    view_set(&v, 1, 2, 0);
    siteui_open(&u, 1, 2, 0);
    siteui_tap(&u, &v, 2, &n);                    // asked for PAD 3
    v.mySite = 3;
    siteui_update(&u, &v, &n, 0.1f);
    f.claims = 0;
    CHECK(siteui_tap(&u, &v, SU_CANCEL, &n) == SU_ACT_CANCEL);
    CHECK(siteui_update(&u, &v, &n, 0.1f) == 0);
    CHECK(f.claims == 1 && f.lastSite == 2 && f.releases == 0);   // PAD 2 asked for again, never a plain release
    CHECK(siteui_update(&u, &v, &n, 0.1f) == 0 && f.claims == 1);
    v.mySite = 2;
    CHECK(siteui_update(&u, &v, &n, 0.1f) == 1);   // back: the screen closes
}

TEST(siteui_cancel_with_nothing_changed_closes_at_once) {
    SiteUi u;
    SiteView v;
    Fake f;
    SiteNet n = fk_net(&f);
    view_set(&v, 1, 2, 0);
    siteui_open(&u, 1, 2, 0);
    siteui_tap(&u, &v, SU_CANCEL, &n);
    CHECK(siteui_update(&u, &v, &n, 0.016f) == 1);
    CHECK(f.claims == 0 && f.releases == 0);
}

TEST(siteui_cancel_from_no_site_releases) {
    SiteUi u;
    SiteView v;
    Fake f;
    SiteNet n = fk_net(&f);
    view_set(&v, 1, 0, 0);
    siteui_open(&u, 1, 0, 0);
    siteui_tap(&u, &v, 0, &n);
    v.mySite = 1;
    siteui_update(&u, &v, &n, 0.1f);
    f.claims = 0;
    siteui_tap(&u, &v, SU_CANCEL, &n);
    CHECK(siteui_update(&u, &v, &n, 0.1f) == 0);
    CHECK(f.releases == 1 && f.claims == 0);
    v.mySite = 0;
    CHECK(siteui_update(&u, &v, &n, 0.1f) == 1);
}

TEST(siteui_cancel_gives_up_when_nothing_comes_back) {
    SiteUi u;
    SiteView v;
    Fake f;
    SiteNet n = fk_net(&f);
    int i, done = 0;
    view_set(&v, 1, 3, 0);
    siteui_open(&u, 1, 2, 0);
    siteui_tap(&u, &v, SU_CANCEL, &n);
    for (i = 0; i < 40 && !done; i++) done = siteui_update(&u, &v, &n, 0.1f);
    CHECK(done && i <= 20);                         // 1.5 s, not forever
}

TEST(siteui_cancel_stops_if_the_old_site_was_taken) {
    SiteUi u;
    SiteView v;
    Fake f;
    SiteNet n = fk_net(&f);
    view_set(&v, 1, 3, 0);
    siteui_open(&u, 1, 2, 0);
    siteui_tap(&u, &v, SU_CANCEL, &n);
    siteui_update(&u, &v, &n, 0.1f);
    siteui_denied(&u, 2, 9, "ZED");                  // somebody took PAD 2 meanwhile
    CHECK(siteui_update(&u, &v, &n, 0.1f) == 1);     // stay where I am, close
}

TEST(siteui_cancel_waits_for_a_claim_on_its_way) {
    SiteUi u;
    SiteView v;
    Fake f;
    SiteNet n = fk_net(&f);
    view_set(&v, 1, 2, 0);
    siteui_open(&u, 1, 2, 0);
    siteui_tap(&u, &v, 0, &n);                       // asked for PAD 1
    siteui_tap(&u, &v, SU_CANCEL, &n);
    f.claims = 0;
    CHECK(siteui_update(&u, &v, &n, 0.1f) == 0 && f.claims == 0);   // the first claim lands first
    v.mySite = 1;
    siteui_update(&u, &v, &n, 0.1f);                 // table shows PAD 1: waiting over, put PAD 2 back
    CHECK(f.claims == 1 && f.lastSite == 2);
}

TEST(siteui_cancel_not_connected_closes) {
    SiteUi u;
    SiteView v;
    Fake f;
    SiteNet n = fk_net(&f);
    view_set(&v, 0, 0, 0);
    siteui_open(&u, 1, 2, 0);
    siteui_tap(&u, &v, SU_CANCEL, &n);
    CHECK(siteui_update(&u, &v, &n, 0.1f) == 1);
}

TEST(siteui_cancel_retries_a_held_back_claim) {
    SiteUi u;
    SiteView v;
    Fake f;
    SiteNet n = fk_net(&f);
    view_set(&v, 1, 3, 0);
    siteui_open(&u, 1, 2, 0);
    siteui_tap(&u, &v, SU_CANCEL, &n);
    f.rest = 1;                                      // the relay's rest holds the first one back
    siteui_update(&u, &v, &n, 0.1f);
    CHECK(f.claims == 0);
    siteui_update(&u, &v, &n, 0.1f);
    CHECK(f.claims == 1 && f.lastSite == 2);
}

TEST(siteui_nothing_taps_while_cancelling) {
    SiteUi u;
    SiteView v;
    Fake f;
    SiteNet n = fk_net(&f);
    view_set(&v, 1, 3, 0);
    siteui_open(&u, 1, 2, 0);
    siteui_tap(&u, &v, SU_CANCEL, &n);
    CHECK(siteui_tap(&u, &v, 0, &n) == SU_ACT_NONE);
    CHECK(siteui_tap(&u, &v, SU_OK, &n) == SU_ACT_NONE);
    CHECK(siteui_tap(&u, &v, -1, &n) == SU_ACT_NONE && siteui_tap(&u, &v, 99, &n) == SU_ACT_NONE);
}

// ---- words ----
TEST(siteui_name_clean_keeps_only_safe_letters) {
    char o[12];
    siteui_name_clean(o, sizeof o, "bob<3>");
    CHECK(strcmp(o, "BOB3") == 0);
    siteui_name_clean(o, sizeof o, "a very very long name");
    CHECK(strlen(o) == 11);
    siteui_name_clean(o, sizeof o, NULL);
    CHECK(o[0] == 0);
    siteui_name_clean(o, 1, "x");
    CHECK(o[0] == 0);
}

TEST(siteui_unknown_name_reads_someone) {
    SiteView v;
    view_set(&v, 1, 1, 0);
    v.holder[1] = 4;
    CHECK(strcmp(siteui_row_name(&v, 1), "SOMEONE") == 0);
    CHECK(strcmp(siteui_row_name(&v, 99), "SOMEONE") == 0);
}

TEST(siteui_texts_fit_where_they_are_drawn) {
    SiteUi u;
    SiteView v;
    char t[64], nm[SU_NAME_LEN];
    int b;
    siteui_name_clean(nm, sizeof nm, "ABCDEFGHIJKLMNOP");
    view_set(&v, 1, 1, 0);
    for (b = 1; b < SU_BERTHS; b++) view_hold(&v, b, 10 + b, nm);
    siteui_open(&u, 1, 1, 0);
    for (b = 0; b < SU_BERTHS; b++) {
        SuRect r;
        float room;
        siteui_rect(b, 0, &r);
        room = b < 3 ? r.w - 70.0f : r.w - 8.0f;   // row: the name of the site takes 70 px from the left; slot: a line of its own
        siteui_row_text(&u, &v, b, t, sizeof t);
        if (b >= 3) snprintf(t, sizeof t, "%s", siteui_row_name(&v, b));   // slot buttons draw the name alone
        CHECK_MSG((float)strlen(t) * GLYPH_W <= room, "berth %d text \"%s\" is %.0f px, room %.0f", b, t, (float)strlen(t) * GLYPH_W, room);
    }
    {
        SuRect n;
        siteui_note_rect(&n);
        siteui_denied(&u, 4, 5, nm);
        siteui_note(&u, &v, t, sizeof t);
        CHECK((float)strlen(t) * GLYPH_W <= n.w);
        siteui_open(&u, 1, 1, 0);
        siteui_tap(&u, &v, 4, NULL);               // joint pad slot B while I am off it and A is free
        siteui_note(&u, &v, t, sizeof t);
        CHECK_MSG((float)strlen(t) * GLYPH_W <= n.w, "note \"%s\" too long", t);
        view_set(&v, 0, 0, 0);
        siteui_open(&u, 1, 0, 0);
        siteui_note(&u, &v, t, sizeof t);
        CHECK((float)strlen(t) * GLYPH_W <= n.w);
        siteui_open(&u, 0, 1, 0);
        siteui_note(&u, &v, t, sizeof t);
        CHECK((float)strlen(t) * GLYPH_W <= n.w);
    }
}

// ---- top screen preview ----
TEST(siteui_strip_fits_the_top_screen) {
    static const float heights[] = { 5.0f, 20.0f, 95.0f, 96.0f, 150.0f, 250.0f, 380.0f };
    unsigned i;
    int b;
    for (i = 0; i < sizeof heights / sizeof heights[0]; i++) {
        SiteStrip s;
        siteui_strip(heights[i], &s);
        CHECK(s.scale > 0.0f && s.scale <= SU_STRIP_SCALE + 1e-6f);
        CHECK_MSG(heights[i] * s.scale <= SU_STRIP_MAX_H + 0.01f, "craft %.0f m tall draws %.1f px", (double)heights[i], (double)(heights[i] * s.scale));
        CHECK_NEAR(s.slabW, LAUNCHSITE_CRAFT_WIDTH * (double)s.scale, 0.01);
        for (b = 0; b < SU_BERTHS; b++) {
            CHECK(s.x[b] - s.slabW * 0.5f >= 0.0f && s.x[b] + s.slabW * 0.5f <= 400.0f);
            if (b) CHECK_NEAR(s.x[b] - s.x[b - 1], LAUNCHSITE_PITCH * (double)s.scale, 0.01);   // true to scale: 100 m apart
            if (b) CHECK(s.x[b] - s.slabW * 0.5f > s.x[b - 1] + s.slabW * 0.5f);   // the 40 m gap shows between slabs
        }
        CHECK_NEAR(s.x[2], 200.0f, 0.01);
    }
}

TEST(siteui_too_wide_is_over_the_craft_budget) {
    CHECK(!siteui_too_wide(0.0f));
    CHECK(!siteui_too_wide(59.9f));
    CHECK(!siteui_too_wide(60.0f));
    CHECK(!siteui_too_wide(60.005f));   // float noise in the measuring
    CHECK(siteui_too_wide(60.5f));
    CHECK(siteui_too_wide(120.0f));
}

// ---- risk (a): debug menu pad zone in sites mode ----
TEST(siteui_pad_zone_covers_the_joint_pad_in_sites_mode) {
    const double R = g_bodies[BODY_EARTH].radius;
    int b;
    terrain_set_sites(1);
    for (b = 0; b < LAUNCHSITE_BERTHS; b++) CHECK(dbg_pad_zone(BODY_EARTH, terrain_pad_angle(b)));
    // berth 4's flat ground ends 40 m past its centre, its blend 200 m after that: 240 m
    CHECK_MSG(dbg_pad_zone(BODY_EARTH, terrain_pad_angle(4) + 240.0 / R), "the blend after the last berth is not in the zone");
    CHECK(dbg_pad_zone(BODY_EARTH, TERRAIN_PAD_ANGLE - 1000.0 / R));   // the runway before berth 0 is as before
    CHECK(!dbg_pad_zone(BODY_EARTH, terrain_pad_angle(4) + 2000.0 / R));
    terrain_set_pads(1);
    // the old four-pad ground keeps its zone
    CHECK(dbg_pad_zone(BODY_EARTH, terrain_pad_angle(TERRAIN_MAX_PADS - 1) + 250.0 / R));
    CHECK(!dbg_pad_zone(BODY_EARTH, terrain_pad_angle(TERRAIN_MAX_PADS - 1) + 2000.0 / R));
}

// ---- risk (b): a tall rocket on the neighbouring berth does not read PAD BLOCKED ----
static void on_berth(Craft *c, int berth, float halfExtent) {
    Craft bp;
    memset(c, 0, sizeof *c);
    tf_ref2(&bp);
    blueprint_spawn(&bp, c, 0.0, 1, berth);
    c->halfExtent = halfExtent;
}

TEST(siteui_tall_neighbour_does_not_block_my_berth) {
    static World w;
    static Craft mine, other;
    double tall;
    world_init(&w);
    terrain_set_sites(1);
    w.net.player = 1;
    on_berth(&mine, 0, 30.0f);
    on_berth(&other, 1, 30.0f);
    other.remote = 2;
    for (tall = 30.0; tall <= 400.0; tall += 10.0) {
        other.halfExtent = (float)tall;           // rockets of any height standing 100 m along
        w.crafts[0] = other;
        w.crafts[0].alive = 1;
        CHECK_MSG(npl_pad_state(&w, &mine) == NPL_PAD_FREE, "a %.0f m half-size craft on the next berth blocks mine", tall);
        CHECK(npl_pad_taker(&w, &mine) == 0);
    }
    // the same craft on MY berth does block
    on_berth(&other, 0, 30.0f);
    other.remote = 2;
    w.crafts[0] = other;
    w.crafts[0].alive = 1;
    CHECK(npl_pad_state(&w, &mine) == NPL_PAD_TAKEN && npl_pad_taker(&w, &mine) == 2);
    // a tall one standing straight above mine (up the same line) is in the way
    on_berth(&other, 0, 60.0f);
    other.remote = 2;
    other.pos = v2d_add(mine.pos, v2d_scale(v2d_norm(v2d_sub(mine.pos, body_pos(BODY_EARTH, w.time))), 95.0));
    w.crafts[0] = other;
    w.crafts[0].alive = 1;
    CHECK(npl_pad_state(&w, &mine) == NPL_PAD_TAKEN);
    // and so does one 40 m away (the relay's own rule: 40 m round a fresh craft)
    on_berth(&other, 0, 5.0f);
    other.remote = 2;
    other.pos = v2d_add(mine.pos, v2d_scale(v2d_norm(mine.pos), 35.0));
    w.crafts[0] = other;
    w.crafts[0].alive = 1;
    CHECK(npl_pad_state(&w, &mine) == NPL_PAD_TAKEN);
    w.crafts[0].alive = 0;
    terrain_set_pads(1);
}

TEST(siteui_clearing_my_berth_keeps_my_craft_on_the_next_one) {
    static World w;
    static Craft mine, next;
    world_init(&w);
    terrain_set_sites(1);
    w.net.player = 1;
    on_berth(&mine, 0, 30.0f);
    on_berth(&next, 1, 90.0f);                    // my other (tall) craft on the neighbouring berth
    w.crafts[0] = next;
    w.crafts[0].alive = 1;
    npl_pad_clear(&w, &mine);
    CHECK(w.crafts[0].alive);
    on_berth(&next, 0, 30.0f);                    // one on my own berth is taken away
    w.crafts[1] = next;
    w.crafts[1].alive = 1;
    npl_pad_clear(&w, &mine);
    CHECK(!w.crafts[1].alive && w.crafts[0].alive);
    w.crafts[0].alive = 0;
    terrain_set_pads(1);
}
