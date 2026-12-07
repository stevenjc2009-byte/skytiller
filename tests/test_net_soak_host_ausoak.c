// test_net_soak_host_ausoak.c - a hostile raw seat (player 4) that garbles and floods, strangers that send junk and a
// wrong protocol version, and datagrams of dead sessions. All in-process.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_net_soak_host_ausoak.h"
#include "test_net_guard_unet.h"
#include "net/net_sync_int.h"
#include "net/net_buf.h"

static uint64_t node_addr(int node, int gen) { return (uint64_t)(1 + node + 16 * gen); }

void sk_probe_take(Sk *k, const void *d, size_t n) {
    if (k->nprobe < 4 && n <= sizeof k->probe[0]) { memcpy(k->probe[k->nprobe], d, n); k->probeLen[k->nprobe++] = (int)n; }
}

void sk_hostile_take(Sk *k, const unsigned char *d, size_t n) {
    uint8_t type;
    const uint8_t *p;
    size_t len;
    if (k->hMode < 0 || netlink_take(k->hl, d, n, sk_now(k)) < 0) return;
    while (netlink_next(k->hl, &type, &p, &len)) {
        if (type == NM_WELCOME && len >= 4) {
            netlink_set_token(k->hl, (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
            k->hOn = 1;
        }
    }
}

// ---- what the hostile seat says ----
static uint32_t any_uid(Sk *k) {                    // an honest craft's uid, or one that was never there
    World *w = k->w[0];
    int i, n = 0, pick;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) n += w->crafts[i].alive;
    if (!n || !sk_below(k, 6)) return sk_rand(k) % 5u * NET_UID_STRIDE + sk_below(k, 6);
    pick = (int)sk_below(k, (unsigned)n);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (w->crafts[i].alive && pick-- == 0) return (uint32_t)w->crafts[i].uid;
    return 1;
}

static uint32_t own_uid(Sk *k) { return 4u * NET_UID_STRIDE + 1u + sk_below(k, 20); }   // his own range: twenty uids, more than any seat may hold

static void junk(Sk *k, NetW *w, unsigned n) { while (n--) nw_u8(w, (uint8_t)sk_rand(k)); }

static size_t gen_msg(Sk *k, uint8_t *b, size_t cap, uint8_t *type) {
    NetW w;
    unsigned kind = sk_below(k, 24), i;
    nw_init(&w, b, cap);
    *type = NM_PING;
    switch (kind) {
    case 0: *type = NM_SAY; nw_u8(&w, (uint8_t)sk_below(k, 14)); break;
    case 1: {
        char t[40];
        unsigned m = sk_below(k, 34);
        for (i = 0; i < m; i++) t[i] = (char)(sk_below(k, 6) ? 'A' + (int)sk_below(k, 26) : (int)sk_below(k, 256));
        t[m] = 0;
        *type = NM_SAYTEXT;
        nw_u8(&w, (uint8_t)m);
        nw_bytes(&w, t, m);
        break;
    }
    case 2: *type = NM_MARK; nw_u8(&w, (uint8_t)sk_below(k, 14)); nw_u32(&w, any_uid(k)); nw_f64(&w, (double)sk_below(k, 1000)); nw_f64(&w, (double)sk_below(k, 1000)); break;
    case 3: *type = NM_MARKCLR; break;
    case 4: *type = NM_KEEP; nw_u32(&w, any_uid(k)); nw_u8(&w, (uint8_t)sk_below(k, 3)); break;
    case 5: *type = NM_SITE_CLAIM; nw_u8(&w, (uint8_t)sk_below(k, 7)); break;
    case 6: *type = NM_SITE_RELEASE; break;
    case 7: *type = NM_RACE; nw_u8(&w, (uint8_t)sk_below(k, 7)); nw_u8(&w, (uint8_t)sk_below(k, 6)); nw_u32(&w, any_uid(k)); break;
    case 8: *type = NM_WARP; nw_u8(&w, (uint8_t)sk_below(k, 14)); nw_u8(&w, (uint8_t)sk_below(k, 14)); nw_f64(&w, (double)sk_below(k, 100000)); nw_u8(&w, (uint8_t)sk_below(k, 5)); break;
    case 9: case 10:
        *type = NM_CRAFT;
        nw_u32(&w, kind == 9 ? own_uid(k) : any_uid(k));
        nw_u32(&w, sk_rand(k));
        junk(k, &w, sk_below(k, 400));
        break;
    case 11: *type = NM_GONE; nw_u32(&w, kind & 1 ? any_uid(k) : own_uid(k)); nw_u8(&w, (uint8_t)sk_below(k, 5)); break;
    case 12: *type = NM_OWN; nw_u32(&w, any_uid(k)); nw_u8(&w, (uint8_t)sk_below(k, 6)); break;
    case 13: *type = NM_HIT; nw_u32(&w, any_uid(k)); nw_u32(&w, any_uid(k)); junk(k, &w, 30); break;
    case 14: *type = NM_DOCK_REQ; nw_u32(&w, any_uid(k)); nw_u16(&w, (uint16_t)sk_below(k, 4)); nw_u32(&w, any_uid(k)); nw_u16(&w, (uint16_t)sk_below(k, 4)); break;
    case 15: *type = NM_UNDOCK; nw_u32(&w, any_uid(k)); nw_u16(&w, (uint16_t)sk_below(k, 4)); break;
    case 16: *type = NM_EVENT; junk(k, &w, 27); break;
    case 17: *type = NM_POSE; nw_u32(&w, any_uid(k)); junk(k, &w, sk_below(k, 60)); break;
    case 18: *type = NM_FLAG; nw_u8(&w, (uint8_t)sk_below(k, 14)); nw_f64(&w, (double)sk_below(k, 6)); nw_str(&w, "FLAG", 24); break;
    case 19: *type = NM_GROUP; nw_u8(&w, NM_GONE); nw_u16(&w, 5); nw_u32(&w, any_uid(k)); nw_u8(&w, 1); junk(k, &w, sk_below(k, 8)); break;
    case 20: *type = NM_PING; nw_u32(&w, sk_rand(k)); break;
    case 21: *type = (uint8_t)(1 + sk_below(k, NM_COUNT + 3)); junk(k, &w, sk_below(k, 80)); break;
    case 22: *type = NM_DOCK_OK; nw_u32(&w, any_uid(k)); nw_u16(&w, 0); nw_u32(&w, any_uid(k)); nw_u16(&w, 0); nw_u32(&w, sk_rand(k)); break;
    default: *type = sk_below(k, 40) ? NM_PING : NM_BYE; nw_u32(&w, 1); break;
    }
    return w.err ? 0 : w.n;
}

typedef struct { Sk *k; NetSend send; void *user; int mutate; } Mut;

static void mut_send(void *u, const void *d, size_t n) {
    Mut *m = (Mut *)u;
    unsigned char b[NET_MTU + 80];
    unsigned i, op;
    if (n > NET_MTU) return;
    memcpy(b, d, n);
    if (m->mutate && n) {
        op = sk_below(m->k, 4);
        if (op == 0) for (i = 1 + sk_below(m->k, 4); i--;) b[sk_below(m->k, (unsigned)n)] = (unsigned char)sk_rand(m->k);
        else if (op == 1) n = 1 + sk_below(m->k, (unsigned)n);
        else if (op == 2) for (i = sk_below(m->k, 40); i-- && n < NET_MTU;) b[n++] = (unsigned char)sk_rand(m->k);
        else for (i = 0; i < 4 && i < n; i++) b[sk_below(m->k, (unsigned)(n < 16 ? n : 16))] ^= (unsigned char)(1u << sk_below(m->k, 8));   // header
    }
    m->send(m->user, b, n);
}

// A stranger's junk straight to the relay: random bytes, a HELLO of a wrong version, a HELLO with no end.
static void stranger(Sk *k) {
    unsigned char b[400];
    unsigned i, n = sk_below(k, 3) ? sk_below(k, 300) : 0u;
    uint64_t addr = node_addr(SK_JUNK_NODE, (int)sk_below(k, 40));
    for (i = 0; i < n; i++) b[i] = (unsigned char)sk_rand(k);
    if (n > 2 && sk_below(k, 2)) { b[0] = (unsigned char)(NET_MAGIC & 255); b[1] = (unsigned char)(NET_MAGIC >> 8); }
    relay_take(k->relay, addr, gput(b, n), n, sk_now(k));
    k->junk++;
}

void sk_hostile_mode(Sk *k, int mode) {
    if (k->hMode < 0 && mode >= 0) { netlink_reset(k->hl, 0, sk_now(k)); k->hOn = 0; }
    k->hMode = mode;
}

void sk_hostile_step(Sk *k, NetSend send, void *user) {
    uint32_t now = sk_now(k);
    Mut m;
    int i, burst;
    if (k->hMode < 0) return;
    // Not before the seat is held: a mutated HELLO is a stranger (another clientId) and the relay may give him an honest console's seat
    // number (soak seed 55; the stranger has its own test), which the checks here do not follow.
    m.k = k; m.send = send; m.user = user; m.mutate = k->hMode == 1 && k->hOn && sk_below(k, 3) == 0;
    if (k->hLeft && now - k->hLast < 3000) { return; }
    if (k->hLeft) { k->hLeft = 0; netlink_reset(k->hl, 0, now); k->hOn = 0; }
    if (netlink_dead(k->hl, now)) { netlink_reset(k->hl, 0, now); k->hOn = 0; }
    if (!k->hOn && netlink_pending(k->hl) == 0) {
        uint8_t b[64];
        NetW w;
        nw_init(&w, b, sizeof b);
        nw_u16(&w, NET_PROTO_VER);
        nw_str(&w, "EVE", NET_NAME_LEN - 1);
        nw_str(&w, "", NET_CODE_LEN - 1);
        nw_u32(&w, 666u);
        nw_u8(&w, 3);
        netlink_put(k->hl, NM_HELLO, b, w.n, 1);
    }
    burst = !k->hOn || k->hMode == 0 ? 0 : k->hMode == 1 ? (int)sk_below(k, 4) : 6 + (int)sk_below(k, 25);
    for (i = 0; i < burst; i++) {
        uint8_t b[600], type;
        size_t n = gen_msg(k, b, sizeof b, &type);
        if (type == NM_BYE) { k->hLeft = 1; k->hLast = now; k->nbyes++; }
        netlink_put(k->hl, type, b, n, (int)sk_below(k, 2));
    }
    netlink_flush(k->hl, now, 8, mut_send, &m);
    if (k->hMode == 1 && sk_below(k, 4) == 0) stranger(k);
}

// ---- datagrams of a dead session ----
void sk_note_reborn(Sk *k, int c) { k->tok[c] = 0; }

typedef struct { Sk *k; int c; int down; } Dg;
static void dg_send(void *u, const void *d, size_t n) {
    Dg *g = (Dg *)u;
    if (g->down) netsync_take(g->k->s[g->c], gput(d, n), n, sk_now(g->k));
    else relay_take(g->k->relay, node_addr(g->c, g->k->bump[g->c]), gput(d, n), n, sk_now(g->k));
}

static int alive_crafts(const World *w) {
    int i, n = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) n += w->crafts[i].alive;
    return n;
}

// Console c has a new session. Everything the old one sent or would send now must change nothing: BYE, a stolen
// craft, a GONE for his ship; and the relay's side of the old session to the console.
static void stale_session(Sk *k, int c, uint32_t oldToken) {
    NetLink *t = netlink_new();
    const RlSlot *sl = &k->relay->slot[c + 1];
    RlSlot before = *sl;
    int crafts = alive_crafts(k->w[c]), st = k->s[c]->state, i, uid = 0;
    uint8_t b[8];
    Dg g;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (k->w[c]->crafts[i].alive) { uid = k->w[c]->crafts[i].uid; break; }
    g.k = k; g.c = c;
    netlink_reset(t, oldToken, sk_now(k));
    g.down = 0;
    netlink_put(t, NM_BYE, NULL, 0, 1);
    b[0] = (uint8_t)uid; b[1] = (uint8_t)(uid >> 8); b[2] = (uint8_t)(uid >> 16); b[3] = (uint8_t)(uid >> 24); b[4] = 1;
    netlink_put(t, NM_GONE, b, 5, 1);
    netlink_flush(t, sk_now(k), 4, dg_send, &g);
    if (sl->connected != before.connected || sl->token != before.token || sl->addr != before.addr || sl->established != before.established)
        sk_fail(k, "a datagram of console %d's dead session changed its seat (token %08x -> %08x, tick %ld)", c, (unsigned)before.token, (unsigned)sl->token, k->tick);
    netlink_reset(t, oldToken, sk_now(k));
    g.down = 1;
    netlink_put(t, NM_GONE, b, 5, 1);
    netlink_put(t, NM_PLAYERS, b, 5, 0);
    netlink_flush(t, sk_now(k), 4, dg_send, &g);
    if (alive_crafts(k->w[c]) != crafts || k->s[c]->state != st)
        sk_fail(k, "the relay's dead session changed console %d (crafts %d -> %d, state %d -> %d, tick %ld)", c, crafts, alive_crafts(k->w[c]), st, k->s[c]->state, k->tick);
    netlink_free(t);
    k->nstale++;
}

void sk_watch_session(Sk *k, int c) {
    uint32_t t = netlink_token(k->s[c]->link);
    if (!t) return;
    if (k->tok[c] && t != k->tok[c] && k->s[c]->state == NS_ON) stale_session(k, c, k->tok[c]);
    k->tok[c] = t;
}

// ---- protocol version ----
typedef struct { Sk *k; uint64_t addr; } Probe;
static void probe_send(void *u, const void *d, size_t n) {
    Probe *p = (Probe *)u;
    relay_take(p->k->relay, p->addr, gput(d, n), n, sk_now(p->k));
}

// A HELLO of another protocol version from an address the relay has never seen: it must answer REFUSE (version)
// and nothing else, and no seat may change.
int sk_refuse_probe(Sk *k) {
    static const uint16_t ver[4] = { NET_PROTO_VER + 1, 0, NET_PROTO_VER - 1, 0xFFFF };
    static int gen;
    int v, p;
    NetLink *t = netlink_new(), *rx = netlink_new();
    for (v = 0; v < 4; v++) {
        uint8_t b[64], type;
        const uint8_t *d;
        size_t len;
        NetW w;
        Probe pr;
        int i, refused = 0, other = 0;
        RlSlot before[NET_PLAYERS + 1];
        for (p = 1; p <= NET_PLAYERS; p++) { before[p] = k->relay->slot[p]; before[p].link = NULL; }
        nw_init(&w, b, sizeof b);
        nw_u16(&w, ver[v]);
        nw_str(&w, "ZED", NET_NAME_LEN - 1);
        nw_str(&w, "", NET_CODE_LEN - 1);
        nw_u32(&w, 777u);
        nw_u8(&w, 0);
        k->nprobe = 0;
        pr.k = k;
        pr.addr = node_addr(SK_PROBE_NODE, ++gen % 100);
        netlink_reset(t, 0, sk_now(k));
        netlink_put(t, NM_HELLO, b, w.n, 1);
        netlink_flush(t, sk_now(k), 2, probe_send, &pr);
        netlink_reset(rx, 0, sk_now(k));
        for (i = 0; i < k->nprobe; i++) {
            if (netlink_take(rx, k->probe[i], (size_t)k->probeLen[i], sk_now(k)) < 0) { other++; continue; }
            while (netlink_next(rx, &type, &d, &len)) {
                if (type == NM_REFUSE && len >= 1 && d[0] == NET_REFUSE_VERSION) refused++;
                else other++;
            }
        }
        if (refused < 1 || other) sk_fail(k, "HELLO of version %u: %d refusals, %d other answers (tick %ld)", (unsigned)ver[v], refused, other, k->tick);
        for (p = 1; p <= NET_PLAYERS; p++) {
            RlSlot now = k->relay->slot[p];
            now.link = NULL;
            if (now.used != before[p].used || now.connected != before[p].connected || now.token != before[p].token ||
                now.addr != before[p].addr || strcmp(now.name, before[p].name) != 0)
                sk_fail(k, "HELLO of version %u changed seat %d (tick %ld)", (unsigned)ver[v], p, k->tick);
        }
    }
    netlink_free(t);
    netlink_free(rx);
    return k->why[0] == 0;
}
