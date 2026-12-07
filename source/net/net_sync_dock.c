// net_sync_dock.c - docking and undocking between two players, and handing crafts over.
//
// The player with the lower id merges; the other becomes a passenger. Step by step:
//   ports meet -> (lower id: DOCK_REQ) -> higher id: newest CRAFT of B, DOCK_OK, OWN(B -> lower)
//   -> the relay's OWN reaches both: B changes owner -> the lower id merges: GROUP { CRAFT A, GONE B }.
// Every step is one relay message, so whoever drops out in between leaves each craft with one owner.
// Part.owner remembers who brought which part. A craft all of whose parts another connected player
// brought is handed to that player: that is the undock, and the repair after any interruption.
#include <math.h>
#include <string.h>
#include "net/net_sync_int.h"
#include "sim/dock.h"
#include "sim/remote.h"

#define TAG_MS 250
#define MEET_M 6.0              // m between the two ports when the merge is asked for
#define MERGE_M 30.0            // ... and when it happens

int ns_give(NetSync *s, uint32_t uid, int player) {
    NsTrack *t = ns_track(s, uid, 0);
    int slot = world_find_uid(s->w, (int)uid);
    uint8_t b[5];
    NetW o;
    if (!t || slot < 0 || !ns_mine(s->w, slot) || t->giveTo || !t->inRelay || t->dead) return -1;
    if (ns_put_craft(s, slot, t) != 0) return -1;          // the new owner starts from the newest state
    nw_init(&o, b, sizeof b);
    nw_u32(&o, uid);
    nw_u8(&o, (uint8_t)player);
    if (netlink_put(s->link, NM_OWN, b, 5, 1) != 0) return -1;
    t->giveTo = (uint8_t)player;
    t->giveMs = s->now;
    if (s->w->crafts[slot].dockLock < NS_GIVE_MS / 1000.0f)        // the new owner may merge it any moment: nobody docks it here meanwhile
        s->w->crafts[slot].dockLock = NS_GIVE_MS / 1000.0f;
    return 0;
}

static void tag(Craft *c, int player) {
    int i;
    for (i = 0; i < c->nparts; i++) if (!c->parts[i].owner) c->parts[i].owner = (uint8_t)player;
}

static Vec2d part_pos(const Craft *c, int i) {
    Vec2d q = v2d((double)(c->parts[i].x - c->com.x), (double)(c->parts[i].y - c->com.y));
    return v2d_add(c->pos, v2d_rot(q, c->rot));
}

static int free_port(const Craft *c, int i) {
    Vec2f pt, nm;
    return i >= 0 && i < c->nparts && dock_face(c, i, &pt, &nm);
}

// Both crafts here, with free ports this close? Returns 1.
static int meet(const World *w, int ia, int pa, int ib, int pb, double dist) {
    const Craft *a, *b;
    if (ia < 0 || ib < 0 || ia == ib) return 0;
    a = &w->crafts[ia];
    b = &w->crafts[ib];
    return free_port(a, pa) && free_port(b, pb) && a->nparts + b->nparts <= CRAFT_MAX_PARTS &&
           v2d_len(v2d_sub(part_pos(a, pa), part_pos(b, pb))) < dist;
}

static void dock_msg(NetSync *s, uint8_t type, uint32_t a, int pa, uint32_t b, int pb) {
    uint8_t m[20];
    NetW o;
    nw_init(&o, m, sizeof m);
    nw_u32(&o, a);
    nw_u16(&o, (uint16_t)pa);
    nw_u32(&o, b);
    nw_u16(&o, (uint16_t)pb);
    if (type == NM_DOCK_OK) nw_u32(&o, ns_track(s, b, 0) ? ns_track(s, b, 0)->version : 0);
    netlink_put(s->link, type, m, o.n, 1);
}

// My craft B goes to the player who merges it into A.
static void give_b(NetSync *s, uint32_t a, int pa, uint32_t b, int pb) {
    World *w = s->w;
    int ia = world_find_uid(w, (int)a), ib = world_find_uid(w, (int)b);
    NsTrack *t = ns_track(s, b, 0);
    if (!t || t->giveTo || !t->inRelay || ia < 0 || !w->crafts[ia].remote || ib < 0 || !ns_mine(w, ib)) return;
    if (w->crafts[ib].needSplit || !meet(w, ia, pa, ib, pb, MEET_M)) return;
    tag(&w->crafts[ib], s->player);
    if (ns_put_craft(s, ib, t) != 0) return;
    dock_msg(s, NM_DOCK_OK, a, pa, b, pb);
    ns_give(s, b, w->crafts[ia].remote);
}

// B became mine (OWN): join it on, or give it back.
void ns_dock_gained(NetSync *s, uint32_t uid) {
    World *w = s->w;
    int ia, ib;
    if (!s->dock.on || s->dock.b != uid) return;
    s->dock.on = 0;
    ia = world_find_uid(w, (int)s->dock.a);
    ib = world_find_uid(w, (int)uid);
    if (ib < 0) return;
    if (ia >= 0 && ns_track(s, s->dock.a, 0) && ns_track(s, s->dock.a, 0)->giveTo) return;   // A is on its way to someone else: the relay would refuse the merge, and A with it
    if (ia < 0 || !ns_mine(w, ia) || w->crafts[ia].needSplit || s->now - s->dock.ms > 2 * NS_GIVE_MS ||
        !meet(w, ia, s->dock.pa, ib, s->dock.pb, MERGE_M)) return;        // ns_dock_tx hands it back
    tag(&w->crafts[ia], s->player);
    dock_merge(w, ia, s->dock.pa, ib, s->dock.pb);
}

// No part of c is mine and a connected player brought some? Returns that player (the first), 0 = no.
static int all_of(const NetSync *s, const Craft *c) {
    int i, p, to = 0;
    for (i = 0; i < c->nparts; i++) {
        p = c->parts[i].owner;
        if (p < 1 || p > NET_PLAYERS || p == s->player) return 0;
        if (!to && s->who[p].connected) to = p;
    }
    return to;
}

// A craft of mine to fly after the one I flew was handed back.
static void fly_next(NetSync *s) {
    World *w = s->w;
    int i, k;
    if (w->active >= 0 && w->crafts[w->active].alive) return;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        if (c->alive && c->remote)                  // I ride in a ship another player flies now
            for (k = 0; k < c->nparts; k++) if (c->parts[k].owner == s->player) return;
    }
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        if (!ns_mine(w, i) || c->kind != CRAFT_ROCKET) continue;
        for (k = 0; k < c->nparts; k++)
            if (c->parts[k].owner == s->player) { netsync_fly(s, i); return; }
    }
}

// The ship I am handing over: mine again (or still) without the relay's OWN = it did not happen.
static void hand_step(NetSync *s) {
    int slot;
    NsTrack *t;
    if (!s->handUid) return;
    slot = world_find_uid(s->w, (int)s->handUid);
    t = ns_track(s, s->handUid, 0);
    if (slot >= 0 && ns_mine(s->w, slot) && t && t->giveTo) return;
    s->giveFail = slot >= 0 && ns_mine(s->w, slot);
    s->handUid = 0;
}

// A hand over is undecided while its OWN may still come: the relay may have it and only the answer is late. The 5 s are counted
// only while the line is up (a silent one is neither "yes" nor "refused"), and while it is undecided nobody docks the ship here:
// the new owner can merge it any moment, and a dock here as well would give its parts twice.
static void give_step(NetSync *s) {
    int i;
    for (i = 0; i < NS_TRACKS; i++) {
        NsTrack *t = &s->tr[i];
        int slot;
        if (!t->used || !t->giveTo) continue;
        if (netlink_dead(s->link, s->now + NET_TIMEOUT_MS - NS_QUIET_MS)) t->giveMs = s->now;   // silent for NS_QUIET_MS: the clock waits
        else if (s->now - t->giveMs > NS_GIVE_MS) t->giveTo = 0;                                // not confirmed: the relay refused it
        slot = t->giveTo ? world_find_uid(s->w, (int)t->uid) : -1;
        if (slot >= 0 && s->w->crafts[slot].dockLock < 1.0f) s->w->crafts[slot].dockLock = 1.0f;
    }
}

void ns_dock_tx(NetSync *s) {
    World *w = s->w;
    int i, p;
    give_step(s);
    hand_step(s);
    if (s->dock.on && s->now - s->dock.ms > 2 * NS_GIVE_MS) s->dock.on = 0;
    if (w->net.dockA && w->net.dockB) {
        uint32_t a = (uint32_t)w->net.dockA, b = (uint32_t)w->net.dockB;
        int ib = world_find_uid(w, (int)b), other = ib >= 0 ? w->crafts[ib].remote : 0;
        if (other && s->who[other].connected &&
            (s->now - s->dockMs > NS_DOCK_MS || a != s->dockA || b != s->dockB)) {
            s->dockMs = s->now;
            s->dockA = a;
            s->dockB = b;
            if (s->player < other) dock_msg(s, NM_DOCK_REQ, a, w->net.dockPa, b, w->net.dockPb);
            else give_b(s, b, w->net.dockPb, a, w->net.dockPa);
        }
    }
    if (s->now - s->tagMs < TAG_MS) return;
    s->tagMs = s->now;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (ns_mine(w, i) && !w->crafts[i].needSplit && (p = all_of(s, &w->crafts[i])) != 0 &&
            !(s->dock.on && s->dock.b == (uint32_t)w->crafts[i].uid)) ns_give(s, (uint32_t)w->crafts[i].uid, p);
    fly_next(s);
}

// The port to let go of for player p. A port asked for by number may be any pair in the ship, his or not;
// 0xFFFF = the first joint between p's parts and others.
// -1: there is none, the port asked for is no longer docked, or p brought nothing to this ship.
static int undock_port(const Craft *c, int port, int p) {
    int i;
    for (i = 0; i < c->nparts && c->parts[i].owner != p; i++) {}
    if (i == c->nparts) return -1;
    if (port != 0xFFFF) return port >= 0 && port < c->nparts && dock_is_docked(c, port) ? port : -1;
    for (i = 0; i < c->nparts; i++)
        if (c->parts[i].dockWith && c->parts[i].owner == p && c->parts[c->parts[i].dockWith - 1].owner != p) return i;
    return -1;
}

void ns_on_dock(NetSync *s, uint8_t type, const uint8_t *d, size_t n) {
    NetR r;
    uint32_t a, b;
    uint16_t pa, pb;
    int slot, port, other;
    nr_init(&r, d, n);
    a = nr_u32(&r);
    pa = nr_u16(&r);
    if (type == NM_UNDOCK) {
        other = nr_u8(&r);                         // who asks, as the relay knows him
        if (r.err || other < 1 || other > NET_PLAYERS) { s->bad++; return; }
        slot = world_find_uid(s->w, (int)a);
        if (slot < 0 || !ns_mine(s->w, slot) || s->w->crafts[slot].needSplit) return;
        port = undock_port(&s->w->crafts[slot], pa, other);
        if (port >= 0) world_undock(s->w, slot, port);
        s->tagMs = s->now - TAG_MS;
        return;
    }
    b = nr_u32(&r);
    pb = nr_u16(&r);
    if (r.err) { s->bad++; return; }
    slot = world_find_uid(s->w, (int)(type == NM_DOCK_REQ ? a : b));      // the other one's craft
    other = slot >= 0 ? s->w->crafts[slot].remote : 0;
    if (type == NM_DOCK_REQ) { if (other && s->player > other) give_b(s, a, pa, b, pb); }
    else if (s->player < other) {
        s->dock.on = 1;
        s->dock.a = a;
        s->dock.pa = pa;
        s->dock.b = b;
        s->dock.pb = pb;
        s->dock.ms = s->now;
    }
}

int netsync_passenger(const NetSync *s) {
    const World *w = s->w;
    const Craft *c;
    int i, p, best = 0;
    if (!w || s->state != NS_ON || w->active < 0 || !ns_mine(w, w->active)) return 0;
    c = &w->crafts[w->active];
    for (i = 0; i < c->nparts; i++) {
        p = c->parts[i].owner;
        if (p >= 1 && p <= NET_PLAYERS && p != s->player && s->who[p].connected &&
            s->who[p].scene == NET_SCENE_RIDE && (!best || p < best)) best = p;
    }
    return best;
}

int netsync_hand_over(NetSync *s) {
    int p = netsync_passenger(s);
    if (!p) return NS_HAND_NOBODY;
    if (s->warpNow || s->want || s->lockThrottle) return NS_HAND_WARP;
    if (s->syncing || s->handUid || s->w->crafts[s->w->active].needSplit) return NS_HAND_WAIT;
    if (ns_give(s, (uint32_t)s->w->crafts[s->w->active].uid, p) != 0) return NS_HAND_WAIT;
    s->handUid = (uint32_t)s->w->crafts[s->w->active].uid;
    return NS_HAND_OK;
}

int netsync_hand_failed(NetSync *s) {
    int f = s->giveFail;
    s->giveFail = 0;
    return f;
}

int netsync_riding(const NetSync *s) {
    const World *w = s->w;
    int i, k;
    if (!w || !s->player) return -1;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        if (!c->alive || !c->remote) continue;
        if ((uint32_t)c->uid == s->activeUid) return i;
        for (k = 0; k < c->nparts; k++) if (c->parts[k].owner == s->player) return i;
    }
    return -1;
}

int netsync_request_undock(NetSync *s, uint32_t uid, uint16_t port) {
    int slot = s->w ? world_find_uid(s->w, (int)uid) : -1;
    uint8_t b[6];
    NetW o;
    if (slot < 0 || !s->w->crafts[slot].remote || s->state != NS_ON || s->lockThrottle) return 0;
    nw_init(&o, b, sizeof b);
    nw_u32(&o, uid);
    nw_u16(&o, port);
    return netlink_put(s->link, NM_UNDOCK, b, o.n, 1) == 0;
}
