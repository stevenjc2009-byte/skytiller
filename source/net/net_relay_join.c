// net_relay_join.c - HELLO / WELCOME / REFUSE, leaving, the joiner's burst of stored state.
//
// Join rules: identity = (clientId, name). Same identity again gets its old id and crafts. A HELLO
// repeated before the first datagram with the token came back just resends the WELCOME. A HELLO
// from a connected, recently active address is a late duplicate and is ignored; from a silent one
// (client restarted) or from another address with the right identity it starts a fresh session
// with a new token. The joiner gets PLAYERS, every stored craft (+ OWN) and every flag only after
// its first datagram carrying the token came back, so a forged HELLO cannot make the relay send a
// big reply to somebody else: before that the reply is one WELCOME (41 bytes for a 28 byte HELLO).
#include <string.h>
#include "net/net_relay_int.h"

typedef struct { NetRelay *r; uint64_t addr; } Out;
static void out_send(void *user, const void *d, size_t n) {
    Out *o = (Out *)user;
    o->r->send(o->r->user, o->addr, d, n);
}

void rl_refuse(NetRelay *r, uint64_t addr, uint8_t why, uint32_t now) {
    uint8_t b[2];
    Out o;
    o.r = r;
    o.addr = addr;
    netlink_reset(r->scratch, 0, now);
    b[0] = why;
    b[1] = NET_PROTO_VER;
    netlink_put(r->scratch, NM_REFUSE, b, 2, 0);
    netlink_flush(r->scratch, now, 1, out_send, &o);
    if (now - r->refuseLogAt >= 1000 || r->refuseLogAt == 0) {
        r->refuseLogAt = now ? now : 1;
        rl_log(r, "refuse: reason %u", (unsigned)why);
    }
}

int rl_players_bytes(const NetRelay *r, uint8_t *buf, size_t cap) {
    NetW w;
    int i, n = 0;
    nw_init(&w, buf, cap);
    for (i = 1; i <= NET_PLAYERS; i++) n += r->slot[i].used;
    nw_u8(&w, (uint8_t)n);
    for (i = 1; i <= NET_PLAYERS; i++) {
        const RlSlot *s = &r->slot[i];
        if (!s->used) continue;
        nw_u8(&w, (uint8_t)i);
        nw_str(&w, s->name, NET_NAME_LEN - 1);
        nw_u8(&w, s->connected);
        nw_u8(&w, s->scene);
        nw_u8(&w, s->pad);
    }
    return w.err ? 0 : (int)w.n;
}

void rl_players_msg(NetRelay *r) {
    uint8_t b[RL_PLAYERS_BYTES];
    int i, n = rl_players_bytes(r, b, sizeof b);
    for (i = 1; i <= NET_PLAYERS && n; i++)
        if (r->slot[i].connected && r->slot[i].established && rl_put(r, i, NM_PLAYERS, b, (size_t)n, 1)) r->slot[i].latePlayers = 1;   // full: again later
}

void rl_pump_burst(NetRelay *r, RlSlot *s) {
    while (s->burstOn && netlink_pending(s->link) <= RL_BURST_ROOM) {
        uint32_t pos = s->burstPos;
        uint8_t b[96];
        NetW w;
        int rc = 0;
        nw_init(&w, b, sizeof b);
        if (pos == 0) {
            int n = rl_players_bytes(r, b, sizeof b);
            rc = netlink_put(s->link, NM_PLAYERS, b, (size_t)n, 1);
        } else if (pos <= 2 * RL_CRAFTS) {
            const RlCraft *c = &r->craft[(pos - 1) / 2];
            if (c->data) {
                if ((pos - 1) % 2 == 0) {
                    rc = netlink_put(s->link, NM_CRAFT, c->data, c->len, 1);
                } else {
                    nw_u32(&w, c->uid);
                    nw_u8(&w, c->owner);
                    rc = netlink_put(s->link, NM_OWN, b, w.n, 1);
                }
            }
        } else if (pos <= 2 * RL_CRAFTS + RL_FLAGS) {
            const RlFlag *f = &r->flag[pos - 1 - 2 * RL_CRAFTS];
            if (f->used) {
                rc = netlink_put(s->link, NM_FLAG, b, (size_t)rl_flag_bytes(f, b, sizeof b), 1);
            }
        } else if (pos == 2 + 2 * RL_CRAFTS + RL_FLAGS) {
            rc = rl_put_sites(r, (int)(s - r->slot));   // who holds which launch site
        } else if (pos == 1 + 2 * RL_CRAFTS + RL_FLAGS) {
            rc = r->race.state ? rl_put_race(r, (int)(s - r->slot)) : 0;
        } else {
            if (netlink_put(s->link, NM_SYNCED, b, 0, 1)) return;
            s->burstOn = 0;
            rl_marks_to(r, (int)(s - r->slot));    // the marks up now, sent as room allows
            break;
        }
        if (rc) return;                              // queue full: carry on next step
        s->burstPos++;
    }
}

static void send_welcome(NetRelay *r, RlSlot *s, uint32_t now) {
    uint8_t b[32];
    NetW w;
    nw_init(&w, b, sizeof b);
    nw_u32(&w, s->token);
    nw_u8(&w, (uint8_t)(s - r->slot));
    nw_u8(&w, s->pad);
    nw_f64(&w, r->time);
    nw_u32(&w, now);
    netlink_put(s->link, NM_WELCOME, b, w.n, 1);
    rl_flush(r, s, now);
}

static void fresh_session(NetRelay *r, RlSlot *s, uint64_t addr, uint32_t now) {
    int i;
    for (i = 0; i < RL_DEAD_N; i++)                // nothing of the old session is on its way, and a console
        if (r->dead[i] / NET_UID_STRIDE == (uint32_t)(s - r->slot)) r->dead[i] = 0;   // just switched on counts from 1 again
    s->token = rl_new_token(r, now);
    netlink_reset(s->link, s->token, now);
    s->addr = addr;
    s->established = 0;
    s->burstOn = 0;
    s->burstPos = 0;
    s->lastRx = now;
    s->rxMilli = 300000;
    s->rxLast = now;
    rl_class_reset(s, now);
    rl_late_reset(s);
    s->clockAt = now - RL_CLOCK_MS;
}

// Give crafts to the player who just connected: their own that were handed over while away
// (first == them), then crafts of a player who is not here.
static void adopt(NetRelay *r, int p) {
    int i;
    for (i = 0; i < RL_CRAFTS; i++) {
        RlCraft *c = &r->craft[i];
        if (!c->data) continue;
        if (c->owner != p && (c->first == p || !r->slot[c->owner].connected)) {
            rl_give(r, c, p);
            rl_own_msg(r, c->uid, p);
        }
    }
}

// A stranger takes the seat of a player who is away: the ships that were his (handed over while he was away, or
// still held for him) must not go to the stranger, and must not be lost either. They are marked with his identity
// (clientId + name, the same two keys a seat is found by) and he gets them back when he sits down again, in any seat.
static int ghost_of(NetRelay *r, uint32_t cid, const char *name) {
    int i;
    for (i = 0; i < RL_GHOSTS; i++)
        if (r->ghost[i].used && r->ghost[i].clientId == cid && strcmp(r->ghost[i].name, name) == 0) return i;
    return -1;
}

static void displace(NetRelay *r, int id) {
    RlSlot *s = &r->slot[id];
    int i, g = -1;
    for (i = 0; i < RL_CRAFTS; i++) {
        RlCraft *c = &r->craft[i];
        if (!c->data || (c->first != id && c->owner != id)) continue;
        if (g < 0 && (g = ghost_of(r, s->clientId, s->name)) < 0) {
            int k;
            for (k = 0; k < RL_GHOSTS && r->ghost[k].used; k++) {}
            if (k == RL_GHOSTS) {                    // all taken: the one displaced longest ago is forgotten
                int j;
                k = r->ghostNext++ % RL_GHOSTS;
                for (j = 0; j < RL_CRAFTS; j++) if (r->craft[j].ghost == k + 1) r->craft[j].ghost = 0;
            }
            memcpy(r->ghost[k].name, s->name, sizeof r->ghost[k].name);
            r->ghost[k].clientId = s->clientId;
            r->ghost[k].used = 1;
            g = k;
        }
        if (c->first == id) c->first = 0;
        c->ghost = (uint8_t)(g + 1);
    }
}

// He sits down again (any seat): what was kept for him comes back.
static void regain(NetRelay *r, int p, uint32_t cid, const char *name) {
    int i, g = ghost_of(r, cid, name);
    if (g < 0) return;
    for (i = 0; i < RL_CRAFTS; i++) {
        RlCraft *c = &r->craft[i];
        if (!c->data || c->ghost != g + 1) continue;
        c->ghost = 0;
        if (c->owner != p) {
            rl_give(r, c, p);
            rl_own_msg(r, c->uid, p);
        }
        c->first = 0;                                // his again, not "taken while away" from the one who held it
    }
    r->ghost[g].used = 0;
}

static int same_text(const char *a, const char *b, size_t n) {
    unsigned diff = 0;
    size_t i;
    for (i = 0; i < n; i++) diff |= (unsigned char)a[i] ^ (unsigned char)b[i];
    return diff == 0;
}

void rl_hello(NetRelay *r, uint64_t addr, const uint8_t *d, size_t n, uint32_t now) {
    NetR rd;
    char name[NET_NAME_LEN], code[NET_CODE_LEN];
    uint16_t ver;
    uint32_t cid;
    uint8_t wantPad;
    int i, id = 0;
    RlSlot *s;
    nr_init(&rd, d, n);
    ver = nr_u16(&rd);
    nr_str(&rd, name, sizeof name);
    nr_str(&rd, code, sizeof code);
    cid = nr_u32(&rd);
    wantPad = nr_u8(&rd);
    if (rd.err || nr_left(&rd) != 0) return;
    if (ver != NET_PROTO_VER) { rl_refuse(r, addr, NET_REFUSE_VERSION, now); return; }
    if (r->code[0]) {
        char pad[NET_CODE_LEN], want[NET_CODE_LEN];
        memset(pad, 0, sizeof pad); memset(want, 0, sizeof want);
        memcpy(pad, code, strnlen(code, sizeof pad - 1)); memcpy(want, r->code, strnlen(r->code, sizeof want - 1));
        if (!same_text(pad, want, sizeof pad)) { rl_lock_bad(r, addr, now); rl_refuse(r, addr, NET_REFUSE_CODE, now); return; }
        rl_lock_good(r, addr);
    }
    if (!name[0]) strcpy(name, "Player");
    for (i = 1; i <= NET_PLAYERS; i++)          // somebody else says hello from a playing client's address: forged
        if (r->slot[i].connected && r->slot[i].addr == addr && now - r->slot[i].lastRx < RL_STALE_MS &&
            (r->slot[i].clientId != cid || strcmp(r->slot[i].name, name) != 0)) return;
    for (i = 1; i <= NET_PLAYERS; i++)
        if (r->slot[i].used && r->slot[i].clientId == cid && strcmp(r->slot[i].name, name) == 0) id = i;
    if (id) {
        s = &r->slot[id];
        if (s->connected) {
            if (s->addr == addr) {
                if (!s->established) { netlink_kick(s->link, now); rl_flush(r, s, now); return; }
                if (now - s->lastRx < RL_STALE_MS) return;          // late duplicate of an old HELLO
            }
            fresh_session(r, s, addr, now);                          // restart, or the same client elsewhere
            if (now - r->refuseLogAt >= 1000 || r->refuseLogAt == 0) {   // throttled like REFUSE: a flood must not fill the log
                r->refuseLogAt = now ? now : 1;
                rl_log(r, "rejoin: %s player=%d (new session)", s->name, id);
            }
            send_welcome(r, s, now);
            r->dirty = 1;
            return;
        }
    } else {
        for (i = 1; i <= NET_PLAYERS && !id; i++) if (!r->slot[i].used) id = i;
        for (i = 1; i <= NET_PLAYERS && !id; i++) if (!r->slot[i].connected) id = i;
        if (!id) { rl_refuse(r, addr, NET_REFUSE_FULL, now); return; }
    }
    if (id < 1 || id > NET_PLAYERS) return;
    s = &r->slot[id];
    for (i = 1; i <= NET_PLAYERS; i++)                               // nobody else may keep this address
        if (i != id && r->slot[i].connected && r->slot[i].addr == addr) rl_disconnect(r, i, "address taken", now);
    if (!s->used || s->clientId != cid || strcmp(s->name, name) != 0) {      // a new person in this seat
        unsigned taken = 0;                          // four seats, four pads: there is always a free one
        for (i = 1; i <= NET_PLAYERS; i++) if (i != id && r->slot[i].used) taken |= 1u << r->slot[i].pad;
        s->pad = (uint8_t)(wantPad % NET_PLAYERS);
        while (taken >> s->pad & 1u) s->pad = (uint8_t)((s->pad + 1) % NET_PLAYERS);
        if (s->used) rl_race_gone(r, id, 1, now);    // the race was the one's who sat here before
        if (s->used) displace(r, id);                // ships handed over while he was away are not this stranger's to adopt
        strcpy(s->name, name);
        s->clientId = cid;
        s->flags = 0;
    }
    s->used = 1;
    s->connected = 1;
    s->scene = NET_SCENE_LOBBY;
    s->want = 0;
    s->can = 255;
    s->stopAt = 1e300;
    fresh_session(r, s, addr, now);
    regain(r, id, cid, name);
    adopt(r, id);
    rl_site_enter(r, id);                            // his launch site, before WELCOME says his pad
    rl_log(r, "join: %s player=%d players=%d", s->name, id, relay_players(r));
    send_welcome(r, s, now);
    rl_players_msg(r);
    r->dirty = 1;
}

void rl_disconnect(NetRelay *r, int id, const char *why, uint32_t now) {
    RlSlot *s = &r->slot[id];
    int i, other = 0;
    if (!s->connected) return;
    s->connected = 0;
    s->established = 0;
    s->burstOn = 0;
    s->addr = 0;
    s->scene = NET_SCENE_LOBBY;
    s->want = 0;
    s->can = 255;
    s->stopAt = 1e300;
    for (i = 1; i <= NET_PLAYERS; i++)               // the one who has the most room
        if (r->slot[i].connected && (!other || rl_owned(r, i) < rl_owned(r, other))) other = i;
    rl_log(r, "leave: %s player=%d (%s) players=%d", s->name, id, why, relay_players(r));
    if (other) {
        for (i = 0; i < RL_CRAFTS; i++) {
            RlCraft *c = &r->craft[i];
            if (c->data && c->owner == id) {
                rl_give(r, c, other);
                rl_own_msg(r, c->uid, other);
            }
        }
    }
    rl_race_gone(r, id, strcmp(why, "bye") == 0, now);
    rl_mark_gone(r, id);
    rl_site_leave(r, id);
    rl_players_msg(r);
    r->dirty = 1;
}
