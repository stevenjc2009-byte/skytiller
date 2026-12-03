// net_sync_hit.c - the small messages about things that happen: crashes, effects, flags.
#include <math.h>
#include <string.h>
#include "net/net_sync_int.h"
#include "sim/net_hit.h"
#include "sim/parts.h"
#include "sim/remote.h"

#define EVENTS_PER_FRAME 2
#define EVENT_FAR 3000.0        // m: an effect is not shown farther than this from its craft

void ns_hit_tx(NetSync *s) {
    int i;
    for (i = 0; i < s->w->net.nhits; i++) {
        const NetHit *h = &s->w->net.hits[i];
        uint8_t b[56];
        NetW o;
        nw_init(&o, b, sizeof b);
        nw_u32(&o, (uint32_t)h->from);
        nw_u32(&o, (uint32_t)h->to);
        nw_u16(&o, (uint16_t)h->partFrom);
        nw_u16(&o, (uint16_t)h->partTo);
        nw_f32(&o, h->vin);
        nw_f32(&o, h->vt);
        nw_f32(&o, h->px);
        nw_f32(&o, h->py);
        nw_f32(&o, h->nx);
        nw_f32(&o, h->ny);
        nw_f32(&o, h->impulse);
        nw_f64(&o, h->t);
        netlink_put(s->link, NM_HIT, b, o.n, 1);
    }
}

void ns_hit_rx(NetSync *s, const uint8_t *d, size_t n) {
    NetR r;
    NetHit h;
    uint32_t from, to;
    int src;
    nr_init(&r, d, n);
    from = nr_u32(&r);
    to = nr_u32(&r);
    h.partFrom = nr_u16(&r);
    h.partTo = nr_u16(&r);
    h.vin = nr_f32(&r);
    h.vt = nr_f32(&r);
    h.px = nr_f32(&r);
    h.py = nr_f32(&r);
    h.nx = nr_f32(&r);
    h.ny = nr_f32(&r);
    h.impulse = nr_f32(&r);
    h.t = nr_f64(&r);
    src = r.err ? -1 : world_find_uid(s->w, (int)from);
    if (src < 0 || !s->w->crafts[src].remote) { s->bad++; return; }      // only another player's craft hits mine
    h.from = (int)from;
    h.to = (int)to;
    net_hit_apply(s->w, &h);
}

static int shown(EventType t) {
    return t == EV_EXPLODE || t == EV_SEPARATE || t == EV_CHUTE_OPEN || t == EV_CHUTE_RIP || t == EV_BURNUP ||
           t == EV_CHUTE_CUT || t == EV_DOCKED || t == EV_SHATTER;
}

void ns_event_tx(NetSync *s) {
    World *w = s->w;
    int i, n = 0;
    for (i = s->evMark; i < w->nevents && n < EVENTS_PER_FRAME; i++) {
        const WorldEvent *e = &w->events[i];
        const Craft *c;
        Vec2d d;
        uint8_t b[40];
        NetW o;
        if (!shown(e->type) || e->craft < 0 || e->craft >= WORLD_MAX_CRAFTS) continue;
        c = &w->crafts[e->craft];
        if (c->remote || c->uid <= 0) continue;
        d = v2d_sub(v2d_add(e->pos, v2d_scale(e->vel, w->time - e->t)), c->pos);
        if (v2d_len(d) > EVENT_FAR) continue;
        nw_init(&o, b, sizeof b);
        nw_u8(&o, (uint8_t)e->type);
        nw_u32(&o, (uint32_t)c->uid);
        nw_f64(&o, d.x);
        nw_f64(&o, d.y);
        nw_f32(&o, e->size);
        nw_u16(&o, (uint16_t)e->part);
        netlink_put(s->link, NM_EVENT, b, o.n, 0);
        n++;
    }
}

void ns_event_rx(NetSync *s, const uint8_t *d, size_t n) {
    NetR r;
    uint32_t uid;
    uint8_t type;
    int slot, part;
    Vec2d q;
    float size;
    nr_init(&r, d, n);
    type = nr_u8(&r);
    uid = nr_u32(&r);
    q.x = nr_f64(&r);
    q.y = nr_f64(&r);
    size = nr_f32(&r);
    part = nr_u16(&r);
    if (r.err || !shown((EventType)type) || !(v2d_len(q) <= EVENT_FAR) || !(size >= 0.0f && size < 200.0f) || part >= P_COUNT) {
        s->bad++;
        return;
    }
    slot = world_find_uid(s->w, (int)uid);
    if (slot < 0 || !s->w->crafts[slot].remote) return;
    world_push_event(s->w, (EventType)type, v2d_add(s->w->crafts[slot].pos, q), s->w->crafts[slot].vel, size, slot, part);
}

static int find_flag(const World *w, int body, double ang) {
    int i;
    for (i = 0; i < w->nflags; i++)
        if (w->flags[i].body == body && fabs(w->flags[i].ang - ang) < 1e-6) return i;
    return -1;
}

void ns_flag_tx(NetSync *s) {
    World *w = s->w;
    int i;
    s->flagKnown &= (1u << w->nflags) - 1u;              // a flag taken down again
    for (i = 0; i < w->nflags; i++) {
        const Flag *f = &w->flags[i];
        uint8_t b[32];
        NetW o;
        if (f->body < 0 || (s->flagKnown & 1u << i)) continue;
        nw_init(&o, b, sizeof b);
        nw_u8(&o, (uint8_t)f->body);
        nw_f64(&o, f->ang);
        nw_str(&o, f->label, sizeof f->label - 1);
        if (netlink_put(s->link, NM_FLAG, b, o.n, 1) != 0) return;
        s->flagKnown |= 1u << i;
    }
}

void ns_flag_rx(NetSync *s, const uint8_t *d, size_t n) {
    NetR r;
    Flag f;
    World *w = s->w;
    int i;
    memset(&f, 0, sizeof f);
    nr_init(&r, d, n);
    f.body = nr_u8(&r);
    f.ang = nr_f64(&r);
    nr_str(&r, f.label, sizeof f.label);
    if (r.err || f.body >= BODY_COUNT || fabs(f.ang) > 100.0) { s->bad++; return; }
    i = find_flag(w, f.body, f.ang);
    if (i < 0) {
        if (w->nflags >= WORLD_MAX_FLAGS) return;
        i = w->nflags++;
        w->flags[i] = f;
    }
    s->flagKnown |= 1u << i;
}
