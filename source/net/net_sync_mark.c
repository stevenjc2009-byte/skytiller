// net_sync_mark.c - the player's side of "look here" (NM_MARK): send a spot, keep the others', say
// where each one is now.
#include <string.h>
#include "net/net_sync_int.h"
#include "sim/bodies.h"
#include "sim/remote.h"

void netsync_mark_at(const World *w, int slot, Vec2d pos, NetMark *m) {
    Vec2d from;
    memset(m, 0, sizeof *m);
    if (slot >= 0 && slot < WORLD_MAX_CRAFTS && w->crafts[slot].alive) {
        m->uid = (uint32_t)w->crafts[slot].uid;
        pos = w->crafts[slot].pos;
    }
    m->body = (uint8_t)body_soi_at(pos, w->time);
    from = body_pos(m->body, w->time);
    m->x = pos.x - from.x;
    m->y = pos.y - from.y;
}

Vec2d netsync_mark_pos(const World *w, const NetMark *m) {
    int slot = m->uid ? world_find_uid(w, (int)m->uid) : -1;
    if (slot >= 0) return w->crafts[slot].pos;
    return v2d_add(body_pos(m->body, w->time), v2d(m->x, m->y));
}

static void keep(NetSync *s, int player, const NetMark *m) {
    s->mark[player].m = *m;
    s->mark[player].ms = s->now;
    s->mark[player].on = 1;
}

void ns_mark_rx(NetSync *s, const uint8_t *d, size_t n) {
    NetMark m;
    NetR r;
    if (n != 1 + NET_MARK_BYTES || d[0] < 1 || d[0] > NET_PLAYERS) { s->bad++; return; }
    nr_init(&r, d + 1, n - 1);
    if (!net_mark_read(&r, &m)) { s->bad++; return; }
    keep(s, d[0], &m);
}

int netsync_mark(NetSync *s, const NetMark *m) {
    uint8_t b[NET_MARK_BYTES];
    NetW o;
    if (s->state != NS_ON || m->body >= BODY_COUNT) return 0;
    if (s->markMs && s->now - s->markMs < NET_MARK_REST_MS) return 0;
    nw_init(&o, b, sizeof b);
    net_mark_write(&o, m);
    if (o.err || netlink_put(s->link, NM_MARK, b, o.n, 1) != 0) return 0;
    s->markMs = s->now ? s->now : 1;
    keep(s, s->player, m);
    return 1;
}

int netsync_mark_get(const NetSync *s, int player, NetMark *out, uint32_t *ageMs) {
    uint32_t age;
    if (s->state != NS_ON || player < 1 || player > NET_PLAYERS || !s->mark[player].on) return 0;
    age = s->now - s->mark[player].ms;
    if (age >= NET_MARK_MS) return 0;
    *out = s->mark[player].m;
    if (ageMs) *ageMs = age;
    return 1;
}
