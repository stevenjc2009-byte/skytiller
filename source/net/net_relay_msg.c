// net_relay_msg.c - what the relay does with each message from an established player.
// Crafts are opaque bytes here (uid is the first u32). A craft may be written only by its owner, or
// (unknown uid) by the player whose uid range it is in; POSE / EVENT / GONE / OWN only by the owner.
// A hit or a docking step goes to the one player it is for.
#include <stdlib.h>
#include <string.h>
#include "net/net_relay_int.h"

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

RlCraft *rl_find_craft(NetRelay *r, uint32_t uid) {
    int i;
    for (i = 0; i < RL_CRAFTS; i++)
        if (r->craft[i].data && r->craft[i].uid == uid) return &r->craft[i];
    return NULL;
}

int rl_owned(const NetRelay *r, int player) {
    int i, n = 0;
    for (i = 0; i < RL_CRAFTS; i++) n += r->craft[i].data && r->craft[i].owner == player;
    return n;
}

void rl_give(NetRelay *r, RlCraft *c, int newOwner) {
    (void)r;
    if (c->first == newOwner) c->first = 0;
    else if (c->first == 0) c->first = c->owner;
    c->owner = (uint8_t)newOwner;
}

void rl_own_msg(NetRelay *r, uint32_t uid, int owner) {
    RlCraft *c = rl_find_craft(r, uid);
    int p;
    (void)owner;                                     // c->owner is already set
    for (p = 1; p <= NET_PLAYERS && c; p++) rl_put_own(r, p, c);
}

static void forward(NetRelay *r, int from, uint8_t type, const uint8_t *d, size_t n, int reliable) {
    int p;
    for (p = 1; p <= NET_PLAYERS; p++)
        if (p != from) rl_put(r, p, type, d, n, reliable);
}

// The 24 slots are shared out: 12 each for one or two players, 8 for three, 6 for four (a hand over may go
// past that, up to RL_OWN_MAX).
static int own_max(const NetRelay *r) {
    int p, n = 0;
    for (p = 1; p <= NET_PLAYERS; p++) n += r->slot[p].connected;
    return n <= 2 ? RL_OWN_MAX : RL_CRAFTS / n;
}

// His crafts that count: those he only looks after for a player who is away do not.
static int own_count(const NetRelay *r, int from) {
    int i, n = 0;
    for (i = 0; i < RL_CRAFTS; i++) {
        const RlCraft *c = &r->craft[i];
        uint32_t m = c->uid / NET_UID_STRIDE;
        if (c->data && c->owner == from) n += m < 1 || m > NET_PLAYERS || (int)m == from || r->slot[m].connected;
    }
    return n;
}

static void on_craft(NetRelay *r, int from, const uint8_t *d, size_t n) {
    uint32_t uid;
    RlCraft *c;
    uint8_t *copy;
    int p;
    if (n < 8 || n > NET_MSG_MAX) return;
    uid = rd32(d);
    c = rl_find_craft(r, uid);
    if (c) {
        if (c->owner != from) return;
    } else {
        int i;
        if (uid / NET_UID_STRIDE != (uint32_t)from) return;
        for (i = 0; i < RL_DEAD_N; i++)              // sent before he knew that it was docked on and is gone
            if (r->dead[i] == uid) return;
        if (own_count(r, from) >= own_max(r)) return;
        for (i = 0; i < RL_CRAFTS && r->craft[i].data; i++) {}
        if (i == RL_CRAFTS) return;
        c = &r->craft[i];
    }
    copy = (uint8_t *)malloc(n);
    if (!copy) return;
    memcpy(copy, d, n);
    if (c->data) free(c->data);
    else {
        c->uid = uid;
        c->owner = (uint8_t)from;
        c->first = 0;
        c->ghost = 0;
        rl_log(r, "craft: %s uid=%u bytes=%u crafts=%d", r->slot[from].name, (unsigned)uid, (unsigned)n, relay_crafts(r) + 1);
    }
    c->data = copy;
    c->len = (uint16_t)n;
    r->dirty = 1;
    r->slot[from].lateCraft &= ~(1u << (c - r->craft));      // his own copy is the newest there is
    for (p = 1; p <= NET_PLAYERS; p++) if (p != from) rl_put_craft(r, p, c);
}

static void on_gone(NetRelay *r, int from, const uint8_t *d, size_t n) {
    RlCraft *c;
    int p;
    if (n != 5) return;
    c = rl_find_craft(r, rd32(d));
    if (!c || c->owner != from) return;
    free(c->data);
    c->data = NULL;
    c->ghost = 0;
    r->dirty = 1;
    r->dead[r->ndead++ % RL_DEAD_N] = c->uid;
    rl_log(r, "gone: uid=%u why=%u crafts=%d", (unsigned)rd32(d), (unsigned)d[4], relay_crafts(r));
    for (p = 1; p <= NET_PLAYERS; p++) {
        r->slot[p].lateCraft &= ~(1u << (c - r->craft));
        r->slot[p].lateOwn &= ~(1u << (c - r->craft));
        if (p != from) rl_put_gone(r, p, rd32(d), d[4]);
    }
}

static void on_own(NetRelay *r, int from, const uint8_t *d, size_t n) {
    RlCraft *c;
    int to;
    if (n != 5) return;
    c = rl_find_craft(r, rd32(d));
    to = d[4];
    if (!c || c->owner != from || to < 1 || to > NET_PLAYERS || to == from) return;
    if (!r->slot[to].connected || rl_owned(r, to) >= RL_OWN_MAX) return;
    c->owner = (uint8_t)to;
    c->first = 0;                                    // an explicit hand over is not "taken while away"
    c->ghost = 0;                                    // ... and not kept for a displaced player either
    r->dirty = 1;
    rl_own_msg(r, c->uid, to);
}

static void on_warp(NetRelay *r, int from, const uint8_t *d, size_t n) {
    NetR rd;
    RlSlot *s = &r->slot[from];
    uint8_t want, can, scene;
    double stop;
    nr_init(&rd, d, n);
    want = nr_u8(&rd);
    can = nr_u8(&rd);
    stop = nr_f64(&rd);
    scene = nr_u8(&rd);
    if (rd.err || nr_left(&rd) || scene > NET_SCENE_RIDE) return;
    // stopAt: NaN, infinity or a time long gone (it would pin the world at 1x for everybody) means "none".
    // can needs no check: it is a level, 0..255, and the level rule cuts it to the table.
    if (!(stop == stop) || stop > 1e300 || stop < r->time - RL_STOP_PAST_S) stop = 1e300;
    s->want = want;
    s->can = can;
    s->stopAt = stop;
    if (s->scene != scene) {
        s->scene = scene;
        rl_players_msg(r);
        r->dirty = 1;
    }
}

static void on_flag(NetRelay *r, int from, const uint8_t *d, size_t n) {
    NetR rd;
    RlFlag *f = NULL;
    uint8_t body;
    double ang;
    char label[RL_LABEL];
    int i;
    memset(label, 0, sizeof label);                  // all of it is saved
    nr_init(&rd, d, n);
    body = nr_u8(&rd);
    ang = nr_f64(&rd);
    nr_str(&rd, label, sizeof label);
    if (rd.err || nr_left(&rd) || r->slot[from].flags >= RL_FLAGS_EACH) return;
    for (i = 0; i < RL_FLAGS && !f; i++) if (!r->flag[i].used) f = &r->flag[i];
    if (!f) return;                                  // 32 flags at most
    f->used = 1;
    f->body = body;
    f->ang = ang;
    memcpy(f->label, label, sizeof f->label);
    r->nflag++;
    r->slot[from].flags++;
    r->dirty = 1;
    for (i = 1; i <= NET_PLAYERS; i++) if (i != from) rl_put_flag(r, i, f);
}

// Checked whole first, so a broken one changes nothing. One that is only not all his (a craft in it was handed on
// meanwhile) applies none of its CRAFTs, but still its GONEs of his own crafts: the sender has already removed those
// here, nothing ever tells the relay again (the group was acked), and the others would keep a copy for good.
static void on_group(NetRelay *r, int from, const uint8_t *d, size_t n) {
    int pass, notAllHis = 0;
    for (pass = 0; pass < 2; pass++) {
        size_t at = 0;
        while (at < n) {
            size_t len;
            if (n - at < 3) return;
            len = (size_t)d[at + 1] | (size_t)d[at + 2] << 8;
            if (len > n - at - 3 || (d[at] != NM_CRAFT && d[at] != NM_GONE)) return;
            if (!pass && len >= 4) {
                RlCraft *c = rl_find_craft(r, rd32(d + at + 3));
                if (c && c->owner != from) notAllHis = 1;
            }
            if (pass && d[at] == NM_CRAFT && !notAllHis) on_craft(r, from, d + at + 3, len);
            else if (pass && d[at] == NM_GONE) on_gone(r, from, d + at + 3, len);   // on_gone checks that it is his
            at += 3 + len;
        }
    }
}

// A message for one player that another player sent. A console that stopped listening (frozen, a bad line) must not have its
// reliable queue filled with them: past RL_THIRD_MAX they are dropped (the sender asks again, or it does not matter), and
// CRAFT / OWN / GONE / the burst keep their room.
static void put_third(NetRelay *r, int to, uint8_t type, const uint8_t *d, size_t n) {
    if (to >= 1 && to <= NET_PLAYERS && r->slot[to].link && netlink_pending(r->slot[to].link) > RL_THIRD_MAX) return;
    rl_put(r, to, type, d, n, 1);
}

void rl_dispatch(NetRelay *r, int from, uint8_t type, const uint8_t *d, size_t n, uint32_t now) {
    RlCraft *c;
    RlSlot *s = &r->slot[from];
    // HIT, DOCK_*, UNDOCK, OWN, WARP, EVENT and PING have a bucket each (rl_allow_class, limits in net_relay_int.h).
    // HIT / DOCK / UNDOCK / EVENT / PING are counted once the message is found valid (a broken one costs nothing);
    // WARP and OWN are counted first (they are parsed in their handlers). Over the limit = dropped, no answer.
    switch (type) {
    case NM_PING:
        if (n >= 4 && rl_allow_class(s, RLC_PING, now)) {
            uint8_t b[16];
            NetW w;
            nw_init(&w, b, sizeof b);
            nw_u32(&w, rd32(d));
            nw_u32(&w, now);
            nw_f64(&w, r->time);
            rl_put(r, from, NM_PONG, b, w.n, 0);
        }
        break;
    case NM_GROUP: on_group(r, from, d, n); break;
    case NM_WARP: if (rl_allow_class(s, RLC_WARP, now)) on_warp(r, from, d, n); break;
    case NM_CRAFT: on_craft(r, from, d, n); break;
    case NM_GONE: on_gone(r, from, d, n); break;
    case NM_OWN: if (rl_allow_class(s, RLC_OWN, now)) on_own(r, from, d, n); break;
    case NM_POSE:
        // Also of a craft whose CRAFT is still on its way here: the other console keeps it until that comes.
        if (n >= 4 && ((c = rl_find_craft(r, rd32(d))) != NULL ? c->owner == from : rd32(d) / NET_UID_STRIDE == (uint32_t)from))
            forward(r, from, type, d, n, 0);
        break;
    case NM_EVENT:
        if (n >= 5 && (c = rl_find_craft(r, rd32(d + 1))) != NULL && c->owner == from && rl_allow_class(s, RLC_EVENT, now)) forward(r, from, type, d, n, 0);
        break;
    // For one player only: the owner of the craft that was hit / B / A / the craft to undock from.
    case NM_HIT: if (rl_hit_ok(r, from, d, n) && rl_allow_class(s, RLC_HIT, now)) put_third(r, rl_owner_of(r, rd32(d + 4)), type, d, n); break;
    case NM_DOCK_REQ: if (rl_dock_ok(r, from, type, d, n) && rl_allow_class(s, RLC_DOCK, now)) put_third(r, rl_owner_of(r, rd32(d + 6)), type, d, n); break;
    case NM_DOCK_OK: if (rl_dock_ok(r, from, type, d, n) && rl_allow_class(s, RLC_DOCK, now)) put_third(r, rl_owner_of(r, rd32(d)), type, d, n); break;
    case NM_UNDOCK:
        if (rl_dock_ok(r, from, type, d, n) && rl_allow_class(s, RLC_UNDOCK, now)) {
            uint8_t b[7];
            memcpy(b, d, 6);
            b[6] = (uint8_t)from;
            put_third(r, rl_owner_of(r, rd32(d)), type, b, 7);
        }
        break;
    case NM_SAY: rl_on_say(r, from, d, n, now); break;
    case NM_MARK: rl_on_mark(r, from, d, n, now); break;
    case NM_MARKCLR: rl_on_markclr(r, from, n); break;
    case NM_SITE_CLAIM: rl_on_site_claim(r, from, d, n, now); break;
    case NM_SITE_RELEASE: rl_on_site_release(r, from, n, now); break;
    case NM_SAYTEXT: rl_on_saytext(r, from, d, n, now); break;
    case NM_KEEP: rl_on_keep(r, from, d, n, now); break;
    case NM_RACE: rl_on_race(r, from, d, n, now); break;
    case NM_FLAG: on_flag(r, from, d, n); break;
    case NM_BYE: rl_disconnect(r, from, "bye", now); break;
    default: break;                                  // HELLO again, relay-only types: ignored
    }
}
