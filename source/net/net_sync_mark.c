// net_sync_mark.c - the player's side of "look here" (NM_MARK, NM_MARKCLR): send a spot, keep the others' until
// they clear them or leave, say where each one is now. Also KEEP asked of another player's console (NM_KEEP).
#include <string.h>
#include "net/net_sync_int.h"
#include "sim/bodies.h"
#include "sim/debris_class.h"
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
    if (s->state != NS_ON || player < 1 || player > NET_PLAYERS || !s->mark[player].on) return 0;
    *out = s->mark[player].m;
    if (ageMs) *ageMs = s->now - s->mark[player].ms;
    return 1;
}

void ns_markclr_rx(NetSync *s, const uint8_t *d, size_t n) {
    if (n != 1 || d[0] < 1 || d[0] > NET_PLAYERS) { s->bad++; return; }
    s->mark[d[0]].on = 0;
}

int netsync_mark_clear(NetSync *s) {
    if (s->state != NS_ON || !s->mark[s->player].on) return 0;
    if (netlink_put(s->link, NM_MARKCLR, NULL, 0, 1) != 0) return 0;
    s->mark[s->player].on = 0;
    return 1;
}

int netsync_keep(NetSync *s, uint32_t uid, int on) {
    uint8_t b[5];
    NetW o;
    int slot;
    if (s->state != NS_ON || !s->w || (slot = world_find_uid(s->w, (int)uid)) < 0) return 0;
    if (ns_mine(s->w, slot)) {                       // mine: at once, the others see it with its next CRAFT
        craft_set_kept(&s->w->crafts[slot], on != 0);
        return 1;
    }
    nw_init(&o, b, sizeof b);
    nw_u32(&o, uid);
    nw_u8(&o, (uint8_t)(on != 0));
    return !o.err && netlink_put(s->link, NM_KEEP, b, o.n, 1) == 0;
}

// [uid, on, who asked]. Only a craft that is still mine is changed; one handed on meanwhile is asked again.
void ns_keep_rx(NetSync *s, const uint8_t *d, size_t n) {
    uint32_t uid;
    int slot;
    if (n != 6 || d[4] > 1 || d[5] < 1 || d[5] > NET_PLAYERS) { s->bad++; return; }
    uid = (uint32_t)d[0] | (uint32_t)d[1] << 8 | (uint32_t)d[2] << 16 | (uint32_t)d[3] << 24;
    slot = world_find_uid(s->w, (int)uid);
    if (slot >= 0 && ns_mine(s->w, slot)) craft_set_kept(&s->w->crafts[slot], d[4]);
}
