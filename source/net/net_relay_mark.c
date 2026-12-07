// net_relay_mark.c - a spot on the map a player points at, and KEEP asked of another player's console.
// One mark per player is kept (not saved): passed on to the others, given to whoever joins later, and taken
// away when he clears it (MARKCLR) or leaves. A mark or a clear that did not fit in a queue is sent again
// as the state it is then (lateMark), so a lost message can not leave a mark up for good.
#include <string.h>
#include "net/net_relay_int.h"

#define BIT(p) ((uint8_t)(1u << ((p) - 1)))

static int here(const NetRelay *r, int player) { return r->slot[player].connected && r->slot[player].established; }

int rl_put_mark(NetRelay *r, int player, int whose) {
    const RlSlot *w = &r->slot[whose];
    uint8_t b[1 + NET_MARK_BYTES];
    b[0] = (uint8_t)whose;
    if (!w->markOn) return rl_put(r, player, NM_MARKCLR, b, 1, 1);
    memcpy(b + 1, w->mark, NET_MARK_BYTES);
    return rl_put(r, player, NM_MARK, b, sizeof b, 1);
}

static void tell(NetRelay *r, int whose) {
    int p;
    for (p = 1; p <= NET_PLAYERS; p++)
        if (p != whose && here(r, p) && rl_put_mark(r, p, whose)) r->slot[p].lateMark |= BIT(whose);
}

// One a second, three at once, like the quick messages.
void rl_on_mark(NetRelay *r, int from, const uint8_t *d, size_t n, uint32_t now) {
    RlSlot *s = &r->slot[from];
    NetMark m;
    NetR in;
    nr_init(&in, d, n);
    if (n != NET_MARK_BYTES || !net_mark_read(&in, &m) || !rl_bucket(&s->markMilli, &s->markLast, now, 1, 3)) return;
    memcpy(s->mark, d, NET_MARK_BYTES);
    s->markOn = 1;
    tell(r, from);
}

// Only a mark that is up can be cleared: no rate of its own needed, the marks are limited already.
void rl_on_markclr(NetRelay *r, int from, size_t n) {
    RlSlot *s = &r->slot[from];
    if (n != 0 || !s->markOn) return;
    s->markOn = 0;
    tell(r, from);
}

void rl_mark_gone(NetRelay *r, int player) {
    RlSlot *s = &r->slot[player];
    if (!s->markOn) return;                          // a late bit still waiting sends the clear
    s->markOn = 0;
    tell(r, player);
}

void rl_marks_to(NetRelay *r, int player) {
    int p;
    for (p = 1; p <= NET_PLAYERS; p++)
        if (r->slot[p].markOn) r->slot[player].lateMark |= BIT(p);   // his own too: a console that came back
}

// KEEP on a craft somebody else owns goes to that owner's console, which sets it; every console then sees it
// with the craft's next CRAFT. Not kept here: a craft that changed hands on the way is simply asked again.
void rl_on_keep(NetRelay *r, int from, const uint8_t *d, size_t n, uint32_t now) {
    RlSlot *s = &r->slot[from];
    uint8_t b[6];
    uint32_t uid;
    int owner;
    if (n != 5 || d[4] > 1) return;
    uid = (uint32_t)d[0] | (uint32_t)d[1] << 8 | (uint32_t)d[2] << 16 | (uint32_t)d[3] << 24;
    owner = rl_owner_of(r, uid);
    if (!owner || owner == from || !here(r, owner) || !rl_bucket(&s->keepMilli, &s->keepLast, now, 2, 4)) return;
    memcpy(b, d, 5);
    b[5] = (uint8_t)from;
    rl_put(r, owner, NM_KEEP, b, sizeof b, 1);       // a full queue: lost, the player presses again
}
