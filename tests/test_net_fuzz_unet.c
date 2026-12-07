// test_net_fuzz_unet.c - receive-side fuzz of the multiplayer layer (agent aunet, 2026-12-07).
// Every message type is fed to the relay (rl_dispatch, and whole datagrams through relay_take) and to a console
// (ns_dispatch) as random, truncated, over-long and bit-flipped payloads. Each payload sits at the END of a
// committed page that is followed by a no-access page, so ONE byte read past its length faults at once (this
// MinGW has no AddressSanitizer); a fault prints seed / iteration / type and exits 86 (no dialog), which
// tools/test.sh turns into a red run. After every call the state invariants below are checked.
// What it cannot see: an overrun that stays inside one struct (needs ASAN), logic that is wrong but safe.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "net/net_relay_int.h"
#include "net/net_link_int.h"
#include "net/net_sync_int.h"
#include "../server/net_kit.h"
#include "test_net_relay_util.h"
#include "test_net_sync_util.h"
#include "test_net_guard_unet.h"

// ---- random payloads ----------------------------------------------------------------------------------------

static uint32_t fz_s;
static uint32_t fz(void) { fz_s ^= fz_s << 13; fz_s ^= fz_s >> 17; fz_s ^= fz_s << 5; return fz_s; }
static uint32_t fzr(uint32_t n) { return n ? fz() % n : 0; }

static void p8(uint8_t *b, size_t *n, uint32_t v) { b[(*n)++] = (uint8_t)v; }
static void p16(uint8_t *b, size_t *n, uint32_t v) { p8(b, n, v); p8(b, n, v >> 8); }
static void p32(uint8_t *b, size_t *n, uint32_t v) { p16(b, n, v); p16(b, n, v >> 16); }
static void pf64(uint8_t *b, size_t *n, double v) { memcpy(b + *n, &v, 8); *n += 8; }
static void pf32(uint8_t *b, size_t *n, float v) { memcpy(b + *n, &v, 4); *n += 4; }

static uint32_t any_uid(int from) {
    uint32_t k = fzr(4);
    switch (fzr(5)) {
    case 0: return (uint32_t)from * NET_UID_STRIDE + k;
    case 1: return (uint32_t)(1 + fzr(NET_PLAYERS)) * NET_UID_STRIDE + k;
    case 2: return fz();
    case 3: return 0;
    default: return (uint32_t)from * NET_UID_STRIDE + k + 1;
    }
}
static double any_f64(void) {
    static const double v[] = { 0.0, 1.0, -1.0, 1e300, -1e300, 1e13, 1e14, -1e14, 6.4e6, 1e-300 };
    switch (fzr(8)) {
    case 0: return NAN;
    case 1: return INFINITY;
    case 2: return -INFINITY;
    case 3: return (double)(int32_t)fz() / 7.0;
    default: return v[fzr(sizeof v / sizeof v[0])];
    }
}
static void filler(uint8_t *b, size_t *n, size_t k) {
    while (k--) p8(b, n, fzr(4) ? fz() : (fzr(2) ? 0xff : 0));
}

// A message of this type that the relay (to_relay = 1) or a console (0) would accept, or nearly.
static size_t valid_msg(uint8_t *b, int type, int from, int to_relay) {
    size_t n = 0, k;
    switch (type) {
    case NM_PING: p32(b, &n, fz()); break;
    case NM_WARP: p8(b, &n, fzr(14)); p8(b, &n, fzr(14)); pf64(b, &n, any_f64()); p8(b, &n, fzr(5)); break;
    case NM_CRAFT: p32(b, &n, any_uid(from)); p32(b, &n, fz()); filler(b, &n, fzr(60)); break;
    case NM_POSE: p32(b, &n, any_uid(from)); filler(b, &n, fzr(60)); break;
    case NM_GONE: p32(b, &n, any_uid(from)); p8(b, &n, fzr(5)); break;
    case NM_OWN: p32(b, &n, any_uid(from)); p8(b, &n, fzr(6)); break;
    case NM_EVENT: p8(b, &n, fzr(8)); p32(b, &n, any_uid(from)); pf64(b, &n, any_f64()); pf64(b, &n, any_f64()); pf32(b, &n, (float)any_f64()); p16(b, &n, fzr(40)); break;
    case NM_HIT:
        p32(b, &n, any_uid(from)); p32(b, &n, any_uid(from)); p16(b, &n, fzr(40)); p16(b, &n, fzr(40));
        for (k = 0; k < 7; k++) pf32(b, &n, (float)any_f64());
        pf64(b, &n, any_f64());
        break;
    case NM_DOCK_REQ: p32(b, &n, any_uid(from)); p16(b, &n, fzr(8)); p32(b, &n, any_uid(from)); p16(b, &n, fzr(8)); break;
    case NM_DOCK_OK: p32(b, &n, any_uid(from)); p16(b, &n, fzr(8)); p32(b, &n, any_uid(from)); p16(b, &n, fzr(8)); p32(b, &n, fz()); break;
    case NM_UNDOCK: p32(b, &n, any_uid(from)); p16(b, &n, fzr(8)); if (!to_relay) p8(b, &n, fzr(6)); break;
    case NM_FLAG: p8(b, &n, fzr(14)); pf64(b, &n, any_f64()); k = fzr(30); p8(b, &n, k); while (k--) p8(b, &n, 32 + fzr(95)); break;
    case NM_GROUP: {
        int m = (int)fzr(4);
        while (m--) {
            size_t at, len, i;
            int t = fzr(4) ? (fzr(2) ? NM_CRAFT : NM_GONE) : (int)fzr(NM_COUNT);
            p8(b, &n, t);
            at = n; n += 2;
            len = n;
            if (t == NM_CRAFT) { p32(b, &n, any_uid(from)); p32(b, &n, fz()); filler(b, &n, fzr(20)); }
            else { p32(b, &n, any_uid(from)); p8(b, &n, fzr(4)); }
            len = n - len;
            if (!fzr(8)) len += fzr(4);
            for (i = 0; i < 2; i++) b[at + i] = (uint8_t)(len >> (8 * i));
        }
        break;
    }
    case NM_SAY: if (!to_relay) p8(b, &n, 1 + fzr(5)); p8(b, &n, fzr(14)); break;
    case NM_RACE:
        if (to_relay) { p8(b, &n, fzr(7)); p8(b, &n, fzr(6)); p32(b, &n, any_uid(from)); }
        else {
            p8(b, &n, fzr(5)); p8(b, &n, fzr(6)); p8(b, &n, fzr(6)); p8(b, &n, fzr(20)); p8(b, &n, fzr(20)); p8(b, &n, fzr(6));
            pf64(b, &n, any_f64());
            for (k = 0; k < NET_PLAYERS; k++) pf64(b, &n, any_f64());
        }
        break;
    case NM_MARK:
        if (!to_relay) p8(b, &n, fzr(6));
        p8(b, &n, fzr(14)); p32(b, &n, any_uid(from)); pf64(b, &n, any_f64()); pf64(b, &n, any_f64());
        break;
    case NM_SAYTEXT:
        k = fzr(28);
        if (!to_relay) p8(b, &n, 1 + fzr(5));
        p8(b, &n, k);
        while (k--) p8(b, &n, fzr(10) ? 32 + fzr(95) : fz());
        break;
    case NM_MARKCLR: if (!to_relay) p8(b, &n, fzr(6)); break;
    case NM_KEEP: p32(b, &n, any_uid(from)); p8(b, &n, fzr(3)); if (!to_relay) p8(b, &n, fzr(6)); break;
    case NM_SITE_CLAIM: p8(b, &n, fzr(7)); break;
    case NM_SITES: for (k = 0; k < NET_BERTHS; k++) p8(b, &n, fzr(7)); break;
    case NM_SITE_DENIED: p8(b, &n, fzr(7)); p8(b, &n, fzr(7)); break;
    case NM_CLOCK: p32(b, &n, fz()); pf64(b, &n, any_f64()); p8(b, &n, fzr(14)); p8(b, &n, fzr(6)); for (k = 0; k < NET_PLAYERS; k++) p8(b, &n, fzr(14)); break;
    case NM_PLAYERS:
        p8(b, &n, fzr(7));
        for (k = fzr(5); k--;) { p8(b, &n, fzr(6)); p8(b, &n, 'A' + fzr(26)); p8(b, &n, 0); p8(b, &n, fzr(2)); p8(b, &n, fzr(4)); p8(b, &n, fzr(5)); }
        break;
    case NM_WELCOME: p32(b, &n, fz()); p8(b, &n, fzr(6)); p8(b, &n, fzr(5)); pf64(b, &n, any_f64()); p32(b, &n, fz()); break;
    case NM_PONG: p32(b, &n, fz()); p32(b, &n, fz()); pf64(b, &n, any_f64()); break;
    default: filler(b, &n, fzr(20)); break;      // HELLO, REFUSE, BYE, SYNCED, SITE_RELEASE: random
    }
    return n;
}

// One payload: valid, truncated, extended, one byte flipped, or plain noise. Returns its length.
static size_t gen(uint8_t *b, size_t cap, int type, int from, int to_relay) {
    size_t n = 0, k;
    int mode = (int)fzr(10);
    if (mode < 4) n = valid_msg(b, type, from, to_relay);
    else if (mode == 4) n = 0;
    else if (mode == 5) filler(b, &n, fzr(12));
    else if (mode == 6) filler(b, &n, fzr(80));
    else if (mode == 7) { n = valid_msg(b, type, from, to_relay); if (n) n -= 1 + fzr(n > 3 ? 3 : n); }
    else if (mode == 8) { n = valid_msg(b, type, from, to_relay); filler(b, &n, 1 + fzr(4)); }
    else {
        n = valid_msg(b, type, from, to_relay);
        for (k = 1 + fzr(3); k-- && n;) b[fzr((uint32_t)n)] ^= (uint8_t)(1u << fzr(8));
    }
    if (n > cap) n = cap;
    return n;
}

// ---- invariants -----------------------------------------------------------------------------------------------

static const char *relay_bad(NetRelay *r) {
    int p, b, i, nf = 0, conn = 0;
    static char why[96];
    for (p = 1; p <= NET_PLAYERS; p++) conn += r->slot[p].connected;
    for (b = 0; b < NET_BERTHS; b++) {
        int h = r->berth[b];
        if (h > NET_PLAYERS) return "berth holder out of range";
        if (h && !r->slot[h].connected) return "berth held by a player who is not connected";
        for (i = b + 1; i < NET_BERTHS; i++) if (h && r->berth[i] == h) return "one player on two berths";
    }
    for (p = 1; p <= NET_PLAYERS; p++) {
        const RlSlot *s = &r->slot[p];
        if (s->markOn > 1) return "markOn not 0/1";
        if (s->markOn && !s->connected) return "mark of a player who is not connected";
        if (s->flags > RL_FLAGS_EACH) return "per-seat flag count over the limit";
        if (memchr(s->name, 0, sizeof s->name) == NULL) return "name not terminated";
        if (s->connected && r->slot[p].pad > NET_PLAYERS - 1) return "pad number out of range";
    }
    for (i = 0; i < RL_CRAFTS; i++) {
        const RlCraft *c = &r->craft[i];
        int j;
        if (!c->data) continue;
        if (c->owner < 1 || c->owner > NET_PLAYERS) return "stored craft with a bad owner";
        if (conn && !r->slot[c->owner].connected) { snprintf(why, sizeof why, "craft %d owned by absent player %d", i, c->owner); return why; }
        if (c->len < 8 || c->len > NET_MSG_MAX) return "stored craft with a bad length";
        if (c->data[0] != (uint8_t)c->uid) return "stored craft uid differs from its bytes";
        for (j = i + 1; j < RL_CRAFTS; j++) if (r->craft[j].data && r->craft[j].uid == c->uid) return "two stored crafts with one uid";
    }
    for (i = 0; i < RL_FLAGS; i++) {
        if (!r->flag[i].used) continue;
        nf++;
        if (memchr(r->flag[i].label, 0, RL_LABEL) == NULL) return "flag label not terminated";
        if (!(r->flag[i].ang == r->flag[i].ang)) return "flag angle NaN";
    }
    if (nf != r->nflag) return "nflag differs from the used flags";
    {
        const NetRace *q = &r->race;
        if (q->state > NET_RACE_DONE || q->host > NET_PLAYERS || q->winner > NET_PLAYERS || q->joined > 15 || q->left > 15) return "race fields out of range";
        if (q->state != NET_RACE_NONE && q->kind >= NET_RACE_KINDS) return "race kind out of range";
        for (p = 0; p <= NET_PLAYERS; p++) if (!(q->finish[p] == q->finish[p])) return "race finish NaN";
    }
    if (!(r->time == r->time)) return "relay time NaN";
    return NULL;
}

// The relay must still be able to write its state and read it back (what a restart does).
static const char *relay_roundtrip(NetRelay *r) {
    static uint8_t buf[300000];
    size_t n = relay_save(r, buf, sizeof buf);
    NetRelay *q;
    int rc;
    if (!n) return "relay_save failed";
    q = relay_new("", 1, NULL, NULL, NULL);
    if (!q) return "relay_new failed";
    rc = relay_load(q, buf, n);
    relay_free(q);
    return rc == 0 ? NULL : "relay_load refused the relay's own save";
}

static uint32_t sig(NetRelay *r) {       // changes when a handler did something
    uint32_t h = 2166136261u;
    int p, i;
    for (p = 1; p <= NET_PLAYERS; p++) {
        h = (h ^ (uint32_t)netlink_pending(r->slot[p].link) ^ ((uint32_t)r->slot[p].link->ucount << 8)) * 16777619u;
        h = (h ^ r->slot[p].markOn ^ ((uint32_t)r->slot[p].scene << 4) ^ ((uint32_t)r->slot[p].want << 8) ^ ((uint32_t)r->slot[p].pad << 16)) * 16777619u;
        h = (h ^ r->slot[p].flags) * 16777619u;
    }
    for (i = 0; i < NET_BERTHS; i++) h = (h ^ r->berth[i]) * 16777619u;
    for (i = 0; i < RL_CRAFTS; i++) h = (h ^ (r->craft[i].data ? r->craft[i].len + 1u : 0u) ^ r->craft[i].owner) * 16777619u;
    h = (h ^ r->race.state ^ ((uint32_t)r->race.joined << 8) ^ ((uint32_t)r->race.left << 12)) * 16777619u;
    return (h ^ (uint32_t)r->nflag) * 16777619u;
}

// ---- relay: every message type, straight into rl_dispatch ------------------------------------------------------

static Kit *joined_kit(int players) {
    Kit *k = kit_new("", 5);
    static const char *const nm[4] = { "Ann", "Bob", "Cy", "Di" };
    int i;
    for (i = 0; i < players; i++) rt_join(k, 100 + (uint64_t)i, nm[i], 11u + (uint32_t)i);
    kit_run(k, 3000);
    return k;
}

static void relay_fuzz_seed(unsigned seed, int iters) {
    Kit *k = joined_kit(4);
    NetRelay *r = k->relay;
    static uint8_t b[NET_MSG_MAX];
    long effect[NM_COUNT + 1];
    long sent[NM_COUNT + 1];
    uint32_t now = k->now;
    const char *bad;
    int i, t;
    fz_s = seed * 2654435761u + 1u;
    fz_seed = seed;
    memset(effect, 0, sizeof effect);
    memset(sent, 0, sizeof sent);
    CHECK(relay_players(r) == 4);
    for (i = 0; i < 12; i++) rt_send_craft(&k->c[i % 4], (uint32_t)(i % 4 + 1) * NET_UID_STRIDE + (uint32_t)(i / 4), 8, 40);   // crafts to hit
    kit_run(k, 1000);
    for (i = 0; i < iters; i++) {
        int from = 1 + (int)fzr(NET_PLAYERS);
        size_t n;
        uint32_t before;
        t = 1 + (int)fzr(NM_COUNT - 1);
        if (t == NM_BYE || t == NM_HELLO) t = NM_PING;       // leaving is tested on its own below
        n = gen(b, sizeof b, t, from, 1);
        if (t == NM_CRAFT && fzr(40) == 0) { size_t m = n; filler(b, &m, 200 + fzr(3000)); n = m < sizeof b ? m : sizeof b; }
        now += fzr(4) ? fzr(300) : 700 + fzr(2000);
        r->time += 0.01;
        fz_iter = i;
        fz_type = t;
        fz_ctx = "rl_dispatch";
        before = sig(r);
        rl_dispatch(r, from, (uint8_t)t, gput(b, n), n, now);
        sent[t]++;
        effect[t] += sig(r) != before;
        if ((bad = relay_bad(r)) != NULL) {
            CHECK_MSG(0, "relay invariant broken: %s (seed %u iter %d type %d len %u)", bad, seed, i, t, (unsigned)n);
            break;
        }
        if (i % 40 == 39) {                                  // let the links breathe: queues drain, links stay alive
            fz_ctx = "kit_run";
            kit_run(k, 150);
            now = k->now;
        }
        if (i % 1500 == 1499 && (bad = relay_roundtrip(r)) != NULL) { CHECK_MSG(0, "%s (seed %u iter %d)", bad, seed, i); break; }
    }
    if ((bad = relay_roundtrip(r)) != NULL) CHECK_MSG(0, "%s (seed %u end)", bad, seed);
    // every message the clients may send was both sent and (at least once) did something
    for (t = 1; t < NM_COUNT; t++) {
        static const uint8_t acts[] = { NM_PING, NM_WARP, NM_CRAFT, NM_POSE, NM_GONE, NM_OWN, NM_FLAG, NM_GROUP, NM_SAY, NM_RACE,
                                        NM_MARK, NM_SAYTEXT, NM_MARKCLR, NM_KEEP, NM_SITE_CLAIM, NM_SITE_RELEASE };
        size_t a;
        for (a = 0; a < sizeof acts; a++)
            if (acts[a] == t && iters >= 3000)
                CHECK_MSG(effect[t] > 0, "type %d: sent %ld times, never had an effect (seed %u): the fuzz does not reach its handler", t, sent[t], seed);
    }
    kit_free(k);
}

TEST(aunet_fuzz_relay_dispatch_every_type) {
    unsigned s;
    CHECK(gb_init());
    if (!gb_init()) return;
    for (s = 1; s <= 4; s++) relay_fuzz_seed(s * 7919u, 6000);
}

// ---- relay: whole datagrams and the link under it ----------------------------------------------------------------

static uint8_t dg_buf[NET_MTU + 8];
static size_t dg_len;
static void dg_grab(void *u, const void *d, size_t n) { (void)u; if (n <= NET_MTU) { memcpy(dg_buf, d, n); dg_len = n; } }

// A datagram that really came off a player's link (right token, right sequence), then damaged: cut, flipped, grown.
// The relay must drop or take it, never crash; its state must stay sane.
TEST(aunet_fuzz_relay_datagrams_and_link) {
    static uint8_t b[NET_MSG_MAX];
    unsigned seed;
    if (!gb_init()) { CHECK(0); return; }
    for (seed = 1; seed <= 3; seed++) {
        Kit *k = joined_kit(3);
        NetRelay *r = k->relay;
        uint32_t now = k->now;
        int i;
        fz_s = seed * 40503u + 7u;
        fz_seed = seed;
        for (i = 0; i < 5000; i++) {
            KitClient *c = &k->c[fzr(3)];
            size_t n, m, j;
            int t = 1 + (int)fzr(NM_COUNT - 1);
            now += fzr(50);
            fz_iter = i;
            fz_type = t;
            fz_ctx = "relay_take";
            if (t == NM_BYE || t == NM_HELLO) t = NM_SAY;
            n = gen(b, fzr(8) ? 300 : sizeof b, t, c->player, 1);
            kc_send(c, (uint8_t)t, b, n, fzr(3) != 0);
            dg_len = 0;
            netlink_flush(c->link, now, 1, dg_grab, NULL);
            if (!dg_len) continue;
            m = dg_len;
            switch (fzr(6)) {
            case 0: m = fzr((uint32_t)m + 1); break;                                    // cut anywhere
            case 1: for (j = 1 + fzr(4); j--;) dg_buf[fzr((uint32_t)m)] ^= (uint8_t)(1u << fzr(8)); break;   // bit flips
            case 2: for (j = 16 + fzr(8); j < m && j < 16 + 40; j++) dg_buf[j] = (uint8_t)fz(); break;   // body noise
            case 3: for (j = m; j < NET_MTU && j < m + 1 + fzr(60); j++) dg_buf[j] = (uint8_t)fz(); m = j; break;   // trailing junk
            default: break;                                                              // intact
            }
            relay_take(r, c->addr, gput(dg_buf, m), m, now);
            if (fzr(4) == 0) {                                  // from a stranger, and with a stolen token
                uint32_t tk = r->slot[1 + fzr(3)].token;
                memcpy(dg_buf + 4, &tk, 4);
                relay_take(r, 900 + fzr(5), gput(dg_buf, m), m, now);
            }
            relay_step(r, now);
            if (i % 50 == 49) {
                const char *bad = relay_bad(r);
                if (bad) { CHECK_MSG(0, "%s (seed %u iter %d)", bad, seed, i); break; }
                kit_run(k, 100);
                now = k->now;
            }
        }
        {
            const char *bad = relay_bad(r);
            CHECK_MSG(bad == NULL, "%s (seed %u)", bad ? bad : "", seed);
        }
        kit_free(k);
    }
}

// ---- console: every message the relay can send, straight into ns_dispatch -------------------------------------------

static const char *console_bad(NetSync *s) {
    static char why[96];
    int p, site, slot, b, f, w;
    char t[NET_SAYTEXT_LEN + 1];
    NetMark m;
    uint32_t age;
    const NetRace *q = netsync_race(s);
    size_t k;
    if (s->nsaid < 0 || s->nsaid > NS_SAID || s->nsaidText < 0 || s->nsaidText > NS_SAID) return "said queue count out of range";
    for (b = 0; b < NET_BERTHS; b++) if (s->site[b] > NET_PLAYERS) return "site table holder out of range";
    for (p = 1; p <= NET_PLAYERS; p++) {
        if (netsync_mark_get(s, p, &m, &age) && (m.body >= NET_MARK_BODIES || !(fabs(m.x) <= NET_MARK_FAR) || !(fabs(m.y) <= NET_MARK_FAR))) return "stored mark out of range";
        if (memchr(s->who[p].name, 0, sizeof s->who[p].name) == NULL) return "player name not terminated";
    }
    for (site = 1; site <= NET_SITES; site++)
        for (slot = 0; slot < net_site_cap(site); slot++) {
            int h = netsync_site_holder(s, site, slot);
            if (h < 0 || h > NET_PLAYERS) return "site holder out of range";
            if (netsync_site_holder_name(s, site, slot) == NULL) return "site holder name NULL";
        }
    b = netsync_site_berth(s);
    if (b < -1 || b >= NET_BERTHS) return "own berth out of range";
    if (q->state > NET_RACE_DONE || q->host > NET_PLAYERS || q->winner > NET_PLAYERS) return "race fields out of range";
    if (s->heldBy > NET_PLAYERS) return "heldBy out of range";
    if (s->nraceBad < 0 || s->nraceBad > NS_RACE_BAD) return "raceBad count out of range";
    while (netsync_said(s, &f, &w)) if (f < 1 || f > NET_PLAYERS || w < 0 || w >= NET_SAY_COUNT) return "quick message out of range";
    while (netsync_said_text(s, &f, t)) {
        if (f < 1 || f > NET_PLAYERS) return "typed message from nobody";
        if (!t[0]) { snprintf(why, sizeof why, "empty typed message"); return why; }
        for (k = 0; t[k]; k++) {
            if ((unsigned char)t[k] < 32 || (unsigned char)t[k] > 126 || (t[k] >= 'a' && t[k] <= 'z')) return "typed message not clean";
            if (t[k] == ' ' && (t[k + 1] == ' ' || !t[k + 1] || k == 0)) return "typed message has stray spaces";
        }
    }
    return NULL;
}

TEST(aunet_fuzz_console_every_type) {
    static uint8_t b[NET_MSG_MAX];
    unsigned seed;
    if (!gb_init()) { CHECK(0); return; }
    for (seed = 1; seed <= 3; seed++) {
        NtSim *n = nt_newk(3, 20, 0, 0, 800 + seed);
        NetSync *s;
        int i, hit[NM_COUNT + 1];
        const char *bad;
        CHECK(nt_join(n));
        s = n->s[0];
        fz_s = seed * 31337u + 3u;
        fz_seed = seed;
        memset(hit, 0, sizeof hit);
        for (i = 0; i < 6000; i++) {
            int t = 1 + (int)fzr(NM_COUNT - 1);
            size_t len;
            if (t == NM_WELCOME || t == NM_REFUSE) t = NM_PONG;      // those restart the join: tested by test_net_sync
            len = gen(b, fzr(30) ? 300 : sizeof b, t, 1 + (int)fzr(3), 0);
            fz_iter = i;
            fz_type = t;
            fz_ctx = "ns_dispatch";
            { uint32_t bb = s->bad; ns_dispatch(s, (uint8_t)t, gput(b, len), len); hit[t] += s->bad == bb; }
            if ((bad = console_bad(s)) != NULL) { CHECK_MSG(0, "console invariant broken: %s (seed %u iter %d type %d len %u)", bad, seed, i, t, (unsigned)len); break; }
            if (i % 40 == 39) {
                fz_ctx = "nt_run";
                nt_run(n, 0.1);
                if (n->badWorld) { CHECK_MSG(0, "world_check failed after message fuzz: %s (seed %u iter %d)", n->badWhy ? n->badWhy : "?", seed, i); break; }
            }
        }
        nt_free(n);
    }
}

// ---- relay: launch-site table through joins, claims, releases, BYE and silent timeouts --------------------------

static KitClient *person(Kit *k, int i) {
    int c;
    for (c = 0; c < KIT_CLIENTS; c++) if (k->c[c].active && k->c[c].cid == 11u + (uint32_t)i) return &k->c[c];
    return NULL;
}

// The kit keeps only the last 256 messages of a console, a 61 s silence overruns that: copy each console's newest
// SITES after every second, so no table is ever compared from a log that has lost it.
static void grab_sites(const Kit *k, uint8_t have[], uint8_t saved[][NET_BERTHS]) {
    int i;
    for (i = 0; i < KIT_CLIENTS; i++) {
        const KitClient *c = &k->c[i];
        const KitMsg *m;
        if (!c->active || !c->welcomed || c->player < 1 || c->player > NET_PLAYERS) continue;
        m = kc_last(c, NM_SITES);
        if (m && m->len == NET_BERTHS) { memcpy(saved[c->player], m->d, NET_BERTHS); have[c->player] = 1; }
    }
}

// A random walk (fixed seeds). After every step: no berth is held twice or by an absent player, every new
// joiner holds a berth, the joint pad holds at most two, and every console's last SITES is the relay's table.
// Wedge hunt: a berth that is never freed (BYE, silence), a claim that is never released, two on one berth.
TEST(aunet_site_random_walk_never_wedges) {
    static const char *const nm[4] = { "Ann", "Bob", "Cy", "Di" };
    unsigned seed;
    for (seed = 1; seed <= 4; seed++) {
        Kit *k = kit_new("", seed);
        NetRelay *r = k->relay;
        uint64_t addr = 200;
        int step, i, silent = 0;
        uint8_t have[NET_PLAYERS + 1] = { 0 }, saved[NET_PLAYERS + 1][NET_BERTHS];
        memset(saved, 0, sizeof saved);
        fz_s = seed * 977u + 11u;
        fz_seed = seed;
        for (i = 0; i < 2; i++) rt_join(k, addr++, nm[i], 11u + (uint32_t)i);
        for (step = 0; step < 300; step++) {
            int op = (int)fzr(12), who = (int)fzr(4), p, here = 0, ok = 1;
            KitClient *c = person(k, who);
            uint8_t b[2];
            fz_iter = step;
            for (i = 0; i < 4; i++) here += person(k, i) != NULL;
            if (op < 5 && c) { b[0] = (uint8_t)fzr(6); kc_send(c, NM_SITE_CLAIM, b, 1, 1); }
            else if (op < 7 && c) kc_send(c, NM_SITE_RELEASE, b, 0, 1);
            else if (op < 8 && c) { kc_send(c, NM_SITE_CLAIM, b, 0, 1); }                 // a claim with no site byte
            else if (op < 9 && c && here > 1) { have[c->player] = 0; rt_leave(k, c); }
            else if (op < 11 && !c) {
                KitClient *nc = rt_join(k, addr++, nm[who], 11u + (uint32_t)who);
                if (nc && nc->player >= 1 && nc->player <= NET_PLAYERS) have[nc->player] = 0;
                if (!nc || !nc->welcomed || rl_site_of(r, nc->player, NULL) == 0) { CHECK_MSG(0, "seed %u step %d: a new player holds no berth", seed, step); break; }
            }
            else if (c && here > 1 && silent < 6) {                                       // gone without a word
                int seat = c->player;
                c->active = 0;
                silent++;
                have[seat] = 0;
                for (i = 0; i < 61; i++) { kit_run(k, 1000); grab_sites(k, have, saved); }
                CHECK_MSG(!r->slot[seat].connected, "seed %u step %d: silent player %d still connected after 61 s", seed, step, seat);
            }
            kit_run(k, 1100);
            grab_sites(k, have, saved);
            if (relay_bad(r)) { CHECK_MSG(0, "%s (seed %u step %d)", relay_bad(r), seed, step); break; }
            for (p = 1; p <= NET_PLAYERS; p++) {
                const KitClient *pc = NULL;
                for (i = 0; i < KIT_CLIENTS; i++) if (k->c[i].active && k->c[i].welcomed && k->c[i].player == p) pc = &k->c[i];
                if (!r->slot[p].connected && rl_site_of(r, p, NULL) != 0) { CHECK_MSG(0, "seed %u step %d: player %d is gone and still holds a berth", seed, step, p); ok = 0; }
                if (pc && pc->welcomed && r->slot[p].connected) {
                    if (!have[p] || memcmp(saved[p], r->berth, NET_BERTHS) != 0) { CHECK_MSG(0, "seed %u step %d: console %d does not hold the relay's table (%s)", seed, step, p, have[p] ? "differs" : "never got one"); ok = 0; }
                }
            }
            if (!ok) break;
        }
        kit_free(k);
    }
}
