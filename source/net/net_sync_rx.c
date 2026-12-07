// net_sync_rx.c - other players' crafts arriving, moving, changing hands, and the resync after a join.
#include <math.h>
#include <string.h>
#include "net/net_sync_int.h"
#include "sim/collide_craft.h"
#include "sim/parts.h"
#include "sim/remote.h"

#define GRACE_M 40.0            // a craft I just got passes through others this close for a moment

// Is `ver` a version I know, so that nobody changed the craft since I had it?
static int known_version(const NetSync *s, const NsTrack *t, uint32_t ver) {
    if (ver == t->version || ver == t->seenVer) return 1;
    return (int)(ver & 7) == s->player && (int32_t)(ver - t->version) <= 0;
}

static void pose_of(const Craft *c, double t, RemotePose *p) {
    memset(p, 0, sizeof *p);
    p->soi = c->soi;
    p->landed = c->grounded;
    p->rails = c->onRails;
    p->splashed = c->floating;
    p->r = v2d_sub(c->pos, body_pos(c->soi, t));
    p->v = v2d_sub(c->vel, body_vel(c->soi, t));
    p->rot = c->rot;
    p->angv = c->angv;
    p->t = t;
}

// New shape for a craft shown here: where it is and how it moves stays.
static void reshape(Craft *o, const Craft *c) {
    static Craft keep;   // large: not on the small 3DS stack
    Vec2d d = v2d_rot(v2d((double)(c->com.x - o->com.x), (double)(c->com.y - o->com.y)), o->rot);
    keep = *o;
    *o = *c;
    o->alive = 1;
    o->pos = v2d_add(keep.pos, d);
    o->vel = keep.vel;
    o->rot = keep.rot;
    o->angv = keep.angv;
    o->soi = keep.soi;
    o->onRails = keep.onRails;
    o->orbit = keep.orbit;
    o->grounded = keep.grounded;
    o->floating = keep.floating;
    o->parked = keep.parked;
    o->parkRel = v2d_add(keep.parkRel, d);
    o->altitude = keep.altitude;
    o->dockLock = keep.dockLock;
    o->ncGroup = keep.ncGroup;
    o->ncTime = keep.ncTime;
    o->remote = keep.remote;
    o->netAcc = keep.netAcc;
    o->netErr = keep.netErr;
    o->netErrRot = keep.netErrRot;
    o->netT = keep.netT;
    o->netHold = keep.netHold;
    memcpy(o->netTouch, keep.netTouch, sizeof o->netTouch);
    memcpy(o->netTouchT, keep.netTouchT, sizeof o->netTouchT);
    memcpy(o->netHitT, keep.netHitT, sizeof o->netHitT);
    memcpy(o->netHitV, keep.netHitV, sizeof o->netHitV);
    o->netV0 = keep.netV0;
    o->netV1 = keep.netV1;
}

static void on_pose(NetSync *s, const uint8_t *d, size_t n);

// The CRAFT of a new craft is resent until it gets here; its POSEs may have come long before. The newest is
// kept, so that a new craft is shown where it is now and not where it was when the CRAFT was first sent.
static void early_keep(NetSync *s, uint32_t uid, const uint8_t *d, size_t n) {
    int i, k = 0;
    if (n > NS_POSE_BYTES) return;
    for (i = 0; i < NS_EARLY; i++) {
        if (s->early[i].uid == uid) { k = i; break; }
        if (s->now - s->early[i].ms > s->now - s->early[k].ms) k = i;
    }
    s->early[k].uid = uid;
    s->early[k].ms = s->now;
    s->early[k].n = (uint8_t)n;
    memcpy(s->early[k].b, d, n);
}

static void early_use(NetSync *s, uint32_t uid) {
    int i;
    for (i = 0; i < NS_EARLY; i++) {
        if (s->early[i].uid != uid) continue;
        s->early[i].uid = 0;
        if (s->now - s->early[i].ms <= NS_EARLY_MS) on_pose(s, s->early[i].b, s->early[i].n);
        return;
    }
}

// A craft's bytes for player `owner`. force: also over a craft of mine (resync: the relay's copy counts).
// Returns its slot, -1 = refused / no room / kept mine.
int ns_apply_craft(NetSync *s, uint32_t uid, uint32_t ver, const uint8_t *d, size_t n, int owner, int force) {
    static Craft c;
    NetR r;
    double t;
    RemotePose p;
    NsTrack *tr;
    int slot;
    World *w = s->w;
    nr_init(&r, d, n);
    if (net_craft_read(&r, &c, &t) != 0 || nr_left(&r) || (uint32_t)c.uid != uid || uid < NET_UID_STRIDE ||
        fabs(t - w->time) > NS_CRAFT_T_MAX) { s->bad++; return -1; }
    slot = world_find_uid(w, (int)uid);
    if (slot >= 0 && !w->crafts[slot].remote) {
        if (!force) return -1;
        world_give_away(w, slot, owner);
        slot = world_find_uid(w, (int)uid);
    }
    if ((tr = ns_track(s, uid, 1)) == NULL) { s->bad++; return -1; }
    // One of my own from before a restart of the game: the next one I make must not get its uid again.
    if (uid / NET_UID_STRIDE == (uint32_t)s->player && w->nextUid <= (int)uid) w->nextUid = (int)uid + 1;
    tr->version = tr->seenVer = ver;
    tr->inRelay = tr->sure = 1;
    tr->dead = 0;
    pose_of(&c, t, &p);
    if (slot >= 0) {
        p.acc = w->crafts[slot].netAcc;
        reshape(&w->crafts[slot], &c);
    } else {
        slot = world_add_remote(w, &c, owner);
        if (slot < 0) return -1;
        early_use(s, uid);
    }
    remote_pose(w, slot, &p);
    return slot;
}

// Nobody has told whose it is yet: the one in whose uid range it is (never me: mine would be here).
static int maker(const NetSync *s, uint32_t uid) {
    uint32_t p = uid / NET_UID_STRIDE;
    if (p >= 1 && p <= NET_PLAYERS && (int)p != s->player) return (int)p;
    return ns_other(s) ? ns_other(s) : s->player == 1 ? 2 : 1;
}

static void on_craft(NetSync *s, const uint8_t *d, size_t n) {
    NetR r;
    uint32_t uid, ver;
    NsTrack *t;
    int slot, owner;
    nr_init(&r, d, n);
    uid = nr_u32(&r);
    ver = nr_u32(&r);
    if (r.err) { s->bad++; return; }
    t = ns_track(s, uid, 0);
    if (s->syncing && t) {
        t->seen = 1;
        if (t->owner == s->player && known_version(s, t, ver) && t->used) {   // mine is at least as new
            t->seenVer = ver;
            return;
        }
    }
    slot = world_find_uid(s->w, (int)uid);
    owner = slot >= 0 && s->w->crafts[slot].remote ? s->w->crafts[slot].remote
          : t && t->owner && t->owner != s->player ? t->owner : maker(s, uid);
    if (slot >= 0 && ns_mine(s->w, slot)) {
        int i, grp = s->w->crafts[slot].uid;
        if (!s->syncing) return;              // it is mine: what was said about it before is old
        // Somebody changed my craft while I was away: theirs counts, so pieces of it that only I know go.
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
            NsTrack *q = ns_mine(s->w, i) ? ns_track(s, (uint32_t)s->w->crafts[i].uid, 0) : NULL;
            if (i != slot && q && !q->sure && s->w->crafts[i].ncGroup == grp) s->w->crafts[i].alive = 0;
        }
    }
    ns_apply_craft(s, uid, ver, d + r.n, n - r.n, owner, s->syncing);
    if ((t = ns_track(s, uid, 0)) != NULL) {
        t->seen = 1;
        if (!t->owner || t->owner == s->player) t->owner = (uint8_t)owner;
    }
}

static void on_pose(NetSync *s, const uint8_t *d, size_t n) {
    NetR r;
    NetPose q;
    RemotePose p;
    uint32_t uid;
    int slot, i, k = 0, lit = 0;
    Craft *c;
    nr_init(&r, d, n);
    uid = nr_u32(&r);
    if (net_pose_read(&r, &q) != 0 || r.err) { s->bad++; return; }
    slot = world_find_uid(s->w, (int)uid);
    if (slot < 0 && uid) early_keep(s, uid, d, n);
    if (slot < 0 || !s->w->crafts[slot].remote) return;
    c = &s->w->crafts[slot];
    if (fabs(q.t - s->w->time) > 1e9) return;   // not a pose: its guess runs off the map
    p.soi = q.soi;
    p.landed = (q.flags & NP_LANDED) != 0;
    p.rails = (q.flags & NP_ONRAILS) != 0;
    p.splashed = (q.flags & NP_SPLASHED) != 0;
    p.r = v2d(q.rx, q.ry);
    p.v = v2d(q.vx, q.vy);
    p.acc = v2d((double)q.ax, (double)q.ay);
    p.rot = (double)q.rot;
    p.angv = (double)q.angv;
    p.t = q.t;
    if (!remote_pose(s->w, slot, &p)) return;
    c->rcsOn = (q.flags & NP_RCS) != 0;
    c->throttle = q.throttle;
    for (i = 0; i < c->nparts; i++) {            // which engines are lit, to draw the flames
        Part *e = &c->parts[i];
        int kind = g_parts[e->def].kind, on;
        if (kind != PK_ENGINE && kind != PK_SRB) continue;
        on = k < 32 && (q.firing >> k & 1u);
        k++;
        if (on) { e->state = (uint8_t)((e->state | PS_ACTIVE) & ~PS_FLAMEOUT); lit = 1; }
        else if (e->state & PS_ACTIVE) e->state |= PS_FLAMEOUT;
    }
    c->thrustNow = lit ? (float)(v2d_len(p.acc) * (double)c->mass) : 0.0f;
    if (lit && c->thrustNow <= 0.0f) c->thrustNow = 1.0f;
}

static void on_gone(NetSync *s, const uint8_t *d, size_t n) {
    NetR r;
    uint32_t uid;
    NsTrack *t;
    int slot;
    nr_init(&r, d, n);
    uid = nr_u32(&r);
    nr_u8(&r);
    if (r.err) { s->bad++; return; }
    slot = world_find_uid(s->w, (int)uid);
    t = ns_track(s, uid, 0);
    if (slot >= 0) {
        // Mine, handed over: the new owner has merged it already and this GONE got here before the OWN did.
        if (!s->w->crafts[slot].remote && !(t && t->giveTo)) return;
        s->w->crafts[slot].alive = 0;
    }
    if (t) t->used = 0;
}

// A remote craft became mine. Not pushed apart from what it overlaps just now, and mine to fly if it
// is what I flew, or what I rode in, and I have nothing else in hand.
void ns_gain(NetSync *s, int slot) {
    World *w = s->w;
    Craft *c = &w->crafts[slot];
    NsTrack *t = ns_track(s, (uint32_t)c->uid, 1);
    int i, own = (uint32_t)c->uid == s->activeUid;
    if (t) {
        t->owner = (uint8_t)s->player;
        t->inRelay = t->sure = 1;
        t->have0 = 0;
        t->sig = 0;                  // sent again at once, so its version is mine from here
        t->np = 0;
        t->giveTo = 0;
    }
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        Craft *o = &w->crafts[i];
        if (i != slot && o->alive && v2d_len(v2d_sub(o->pos, c->pos)) < GRACE_M + (double)(o->halfExtent + c->halfExtent))
            collide_craft_mark_pair(c, o);
    }
    for (i = 0; i < c->nparts && !own; i++) own = c->parts[i].owner == s->player;
    if (own && !(w->active >= 0 && w->crafts[w->active].alive) && c->kind != CRAFT_DEBRIS) {
        netsync_fly(s, slot);
        c->dockLock = 3.0f;
    }
}

static void on_own(NetSync *s, const uint8_t *d, size_t n) {
    NetR r;
    uint32_t uid;
    int to, slot;
    NsTrack *t;
    World *w = s->w;
    nr_init(&r, d, n);
    uid = nr_u32(&r);
    to = nr_u8(&r);
    if (r.err || to < 1 || to > NET_PLAYERS) { s->bad++; return; }
    slot = world_find_uid(w, (int)uid);
    t = ns_track(s, uid, slot >= 0);
    if (!t) return;
    t->giveTo = 0;
    t->owner = (uint8_t)to;
    t->inRelay = 1;
    if (slot < 0) return;
    if (to == s->player) {
        if (w->crafts[slot].remote) {
            world_take_over(w, slot);
            ns_gain(s, slot);
            ns_dock_gained(s, uid);
        }
    } else if (!w->crafts[slot].remote) {
        world_give_away(w, slot, to);
    } else w->crafts[slot].remote = to;
}

// Everything the relay has was sent. What it does not have is gone, unless it can not have heard of it yet.
void ns_synced(NetSync *s) {
    World *w = s->w;
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        Craft *c = &w->crafts[i];
        NsTrack *t;
        if (!c->alive) continue;
        t = ns_track(s, (uint32_t)c->uid, 0);
        if (t && t->seen) continue;
        if (c->remote) { c->alive = 0; if (t) t->used = 0; continue; }
        if (t && t->sure && !s->keepOld) { c->alive = 0; t->used = 0; continue; }
        if (t) t->used = 0;
        if ((uint32_t)c->uid / NET_UID_STRIDE != (uint32_t)s->player) {     // the relay only takes new ones of my range
            if ((uint32_t)c->uid == s->activeUid) s->activeUid = (uint32_t)w->nextUid;
            c->uid = w->nextUid++;
        }
    }
    for (i = 0; i < NS_TRACKS; i++) {
        NsTrack *t = &s->tr[i];
        if (!t->used) continue;
        if (t->seen) { t->dead = 0; if (t->owner == s->player) t->sig = 0; }
        else t->used = 0;
    }
    s->keepOld = 0;
    if (!(w->active >= 0 && w->crafts[w->active].alive) && s->activeUid) {
        int slot = world_find_uid(w, (int)s->activeUid);
        if (slot >= 0) netsync_fly(s, slot);
    }
}

static void on_group(NetSync *s, const uint8_t *d, size_t n) {
    size_t at = 0;
    while (n - at >= 3) {
        size_t len = (size_t)d[at + 1] | (size_t)d[at + 2] << 8;
        if (len > n - at - 3) { s->bad++; return; }
        if (d[at] == NM_CRAFT) on_craft(s, d + at + 3, len);
        else if (d[at] == NM_GONE) on_gone(s, d + at + 3, len);
        else { s->bad++; return; }
        at += 3 + len;
    }
}

void ns_rx(NetSync *s, uint8_t type, const uint8_t *d, size_t n) {
    switch (type) {
    case NM_CRAFT: on_craft(s, d, n); break;
    case NM_POSE: on_pose(s, d, n); break;
    case NM_GONE: on_gone(s, d, n); break;
    case NM_OWN: on_own(s, d, n); break;
    case NM_GROUP: on_group(s, d, n); break;
    case NM_HIT: ns_hit_rx(s, d, n); break;
    case NM_DOCK_REQ: case NM_DOCK_OK: case NM_UNDOCK: ns_on_dock(s, type, d, n); break;
    case NM_EVENT: ns_event_rx(s, d, n); break;
    case NM_FLAG: ns_flag_rx(s, d, n); break;
    default: s->bad++; break;
    }
}
