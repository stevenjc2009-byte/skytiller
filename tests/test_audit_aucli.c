// test_audit_aucli.c - property audit of the multiplayer CLIENT side (agent aucli, 2026-12-07):
// net_sync*.c, ngteam.c, ngcfg.c and the pure helpers of netplay_logic. Each test names the fault it pins.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "net/net_sync_int.h"
#include "net/net_craft.h"
#include "net/ngteam.h"
#include "test_net_sync_util.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/remote.h"

static size_t welcome_bytes(uint8_t *b, uint32_t token, int player, double t, uint32_t ms) {
    NetW w;
    nw_init(&w, b, 64);
    nw_u32(&w, token);
    nw_u8(&w, (uint8_t)player);
    nw_u8(&w, 0);
    nw_f64(&w, t);
    nw_u32(&w, ms);
    return w.n;
}

// FAULT: a WELCOME carried any finite world time (NaN is refused by the reader, but -5, 1e16 or 1e300 were not),
// where CLOCK / PONG refuse t < 0 and t > 1e15. A wild time became the console's clock: netsync_dt then jumped
// the world there.
TEST(aucli_welcome_refuses_wild_world_time) {
    static const double wild[] = { -5.0, -1e300, 1e16, 1e300 };
    unsigned i;
    for (i = 0; i < sizeof wild / sizeof wild[0]; i++) {
        NetSync *s = netsync_new("ANN", "", 1);
        static World w;
        uint8_t b[64];
        size_t n = welcome_bytes(b, 77, 1, wild[i], 1000);
        world_init(&w);
        netsync_attach(s, &w);
        s->now = 5000;
        ns_dispatch(s, NM_WELCOME, b, n);
        CHECK_MSG(s->state != NS_ON && s->bad == 1, "t=%g: state %d bad %u", wild[i], s->state, s->bad);
        netsync_free(s);
    }
}

// The relay dies and comes back on nothing; Bob gets through first, so the two swap player numbers.
// Nothing may be lost or doubled, and each console must still agree who owns what.
TEST(aucli_player_numbers_swap_after_restart) {
    static Craft bp;
    NtSim *n = nt_new(40, 10, 0, 811);
    tf_ref2(&bp);
    CHECK(nt_join(n));
    nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5);
    nt_orbit(n, 1, &bp, BODY_EARTH, 0.6, 3e5);
    nt_run(n, 8.0);
    CHECK(nt_count(n->w[0], 2) == 2 && nt_count(n->w[1], 2) == 2);
    nt_restart(n, NULL, 0);
    n->cut[0] = 1;
    nt_run(n, 3.0);
    n->cut[0] = 0;
    nt_run(n, 40.0);
    CHECK_MSG(n->s[0]->player != n->s[1]->player, "same number %d", n->s[0]->player);
    CHECK_MSG(nt_count(n->w[0], 2) == 2, "Ann has %d crafts", nt_count(n->w[0], 2));
    CHECK_MSG(nt_count(n->w[1], 2) == 2, "Bob has %d crafts", nt_count(n->w[1], 2));
    CHECK_MSG(nt_count(n->w[0], 0) == 1 && nt_count(n->w[1], 0) == 1, "mine %d / %d", nt_count(n->w[0], 0), nt_count(n->w[1], 0));
    CHECK_MSG(nt_agree(n) == NULL, "%s", nt_agree(n));
    CHECK(n->badWorld == 0);
    nt_free(n);
}

static int copy_slot(const World *w) {
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (w->crafts[i].alive && w->crafts[i].remote) return i;
    return -1;
}

static NtSim *two_alone(unsigned seed) {      // Ann and Bob with one craft each; Ann is cut off
    static Craft bp;
    NtSim *n = nt_new(30, 5, 0, seed);
    tf_ref2(&bp);
    CHECK(nt_join(n));
    nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5);
    nt_orbit(n, 1, &bp, BODY_EARTH, 2.4, 3e5);
    CHECK(nt_know(n, 2));
    n->cut[0] = 1;
    return n;
}

// Poses the wire accepts at their limits (net_pose_read: 1e14 m, 1e7 m/s, angv 1e4, acc 1e6, t +-1e12) must leave
// the world valid (finite, inside 1e16 m; r starts outside the body: inside the Sun the guess runs off on its own), whatever the flags and the body. A copy that crashes into its body is
// fine: it is rebuilt on a fresh sim and the sweep goes on.
TEST(aucli_extreme_accepted_poses_keep_world_valid) {
    static const double rs[] = { 7e6, 1e9, 1e14, -1e14 };
    static const double vs[] = { 0.0, 3e3, 1e7, -1e7 };
    static const double ts[] = { 0.0, -1e12, 1e12, 1e-9 };
    NtSim *n = two_alone(812);
    int ri, vi, ti, fl, body, bad = 0, rebuilt = 0;
    for (ri = 0; ri < 4; ri++)
    for (vi = 0; vi < 4; vi++)
    for (ti = 0; ti < 4; ti++)
    for (fl = 0; fl < 4; fl++)
    for (body = 0; body < BODY_COUNT; body += 3) {
        World *w = n->w[1];
        int k = copy_slot(w), f;
        NetPose p;
        NetW nw;
        uint8_t buf[96];
        if (k < 0) { nt_free(n); n = two_alone(812 + (unsigned)++rebuilt); w = n->w[1]; k = copy_slot(w); }
        memset(&p, 0, sizeof p);
        p.soi = (uint8_t)body;
        p.rx = rs[ri]; p.ry = -rs[ri] * 0.5;
        p.vx = vs[vi]; p.vy = vs[vi];
        p.ax = 1e6f; p.ay = -1e6f;
        p.rot = 7.0f;
        p.angv = 1e4f;
        p.t = ts[ti] == 0.0 ? w->time : ts[ti];
        p.flags = (uint8_t)fl;
        w->crafts[k].netT = -1e13;
        nw_init(&nw, buf, sizeof buf);
        nw_u32(&nw, (uint32_t)w->crafts[k].uid);
        net_pose_write(&nw, &p);
        ns_dispatch(n->s[1], NM_POSE, buf, nw.n);
        for (f = 0; f < 6; f++) nt_frame(n);
        if (n->badWorld && bad < 6) {
            bad++;
            n->badWorld = 0;
            CHECK_MSG(0, "world_check '%s' after r=%g v=%g t=%g flags=%d soi=%d", n->badWhy, rs[ri], vs[vi], ts[ti], fl, body);
        }
    }
    CHECK_MSG(rebuilt < 200, "rebuilt %d times", rebuilt);
    nt_free(n);
}

#include "net/ngcfg.h"

static unsigned g_lcg;
static unsigned rnd(unsigned n) { g_lcg = g_lcg * 1664525u + 1013904223u; return (g_lcg >> 8) % n; }

static const char *cfg_bad(const NgCfg *c) {
    int i;
    if (c->nsrv < 0 || c->nsrv > NGCFG_SRV_MAX) return "nsrv";
    if (c->pick < -1 || c->pick >= c->nsrv) return "pick";
    if (c->baked && c->nsrv < 1) return "baked without a list";
    if (c->pick >= 0 && (strcmp(c->addr, c->srv[c->pick].addr) || strcmp(c->code, c->srv[c->pick].code))) return "addr/code not the picked one";
    for (i = 0; i < c->nsrv; i++) if (memchr(c->srv[i].addr, 0, sizeof c->srv[i].addr) == NULL) return "addr unterminated";
    return NULL;
}

// Any mix of picking, adding, editing, deleting and baking leaves a list that is consistent, fits the file,
// and reads back (name, id, bake mark). No fault found: this pins the property.
TEST(aucli_ngcfg_random_edits_round_trip) {
    static const char *const addrs[] = { "a.b", "host:25580", "10.0.0.1:1", "x", "bad:addr:v6", "h:0", "h:99999", "", "srv-1.example.com:25580", "UPPER.Case" };
    static const char *const codes[] = { "", "A", "abc123", "ABCDEFGHIJK", "toolongcode123" };
    unsigned it;
    for (it = 0; it < 600; it++) {
        NgCfg c, d;
        char buf[NGCFG_TEXT_MAX + 64];
        int op;
        size_t n;
        const char *why;
        g_lcg = it * 7919u + 1u;
        ngcfg_defaults(&c);
        c.clientId = rnd(2) ? 0xdeadbeefu : 0;
        for (op = 0; op < 40; op++) {
            switch (rnd(7)) {
            case 0: ngcfg_srv_add(&c); break;
            case 1: ngcfg_srv_edit(&c, addrs[rnd(10)], codes[rnd(5)]); break;
            case 2: ngcfg_srv_del(&c, (int)rnd(8) - 1); break;
            case 3: ngcfg_srv_pick(&c, (int)rnd(8) - 1); break;
            case 4: ngcfg_srv_tidy(&c); break;
            case 5: ngcfg_bake(&c, addrs[rnd(3)], codes[rnd(3)]); break;
            default:
                snprintf(c.name, sizeof c.name, "%s", rnd(2) ? "Ann Lee" : "  x_y-1  ");
                ngcfg_clean_name(c.name, sizeof c.name);
            }
            why = cfg_bad(&c);
            CHECK_MSG(why == NULL, "it %u op %d: %s (nsrv %d pick %d baked %d)", it, op, why ? why : "", c.nsrv, c.pick, c.baked);
            if (why) return;
        }
        n = ngcfg_write(&c, buf, sizeof buf);
        CHECK_MSG(n > 0 && n <= NGCFG_TEXT_MAX, "it %u: write gave %u", it, (unsigned)n);
        if (!n) return;
        CHECK_MSG(ngcfg_parse(&d, buf, n) == 0, "it %u: own file refused", it);
        why = cfg_bad(&d);
        CHECK_MSG(why == NULL, "it %u: parsed: %s", it, why ? why : "");
        CHECK_MSG(strcmp(c.name, d.name) == 0 && c.clientId == d.clientId && c.bake == d.bake, "it %u: name/id/bake changed", it);
        if (why) return;
    }
}

// FAULT: on_players cleared every "connected" first and then read the entries; a message that turned out bad half
// way (id 9, or cut short) was dropped with `return` but left everybody disconnected and the first entries rewritten.
// A bad message must change nothing.
TEST(aucli_bad_players_message_changes_nothing) {
    NtSim *n = nt_new(30, 5, 0, 813);
    NetSync *s;
    uint8_t b[96];
    NetW w;
    struct { char name[NET_NAME_LEN]; int c, sc; } was[NET_PLAYERS + 1];
    int p, kind;
    CHECK(nt_join(n));
    s = n->s[0];
    for (kind = 0; kind < 2; kind++) {
        nt_run(n, 4.0);                              // the relay tells the true list again
        CHECK(s->who[1].connected && s->who[2].connected);
        for (p = 1; p <= NET_PLAYERS; p++) { memcpy(was[p].name, s->who[p].name, NET_NAME_LEN); was[p].c = s->who[p].connected; was[p].sc = s->who[p].scene; }
        nw_init(&w, b, sizeof b);
        nw_u8(&w, 2);
        nw_u8(&w, 1); nw_str(&w, "ZZZ", NET_NAME_LEN - 1); nw_u8(&w, 1); nw_u8(&w, NET_SCENE_FLY); nw_u8(&w, 0);
        if (kind == 0) { nw_u8(&w, 9); nw_str(&w, "BAD", NET_NAME_LEN - 1); nw_u8(&w, 1); nw_u8(&w, 0); nw_u8(&w, 0); }   // an id that does not exist
        ns_dispatch(s, NM_PLAYERS, b, w.n);                                                                          // kind 1: the second entry is missing
        for (p = 1; p <= NET_PLAYERS; p++)
            CHECK_MSG(!strcmp(was[p].name, s->who[p].name) && was[p].c == s->who[p].connected && was[p].sc == s->who[p].scene,
                      "kind %d: player %d changed by a bad PLAYERS message (connected %d -> %d, name %s)", kind, p, was[p].c, s->who[p].connected, s->who[p].name);
    }
    nt_free(n);
}
