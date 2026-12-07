// test_net_audit_unet.c - regression tests from the multiplayer audit (agent aunet, 2026-12-07).
// Each test says which fault it pins. Red before the fix, green after (see the vault entry).
#include <math.h>
#include <string.h>
#include "t.h"
#include "net/net_relay_int.h"
#include "net/net_sync_int.h"
#include "../server/net_kit.h"
#include "test_net_relay_util.h"
#include "test_net_sync_util.h"
#include "test_flight_util.h"
#include "game/netplay_logic.h"
#include "sim/blueprint.h"
#include "sim/bodies.h"

static size_t saytext(uint8_t *b, const char *t, int len) {
    b[0] = (uint8_t)len;
    memcpy(b + 1, t, (size_t)len);
    return 1 + (size_t)len;
}

// FAULT: ns_saytext_rx dropped the OLDEST waiting typed message before it cleaned the new one, so a message
// that cleans to nothing (all spaces, which the relay passes) still threw one valid message away.
TEST(aunet_saytext_blank_does_not_evict_waiting_text) {
    NtSim *n = nt_newk(2, 20, 0, 0, 7001);
    NetSync *s;
    uint8_t b[2 + NET_SAYTEXT_LEN];
    char got[NET_SAYTEXT_LEN + 1];
    int i, from;
    uint32_t bad;
    CHECK(nt_join(n));
    s = n->s[0];
    for (i = 0; i < NS_SAID; i++) {                       // fill the queue with 6 distinct messages
        b[0] = 2; b[1] = 4;
        memcpy(b + 2, "MSG0", 4);
        b[5] = (uint8_t)('0' + i);
        ns_saytext_rx(s, b, 6);
    }
    CHECK(s->nsaidText == NS_SAID);
    bad = s->bad;
    b[0] = 2; b[1] = 5;
    memset(b + 2, ' ', 5);                                // blank: cleans to nothing
    ns_saytext_rx(s, b, 7);
    CHECK(s->bad == bad + 1);
    CHECK_MSG(s->nsaidText == NS_SAID, "queue holds %d, was %d", s->nsaidText, NS_SAID);
    CHECK(netsync_said_text(s, &from, got) == 1 && strcmp(got, "MSG0") == 0);   // the oldest is still first
    nt_free(n);
}

// FAULT (hardening): the relay passed a typed message of only spaces to every other console, where it can
// only be thrown away; it costs each of them a queue slot's worth of work and the sender's rate bucket.
TEST(aunet_saytext_relay_refuses_blank) {
    Kit *k = kit_new("", 3);
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 101, "Bob", 12);
    uint8_t m[64];
    int before;
    CHECK(a->player == 1 && b->player == 2);
    kit_run(k, 4000);
    before = b->cnt[NM_SAYTEXT];
    kc_send(a, NM_SAYTEXT, m, saytext(m, "     ", 5), 1);
    kit_run(k, 500);
    CHECK_MSG(b->cnt[NM_SAYTEXT] == before, "%d blank ones came through", b->cnt[NM_SAYTEXT] - before);
    kc_send(a, NM_SAYTEXT, m, saytext(m, "HI", 2), 1);    // the blank one did not use up the bucket
    kit_run(k, 500);
    CHECK(b->cnt[NM_SAYTEXT] == before + 1);
    kit_free(k);
}

// The pad rule had two copies (netplay_logic.c near_pad: circle of 40 m + the other's half size, and along the ground
// 40 m + at most half a craft width; net_sync.c pad_clear: plain 40 m). Since aunet2 both are netsync_pad_near, so the
// game's answer (npl_pad_state) and netsync_launch's refusal can not differ. Pinned over a grid of distance / direction /
// half size of a remote craft: refused <=> TAKEN, in both directions.
TEST(aunet_pad_clear_never_stricter_than_the_game_rule) {
    static Craft bp, c, o;
    static World keep;
    NtSim *n = nt_new(40, 10, 0, 7);
    static const double dist[] = { 0, 10, 30, 39, 41, 55, 70, 90, 100, 120, 150 };
    static const float half[] = { 5.f, 30.f, 60.f, 100.f };
    int di, ai, hi, refused = 0, weaker = 0, bad = 0;
    World *w;
    tf_ref2(&bp);
    CHECK(nt_join(n));
    w = n->w[0];
    blueprint_spawn(&bp, &c, w->time, 0, 0);
    for (di = 0; di < (int)(sizeof dist / sizeof dist[0]); di++)
        for (ai = 0; ai < 12; ai++)
            for (hi = 0; hi < 4; hi++) {
                double a = ai * 3.14159265358979 / 6.0;
                int r, state, i, used = -1;
                memcpy(&keep, w, sizeof keep);
                o = c;
                o.remote = 2;
                o.halfExtent = half[hi];
                o.pos = v2d_add(c.pos, v2d(dist[di] * cos(a), dist[di] * sin(a)));
                for (i = 0; i < WORLD_MAX_CRAFTS && w->crafts[i].alive; i++) {}
                if (i == WORLD_MAX_CRAFTS) { CHECK(0); break; }
                w->crafts[i] = o;
                used = i;
                state = npl_pad_state(w, &c);
                r = netsync_launch(n->s[0], &c);
                if (r == -2) { refused++; if (state != NPL_PAD_TAKEN) { bad++; CHECK_MSG(0, "launch refused but the game rule says %d: dist %.0f dir %d half %.0f", state, dist[di], ai * 30, (double)half[hi]); } }
                else if (state == NPL_PAD_TAKEN) { weaker++; CHECK_MSG(0, "game rule says TAKEN but launch went through: dist %.0f dir %d half %.0f", dist[di], ai * 30, (double)half[hi]); }
                (void)used;
                memcpy(w, &keep, sizeof keep);
            }
    CHECK_MSG(refused > 20, "grid proves nothing: refused %d", refused);
    CHECK(weaker == 0);
    CHECK(bad == 0);
    nt_free(n);
}
