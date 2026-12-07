// net_relay_late.c - a player's queue may be full for a moment (a slow link, a big joining burst).
// Crafts, owners, removals, flags and the player list must not be lost then: a bit remembers what did
// not fit and the stored state, the newest there is, is sent as soon as there is room. A removal has no
// stored state, so those wait in a short list; a player whose list overflows is disconnected (rejoining
// sends everything anew).
#include <string.h>
#include "net/net_relay_int.h"

void rl_late_reset(RlSlot *s) {
    s->lateCraft = s->lateOwn = s->lateFlag = 0;
    s->ngone = 0;
    s->latePlayers = s->lateRace = 0;
    s->lateMark = 0;
    s->lateSites = 0;
}

static int here(const NetRelay *r, int player) { return r->slot[player].connected && r->slot[player].established; }

static int send5(NetRelay *r, int player, uint8_t type, uint32_t uid, uint8_t v) {
    uint8_t b[8];
    NetW w;
    nw_init(&w, b, sizeof b);
    nw_u32(&w, uid);
    nw_u8(&w, v);
    return rl_put(r, player, type, b, w.n, 1);
}

int rl_flag_bytes(const RlFlag *f, uint8_t *b, size_t cap) {
    NetW w;
    nw_init(&w, b, cap);
    nw_u8(&w, f->body);
    nw_f64(&w, f->ang);
    nw_str(&w, f->label, RL_LABEL - 1);
    return w.err ? 0 : (int)w.n;
}

void rl_put_craft(NetRelay *r, int player, RlCraft *c) {
    if (here(r, player) && rl_put(r, player, NM_CRAFT, c->data, c->len, 1))
        r->slot[player].lateCraft |= 1u << (c - r->craft);
}

// Not before a craft that still waits: the new owner must have the newest copy first.
void rl_put_own(NetRelay *r, int player, RlCraft *c) {
    RlSlot *s = &r->slot[player];
    uint32_t bit = 1u << (c - r->craft);
    if (!here(r, player)) return;
    if ((s->lateCraft & bit) || send5(r, player, NM_OWN, c->uid, c->owner)) s->lateOwn |= bit;
}

void rl_put_gone(NetRelay *r, int player, uint32_t uid, uint8_t why) {
    RlSlot *s = &r->slot[player];
    if (!here(r, player) || !send5(r, player, NM_GONE, uid, why)) return;
    if (s->ngone >= RL_GONE_N) { s->ngone = RL_GONE_N + 1; return; }   // too many: see rl_pump_late
    s->goneQ[s->ngone] = uid;
    s->goneWhy[s->ngone++] = why;
}

void rl_put_flag(NetRelay *r, int player, RlFlag *f) {
    uint8_t b[64];
    int n = rl_flag_bytes(f, b, sizeof b);
    if (n && here(r, player) && rl_put(r, player, NM_FLAG, b, (size_t)n, 1))
        r->slot[player].lateFlag |= 1u << (f - r->flag);
}

void rl_pump_late(NetRelay *r, int player, uint32_t now) {
    RlSlot *s = &r->slot[player];
    uint8_t b[96];
    int i, n;
    if (s->ngone > RL_GONE_N) { rl_disconnect(r, player, "too slow", now); return; }
    if (netlink_pending(s->link) > RL_BURST_ROOM) return;
    if (s->latePlayers) {
        n = rl_players_bytes(r, b, sizeof b);
        if (n && rl_put(r, player, NM_PLAYERS, b, (size_t)n, 1)) return;
        s->latePlayers = 0;
    }
    if (s->lateRace) {
        if (rl_put_race(r, player)) return;
        s->lateRace = 0;
    }
    if (s->lateSites) {                              // the site table: as it is now
        if (rl_put_sites(r, player)) return;
        s->lateSites = 0;
    }
    for (i = 1; i <= NET_PLAYERS; i++) {             // a mark, or that it is gone: the state it is now
        if (!(s->lateMark & (1u << (i - 1)))) continue;
        if (rl_put_mark(r, player, i)) return;
        s->lateMark &= (uint8_t)~(1u << (i - 1));
    }
    while (s->ngone) {
        if (send5(r, player, NM_GONE, s->goneQ[0], s->goneWhy[0])) return;
        s->ngone--;
        memmove(s->goneQ, s->goneQ + 1, s->ngone * sizeof s->goneQ[0]);
        memmove(s->goneWhy, s->goneWhy + 1, s->ngone * sizeof s->goneWhy[0]);
    }
    for (i = 0; i < RL_CRAFTS; i++) {
        const RlCraft *c = &r->craft[i];
        uint32_t bit = 1u << i;
        if (!((s->lateCraft | s->lateOwn) & bit)) continue;
        if (netlink_pending(s->link) > RL_BURST_ROOM) return;
        if (c->data && (s->lateCraft & bit) && rl_put(r, player, NM_CRAFT, c->data, c->len, 1)) return;
        s->lateCraft &= ~bit;
        if (c->data && (s->lateOwn & bit) && send5(r, player, NM_OWN, c->uid, c->owner)) return;
        s->lateOwn &= ~bit;
    }
    for (i = 0; i < RL_FLAGS; i++) {
        if (!(s->lateFlag & (1u << i))) continue;
        n = r->flag[i].used ? rl_flag_bytes(&r->flag[i], b, sizeof b) : 0;
        if (n && rl_put(r, player, NM_FLAG, b, (size_t)n, 1)) return;
        s->lateFlag &= ~(1u << i);
    }
}
