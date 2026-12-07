// test_mpclient_aumpg.c - game-side multiplayer client checks (agent -aumpg): the TEAM panel's BACK button when
// the session is not joined, and tall rockets on neighbouring launch-site berths (PAD BLOCKED).
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "game/builder_site_act.h"
#include "game/netteam_geom.h"
#include "net/net_sync.h"
#include "game/netplay_logic.h"
#include "sim/blueprint.h"
#include "sim/terrain.h"

// What netteam_show does with a page (netteam.c): a page is refused while the session is not joined.
static int show_result(int current, int want, int joined) {
    return (want && !joined) ? current : want;
}

TEST(mpclient_team_back_never_leaves_the_panel_stuck) {
    static const int pages[] = { NTM_MAIN, NTM_SAY, NTM_RACE };
    int p, joined;
    for (p = 0; p < 3; p++) {
        for (joined = 0; joined <= 1; joined++) {
            int to = show_result(pages[p], ntg_back_target(pages[p], joined), joined);
            if (!joined) CHECK_MSG(to == NTM_CLOSED, "page %d, not joined: BACK leaves page %d", pages[p], to);
            else if (pages[p] == NTM_MAIN) CHECK(to == NTM_CLOSED);
            else CHECK_MSG(to == NTM_MAIN, "page %d, joined: BACK goes to page %d", pages[p], to);
        }
    }
}

// A rocket of `half` m half size whose centre of mass stands `up` m above the pad of `berth`.
static void rocket_on(Craft *c, int berth, float half, double up) {
    Craft bp;
    memset(c, 0, sizeof *c);
    tf_ref2(&bp);
    blueprint_spawn(&bp, c, 0.0, 1, berth);
    c->halfExtent = half;
    c->pos = v2d_add(c->pos, v2d_scale(v2d_norm(v2d_sub(c->pos, body_pos(c->soi, 0.0))), up));   // straight up
}

// The relay's own rule, from the client's side: a 120 m rocket (half size 60) on berth A never makes berth B read
// PAD BLOCKED, for either direction, whatever height its centre of mass has, and it does block its own berth.
TEST(mpclient_tall_rocket_on_one_berth_never_blocks_the_other) {
    static World w;
    static Craft mine, other;
    int a, b, k;
    world_init(&w);
    terrain_set_sites(1);
    w.net.player = 1;
    for (a = 0; a < 5; a++) {
        for (b = 0; b < 5; b++) {
            for (k = 0; k < 4; k++) {
                double up = 15.0 * k;                       // 0..45 m: COM of a 120 m rocket is about mid height
                rocket_on(&mine, b, 10.0f, 0.0);
                rocket_on(&other, a, 60.0f, up);
                other.remote = 2;
                other.alive = 1;
                w.crafts[0] = other;
                if (a == b) {
                    CHECK_MSG(npl_pad_state(&w, &mine) == NPL_PAD_TAKEN, "rocket on my own berth %d (COM +%.0f) not seen", b, up);
                } else {
                    CHECK_MSG(npl_pad_state(&w, &mine) == NPL_PAD_FREE,
                              "120 m rocket on berth %d (COM +%.0f) blocks berth %d", a, up, b);
                    CHECK(npl_pad_taker(&w, &mine) == 0);
                }
            }
        }
    }
    w.crafts[0].alive = 0;
    terrain_set_pads(1);
}

// netplay.c spawn_on_pad: the pad-blocked check applies to a joined player on ANY berth, berth 0 included;
// only "no launch site yet" (-1) and "not joined" skip it.
TEST(mpclient_pad_check_applies_on_every_berth_not_off_site) {
    int b;
    for (b = 0; b < 5; b++) CHECK_MSG(npl_on_site(1, b), "joined on berth %d is not checked", b);
    CHECK(!npl_on_site(1, -1));
    for (b = -1; b < 5; b++) CHECK(!npl_on_site(0, b));
}

// netplay_notices: a relay that refuses the re-join (NS_REFUSED) is not "lost, trying" - it will never retry.
TEST(mpclient_link_refused_is_not_lost) {
    CHECK(npl_link(NS_ON) == NPL_LINK_UP);
    CHECK(npl_link(NS_LOST) == NPL_LINK_LOST);
    CHECK(npl_link(NS_JOINING) == NPL_LINK_LOST);
    CHECK(npl_link(NS_REFUSED) == NPL_LINK_REFUSED);
}

// builder_site.c: SELECT sets the site, CANCEL restores the old one only in single player, OK closes.
TEST(mpclient_site_screen_actions) {
    int on;
    for (on = 0; on <= 1; on++) {
        CHECK(bsa_decide(SU_ACT_SELECT, on) == BSA_SET_SITE);
        CHECK(bsa_decide(SU_ACT_CLOSE, on) == BSA_CLOSE);
        CHECK(bsa_decide(SU_ACT_NONE, on) == BSA_NONE);
        CHECK(bsa_decide(SU_ACT_CLAIM, on) == BSA_NONE);
        CHECK(bsa_decide(SU_ACT_REFUSED, on) == BSA_NONE);
    }
    CHECK(bsa_decide(SU_ACT_CANCEL, 0) == BSA_RESTORE_SITE);
    CHECK(bsa_decide(SU_ACT_CANCEL, 1) == BSA_NONE);
}
