// test_ui4.c - the three UI hooks of protocol 4 (2026-12-07): TYPE... on the TEAM MESSAGES page (layout, what a
// cancelled / empty keyboard sends), typed messages arriving, and KEEP on another player's craft from the map's
// ship pop-up (which crafts get which buttons, where the buttons sit).
#include <string.h>
#include "t.h"
#include "net/net_craft.h"
#include "net/net_relay_int.h"
#include "net/net_sync_int.h"
#include "test_net_relay_util.h"
#include "test_net_sync_util.h"
#include "test_net_meet_util.h"
#include "core/uiopt.h"
#include "sim/bodies.h"
#include "sim/debris_class.h"
#include "sim/remote.h"
#include "../source/game/netteam_geom.h"
#include "../source/game/netteam_type.h"
#include "../source/game/mapview_shipbtn.h"

// ---- TEAM MESSAGES page layout ----

// Where a button really is: BACK and TYPE... are mirrored in left-handed play (netteam_draw.c left_of), the
// 12 quick messages are not.
static NtgRect placed(NtgRect r, int mirror) {
    if (mirror) r.x = uiopt_mx(r.x, r.w);
    return r;
}

static int overlap(NtgRect a, NtgRect b) {
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

static int on_screen(NtgRect r) { return r.x >= 0.0f && r.y >= 0.0f && r.x + r.w <= 320.0f && r.y + r.h <= 240.0f; }

// Bad pairs on the MESSAGES page in one hand: 12 quick messages + TYPE... + BACK.
static int page_faults(int leftHand) {
    NtgRect all[NET_SAY_COUNT + 2];
    int i, j, bad = 0;
    uiopt_set(leftHand, 0, 0);
    for (i = 0; i < NET_SAY_COUNT; i++) all[i] = placed(ntg_say(i), 0);
    all[NET_SAY_COUNT] = placed(ntg_type(), 1);
    all[NET_SAY_COUNT + 1] = placed(ntg_back(1), 1);
    for (i = 0; i < NET_SAY_COUNT + 2; i++) {
        if (!on_screen(all[i])) bad++;
        for (j = i + 1; j < NET_SAY_COUNT + 2; j++) bad += overlap(all[i], all[j]);
    }
    uiopt_set(0, 0, 0);
    return bad;
}

TEST(ui4_say_page_no_overlap_either_hand) {
    CHECK_MSG(page_faults(0) == 0, "%d faults, right hand", page_faults(0));
    CHECK_MSG(page_faults(1) == 0, "%d faults, left hand", page_faults(1));
}

TEST(ui4_type_button_is_a_fat_target) {
    NtgRect type = ntg_type(), back = ntg_back(1), say = ntg_say(0);
    CHECK(type.w >= say.w && type.h >= say.h);              // at least a quick-message button
    CHECK(back.w >= say.w && back.h >= say.h);              // BACK stays big too when it shares the row
    CHECK(type.w >= 100.0f && type.h >= 36.0f);
    CHECK(type.y >= ntg_say(NET_SAY_COUNT - 1).y + NTG_SAY_H);   // below the last quick message
    CHECK(ntg_back(0).w == 300.0f && ntg_back(0).y == ntg_back(1).y);   // the other pages keep the wide BACK
}

TEST(ui4_say_buttons_unmoved) {   // the quick messages stay exactly where they were
    int i;
    for (i = 0; i < NET_SAY_COUNT; i++) {
        NtgRect r = ntg_say(i);
        CHECK(r.x == 10.0f + (float)(i % 3) * 101.0f && r.y == 28.0f + (float)(i / 3) * 42.0f && r.w == 98.0f && r.h == 38.0f);
    }
}

// ---- typed message: what the keyboard result does ----

static int all_said(NtSim *n, int k, int from, const char *want) {
    char got[NET_SAYTEXT_LEN + 1];
    int f, hit = 0;
    while (netsync_said_text(n->s[k], &f, got)) hit |= f == from && strcmp(got, want) == 0;
    return hit;
}

static int said_any(NtSim *n, int k) {
    char got[NET_SAYTEXT_LEN + 1];
    int f, c = 0;
    while (netsync_said_text(n->s[k], &f, got)) c++;
    return c;
}

TEST(ui4_type_sends_cleaned_text) {
    NtSim *n = nt_newk(2, 40, 10, 0, 931);
    char shown[NET_SAYTEXT_LEN + 1];
    CHECK(ntt_submit(n->s[0], 1, "hi", shown) == NTT_FAILED);        // not joined: nothing leaves
    CHECK(nt_join(n));
    CHECK(ntt_submit(n->s[0], 1, "  meet   at the MOON  ", shown) == NTT_SENT);
    CHECK(strcmp(shown, "MEET AT THE MOON") == 0);
    nt_run(n, 1.0);
    CHECK(all_said(n, 1, 1, "MEET AT THE MOON"));
    nt_free(n);
}

TEST(ui4_type_cancel_or_empty_sends_nothing) {
    NtSim *n = nt_newk(2, 40, 10, 0, 932);
    char shown[NET_SAYTEXT_LEN + 1];
    CHECK(nt_join(n));
    CHECK(ntt_submit(n->s[0], 0, "hello", shown) == NTT_NOTHING && shown[0] == 0);   // CANCEL (text left in the box)
    CHECK(ntt_submit(n->s[0], 1, "", shown) == NTT_NOTHING);
    CHECK(ntt_submit(n->s[0], 1, "    ", shown) == NTT_NOTHING);
    CHECK(ntt_submit(n->s[0], 1, "\x01\x02\xc3\xa9", shown) == NTT_NOTHING);          // nothing printable is left
    CHECK(ntt_submit(n->s[0], 1, NULL, shown) == NTT_NOTHING);
    nt_run(n, 1.5);
    CHECK(said_any(n, 1) == 0);
    // none of that used the 2 s rest: a real message goes at once
    CHECK(ntt_submit(n->s[0], 1, "ok", shown) == NTT_SENT);
    nt_free(n);
}

TEST(ui4_type_in_the_rest_is_reported) {
    NtSim *n = nt_newk(2, 40, 10, 0, 933);
    char shown[NET_SAYTEXT_LEN + 1];
    CHECK(nt_join(n));
    CHECK(ntt_submit(n->s[0], 1, "one", shown) == NTT_SENT);
    CHECK(ntt_submit(n->s[0], 1, "two", shown) == NTT_FAILED && shown[0] == 0);     // 2 s rest: told, not lost silently
    nt_run(n, 2.5);
    CHECK(ntt_submit(n->s[0], 1, "three", shown) == NTT_SENT);
    nt_free(n);
}

// ---- KEEP from the map's ship pop-up ----

static void craft(World *w, int i, int kind, int remote) {
    Craft *c = &w->crafts[i];
    memset(c, 0, sizeof *c);
    c->alive = 1;
    c->kind = kind;
    c->remote = remote;
    c->uid = 100 + i;
    c->soi = 0;
}

static World *fresh(void) {
    static World w;
    memset(&w, 0, sizeof w);
    w.active = 0;
    craft(&w, 0, CRAFT_ROCKET, 0);       // the ship flown now
    return &w;
}

TEST(ui4_ship_popup_buttons_by_craft) {
    World *w = fresh();
    craft(w, 1, CRAFT_ROCKET, 0);        // my other ship
    craft(w, 2, CRAFT_DEBRIS, 0);        // my debris
    craft(w, 3, CRAFT_ROCKET, 2);        // Bob's ship
    craft(w, 4, CRAFT_DEBRIS, 2);        // Bob's debris
    craft(w, 5, CRAFT_ASTRONAUT, 2);     // Bob's astronaut
    craft(w, 6, CRAFT_ASTRONAUT, 0);     // my astronaut
    w->crafts[6].kind = CRAFT_ASTRONAUT;
    CHECK(!mvsb_ok(w, 0));               // the one flown now has no pop-up
    CHECK(mvsb_ok(w, 1) && mvsb_has_control(w, 1) && mvsb_has_keep(w, 1) && mvsb_height(w, 1) == MVSB_PH_KEEP);
    CHECK(mvsb_ok(w, 2) && !mvsb_has_control(w, 2) && mvsb_has_keep(w, 2) && mvsb_height(w, 2) == MVSB_PH);
    CHECK(mvsb_ok(w, 3) && !mvsb_has_control(w, 3) && mvsb_has_keep(w, 3) && mvsb_height(w, 3) == MVSB_PH);
    CHECK(mvsb_ok(w, 4) && !mvsb_has_control(w, 4) && mvsb_has_keep(w, 4));
    CHECK(!mvsb_ok(w, 5));               // another player's astronaut: nothing to keep, nothing to take
    CHECK(mvsb_ok(w, 6) && mvsb_has_control(w, 6) && !mvsb_has_keep(w, 6));
    w->crafts[3].alive = 0;
    CHECK(!mvsb_ok(w, 3));               // gone
}

TEST(ui4_ship_popup_buttons_fit_and_do_not_overlap) {
    World *w = fresh();
    int i;
    craft(w, 1, CRAFT_ROCKET, 0);
    craft(w, 2, CRAFT_DEBRIS, 0);
    craft(w, 3, CRAFT_ROCKET, 2);
    craft(w, 4, CRAFT_DEBRIS, 3);
    for (i = 1; i <= 4; i++) {
        float h = mvsb_height(w, i);
        NtgRect keep = { MVSB_BTN_DX, mvsb_keep_y(w, i), MVSB_PW - 2.0f * MVSB_BTN_DX, MVSB_BTN_H };
        NtgRect ctl = { MVSB_BTN_DX, MVSB_CONTROL_Y, MVSB_PW - 2.0f * MVSB_BTN_DX, MVSB_BTN_H };
        CHECK_MSG(keep.y >= 14.0f && keep.y + keep.h <= h && keep.x + keep.w <= MVSB_PW, "craft %d: KEEP outside the pop-up", i);
        CHECK_MSG(keep.w >= 90.0f && keep.h >= 22.0f, "craft %d: KEEP too small", i);
        if (mvsb_has_control(w, i)) {
            CHECK_MSG(ctl.y + ctl.h <= h && !overlap(ctl, keep), "craft %d: CONTROL and KEEP overlap", i);
        }
    }
}

// KEEP asked of another console really changes it there and everywhere (the pop-up's call).
TEST(ui4_popup_keep_reaches_owner) {
    static Craft bp;
    NtSim *n = nt_newk(2, 40, 10, 0, 934);
    int u0, i;
    nm_ship(&bp, 1);
    CHECK(nt_join(n));
    u0 = n->w[0]->crafts[nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5)].uid;
    nt_orbit(n, 1, &bp, BODY_EARTH, 1.4, 4e5);
    CHECK(nt_know(n, 2));
    i = world_find_uid(n->w[1], u0);
    CHECK(i >= 0 && n->w[1]->crafts[i].remote && mvsb_ok(n->w[1], i));        // Bob sees Ann's ship with a KEEP button
    CHECK(!craft_kept(&n->w[1]->crafts[i]));
    CHECK(netsync_keep(n->s[1], (uint32_t)n->w[1]->crafts[i].uid, !craft_kept(&n->w[1]->crafts[i])) == 1);
    nt_run(n, 3.0);
    CHECK(craft_kept(&n->w[0]->crafts[world_find_uid(n->w[0], u0)]));          // Ann's console set it
    i = world_find_uid(n->w[1], u0);
    CHECK(craft_kept(&n->w[1]->crafts[i]));                                     // and Bob's button now reads UNKEEP
    nt_free(n);
}

// ---- typed message arriving (netteam_frame's loop) ----

TEST(ui4_news_line_names_the_sender) {
    static const char *const names[NET_PLAYERS + 1] = { "", "ANN", "BOB", "CY", "DEE" };
    NtSim *n = nt_newk(3, 40, 10, 0, 935);
    char b[40], shown[NET_SAYTEXT_LEN + 1];
    int from = 0;
    CHECK(nt_join(n));
    CHECK(ntt_news(n->s[1], names, b, sizeof b, &from) == 0);              // nothing yet
    CHECK(ntt_submit(n->s[0], 1, " meet at  the moon please, thank you", shown) == NTT_SENT);
    nt_run(n, 1.0);
    CHECK(ntt_news(n->s[1], names, b, sizeof b, &from) == 1 && from == 1);
    CHECK_MSG(strcmp(b, "ANN: MEET AT THE MOON PLEASE,") == 0, "got '%s'", b);
    CHECK(strlen(b) < 40);                                                   // fits the one line of the TEAM panel
    CHECK(ntt_news(n->s[1], names, b, sizeof b, &from) == 0);              // each only once
    CHECK(ntt_news(n->s[2], names, b, sizeof b, &from) == 1 && strcmp(b, "ANN: MEET AT THE MOON PLEASE,") == 0);
    CHECK(ntt_news(n->s[0], names, b, sizeof b, &from) == 0);              // not back to the sender
    nt_run(n, 2.5);
    CHECK(ntt_submit(n->s[1], 1, "ok", shown) == NTT_SENT);                // another sender: his own name
    nt_run(n, 1.0);
    CHECK(ntt_news(n->s[0], names, b, sizeof b, &from) == 1 && from == 2 && strcmp(b, "BOB: OK") == 0);
    nt_free(n);
}
