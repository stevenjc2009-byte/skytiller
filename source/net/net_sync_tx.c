// net_sync_tx.c - what my crafts did this frame: whole crafts (shape), poses, crafts that are gone.
#include <math.h>
#include <string.h>
#include "net/net_sync_int.h"
#include "sim/debris_class.h"
#include "sim/parts.h"
#include "sim/remote.h"

#define MAX_ACC 500.0
#define SIG_FRAMES 4            // a craft's full signature is checked every so many frames
#define STATE_MASK (~(PS_SHIELDED | PS_FLAMEOUT | PS_DESTROYED))

static uint32_t mix(uint32_t h, uint32_t v) {
    int i;
    for (i = 0; i < 4; i++) { h = (h ^ (v & 255u)) * 16777619u; v >>= 8; }
    return h;
}

// Everything another console can see or needs, apart from the pose and slowly changing amounts.
static uint32_t signature(const Craft *c) {
    uint32_t h = 2166136261u;
    int i;
    h = mix(h, (uint32_t)c->kind | (uint32_t)c->nparts << 8);
    h = mix(h, (uint32_t)c->crew | (uint32_t)(c->nextStage & 255) << 8 | (uint32_t)(c->sas != 0) << 16);
    for (i = 0; i < (int)sizeof c->name && c->name[i]; i++) h = mix(h, (uint32_t)(uint8_t)c->name[i]);
    h = mix(h, c->been);                                          // what it has done, for who runs it next
    h = mix(h, (uint32_t)craft_kept(c));                          // KEEP, set here or asked by another player
    h = mix(h, (uint32_t)(c->rec.flown != 0) | (uint32_t)(c->rec.flying != 0) << 1 | (uint32_t)c->rec.by << 2);
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        int st = p->state & STATE_MASK, k = g_parts[p->def].kind;
        if (k == PK_ENGINE || k == PK_SRB) st &= ~PS_ACTIVE;      // lit engines travel with the pose
        h = mix(h, (uint32_t)p->def | (uint32_t)(uint8_t)p->parent << 8 | (uint32_t)st << 16 | (uint32_t)p->dockWith << 24);
        h = mix(h, (uint32_t)p->seated | (uint32_t)p->owner << 8 | (uint32_t)p->flip << 16 |
                   (uint32_t)(k == PK_CHUTE || k == PK_LEGS ? (int)(p->anim * 4.0f) & 15 : 0) << 24 | (uint32_t)p->ship << 28);
        h = mix(h, p->paint);
    }
    return h;
}

static int sendable(const Craft *c) {
    int i;
    if (c->needSplit || c->nparts < 1 || c->uid <= 0) return 0;
    for (i = 0; i < c->nparts; i++) if (c->parts[i].state & PS_DESTROYED) return 0;
    return 1;
}

static int slow(const Craft *c) { return c->parked || c->onRails; }

static size_t craft_bytes(NetSync *s, const Craft *c, uint32_t ver, uint8_t *b, size_t cap) {
    NetW o;
    nw_init(&o, b, cap);
    nw_u32(&o, (uint32_t)c->uid);
    nw_u32(&o, ver);
    if (net_craft_write(&o, c, s->w->time) != 0 || o.err) return 0;
    return o.n;
}

static void sent_craft(NetSync *s, NsTrack *t, const Craft *c) {
    t->version = NS_VER_NEXT(t->version, s->player);
    t->sig = signature(c);
    t->np = c->nparts;
    t->fullMs = s->now;
    if (!t->inRelay) t->owner = (uint8_t)s->player;
    t->inRelay = 1;
}

int ns_put_craft(NetSync *s, int slot, NsTrack *t) {
    const Craft *c = &s->w->crafts[slot];
    size_t n;
    if (!sendable(c)) return -1;
    n = craft_bytes(s, c, NS_VER_NEXT(t->version, s->player), s->buf, sizeof s->buf);
    if (!n || netlink_put(s->link, NM_CRAFT, s->buf, n, 1) != 0) return -1;
    sent_craft(s, t, c);
    return 0;
}

typedef struct { NsTrack *t; int slot; } Op;   // slot -1: GONE

static void put_gone(NetSync *s, NsTrack *t, uint8_t why) {
    uint8_t b[5];
    NetW o;
    nw_init(&o, b, sizeof b);
    nw_u32(&o, t->uid);
    nw_u8(&o, why);
    if (netlink_put(s->link, NM_GONE, b, 5, 1) == 0) t->dead = 1;
}

// All of one frame's changes in one message, so that nobody ever sees half a merge or half a split.
// 0 sent, 1 queue full (try next frame), -1 too big for one message.
static int put_group(NetSync *s, Op *op, int n, uint8_t why) {
    NetW o;
    int i;
    nw_init(&o, s->buf2, sizeof s->buf2);
    for (i = 0; i < n; i++) {
        if (op[i].slot >= 0) {
            const Craft *c = &s->w->crafts[op[i].slot];
            size_t k = craft_bytes(s, c, NS_VER_NEXT(op[i].t->version, s->player), s->buf, sizeof s->buf);
            if (!k) return -1;
            nw_u8(&o, NM_CRAFT);
            nw_u16(&o, (uint16_t)k);
            nw_bytes(&o, s->buf, k);
        } else {
            nw_u8(&o, NM_GONE);
            nw_u16(&o, 5);
            nw_u32(&o, op[i].t->uid);
            nw_u8(&o, why);
        }
    }
    if (o.err) return -1;
    if (netlink_put(s->link, NM_GROUP, s->buf2, o.n, 1) != 0) return 1;
    for (i = 0; i < n; i++) {
        if (op[i].slot >= 0) sent_craft(s, op[i].t, &s->w->crafts[op[i].slot]);
        else op[i].t->dead = 1;
    }
    return 0;
}

static void tx_crafts(NetSync *s) {
    World *w = s->w;
    Op op[WORLD_MAX_CRAFTS + NS_TRACKS], slowOp = { NULL, -1 };
    int i, n = 0, pass, owned = 0, grown = 0;
    uint32_t oldest = 0;
    uint8_t why;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        Craft *c = &w->crafts[i];
        NsTrack *t;
        if (!ns_mine(w, i)) continue;
        if ((t = ns_track(s, (uint32_t)c->uid, 1)) == NULL || t->dead) continue;
        owned++;
        if (!sendable(c)) continue;                      // next frame it has been split
        if (!t->inRelay || t->np != c->nparts || (((uint32_t)i + s->frame) % SIG_FRAMES == 0 && t->sig != signature(c))) {
            grown |= t->inRelay && c->nparts > t->np;
            op[n].t = t;
            op[n++].slot = i;
        } else if (s->now - t->fullMs >= (slow(c) ? NS_FULL_SLOW_MS : NS_FULL_MS) && s->now - t->fullMs > oldest) {
            oldest = s->now - t->fullMs;
            slowOp.t = t;
            slowOp.slot = i;
        }
    }
    why = grown ? NET_GONE_MERGED : NET_GONE_DESTROYED;
    for (i = 0; i < NS_TRACKS; i++) {
        NsTrack *t = &s->tr[i];
        int slot;
        if (!t->used || t->dead) continue;
        slot = world_find_uid(w, (int)t->uid);
        if (t->owner != s->player) { if (slot < 0 && !t->inRelay) t->used = 0; continue; }
        if (slot >= 0) continue;
        if (!t->inRelay) { t->used = 0; continue; }
        op[n].t = t;
        op[n++].slot = -1;
    }
    if (n >= 2 && put_group(s, op, n, why) >= 0) return;
    for (pass = 0; pass < 2; pass++)                     // room first when I am at my limit
        for (i = 0; i < n; i++) {
            int gone = op[i].slot < 0;
            if (gone != (pass == 0 ? owned >= w->net.cap : owned < w->net.cap)) continue;
            if (gone) put_gone(s, op[i].t, why);
            else ns_put_craft(s, op[i].slot, op[i].t);
        }
    if (n == 0 && slowOp.t && netlink_pending(s->link) < 8) ns_put_craft(s, slowOp.slot, slowOp.t);
}

// Forget the tracks whose GONE has arrived, and note what the relay is certain to have.
static void note_acked(NetSync *s) {
    int i;
    if (netlink_pending(s->link)) return;
    for (i = 0; i < NS_TRACKS; i++) {
        NsTrack *t = &s->tr[i];
        if (!t->used) continue;
        if (t->dead) t->used = 0;
        else if (t->inRelay) t->sure = 1;
    }
}

void ns_measure(NetSync *s) {
    World *w = s->w;
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        Craft *c = &w->crafts[i];
        NsTrack *t;
        Vec2d r, v;
        double h, R;
        if (!ns_mine(w, i) || (t = ns_track(s, (uint32_t)c->uid, 1)) == NULL) continue;
        r = v2d_sub(c->pos, body_pos(c->soi, w->time));
        v = v2d_sub(c->vel, body_vel(c->soi, w->time));
        h = w->time - t->t0;
        R = v2d_len(t->r0);
        if (!t->have0 || t->soi0 != c->soi || slow(c) || c->grounded || h < 0.004 || h > 0.3 || R < 1.0) {
            if (h != 0.0) t->acc = t->accRaw = v2d(0.0, 0.0);
        } else {
            Vec2d a = v2d_sub(v2d_scale(v2d_sub(v, t->v0), 1.0 / h),
                              v2d_scale(t->r0, -g_bodies[c->soi].gm / (R * R * R)));
            if (v2d_len(a) > MAX_ACC || !isfinite(a.x) || !isfinite(a.y)) a = v2d(0.0, 0.0);
            // Thrust lasts. A jump in speed (crash, undock push) shows up in one frame only: the copies must
            // not take it for an engine, or they fly off with it until the next pose.
            t->acc = v2d_add(v2d_scale(t->acc, 0.5), v2d_scale(v2d_len2(t->accRaw) < v2d_len2(a) ? t->accRaw : a, 0.5));
            t->accRaw = a;
        }
        t->r0 = r;
        t->v0 = v;
        t->soi0 = c->soi;
        t->t0 = w->time;
        t->have0 = 1;
    }
}

static int near_other(const World *w, const Craft *c) {
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *o = &w->crafts[i];
        if (o->alive && o->remote && o->kind != CRAFT_DEBRIS &&
            v2d_len2(v2d_sub(o->pos, c->pos)) < NS_NEAR * NS_NEAR) return 1;
    }
    return 0;
}

static void tx_poses(NetSync *s) {
    World *w = s->w;
    int k, n = 0;
    for (k = 0; k < WORLD_MAX_CRAFTS && n < NS_POSES; k++) {
        int i = (int)((s->frame + (uint32_t)k) % WORLD_MAX_CRAFTS);      // everybody gets a turn
        Craft *c = &w->crafts[i];
        NsTrack *t;
        uint32_t every;
        NetPose p;
        NetW o;
        uint8_t b[NS_POSE_BYTES];
        if (!ns_mine(w, i) || (t = ns_track(s, (uint32_t)c->uid, 0)) == NULL || !t->inRelay || t->dead) continue;
        every = slow(c) ? NS_POSE_SLOW_MS : near_other(w, c) ? NS_POSE_NEAR_MS
              : c->kind == CRAFT_DEBRIS ? NS_POSE_DEBRIS_MS : NS_POSE_MS;
        if (s->now - t->poseMs < every) continue;
        net_pose_get(c, w->time, (float)t->acc.x, (float)t->acc.y, &p);
        nw_init(&o, b, sizeof b);
        nw_u32(&o, t->uid);
        net_pose_write(&o, &p);
        if (o.err || netlink_put(s->link, NM_POSE, b, o.n, 0) != 0) continue;
        t->poseMs = s->now;
        n++;
    }
}

void ns_tx(NetSync *s) {
    const World *w = s->w;
    if (w->active >= 0 && ns_mine(w, w->active)) s->activeUid = (uint32_t)w->crafts[w->active].uid;
    note_acked(s);
    ns_hit_tx(s);            // before GONE: the other side only believes a hit by a craft it still has
    tx_crafts(s);
    ns_dock_tx(s);
    ns_flag_tx(s);
    tx_poses(s);
    ns_event_tx(s);
}
