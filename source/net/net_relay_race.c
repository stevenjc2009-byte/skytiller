// net_relay_race.c - quick messages and races. The relay keeps the one race there is, times it by the world
// clock and says who won; whether a goal was reached only the racer's own console knows. Nothing is saved.
#include <string.h>
#include "net/net_relay_int.h"

#define BIT(p) ((uint8_t)(1u << ((p) - 1)))

// One message a second, three at once: enough to talk, not enough to fill a screen.
void rl_on_say(NetRelay *r, int from, const uint8_t *d, size_t n, uint32_t now) {
    RlSlot *s = &r->slot[from];
    uint8_t b[2];
    int p;
    if (n != 1 || d[0] >= NET_SAY_COUNT || !rl_bucket(&s->sayMilli, &s->sayLast, now, 1, 3)) return;
    b[0] = (uint8_t)from;
    b[1] = d[0];
    for (p = 1; p <= NET_PLAYERS; p++)               // a full queue: it is lost, it is only talk
        if (p != from) rl_put(r, p, NM_SAY, b, 2, 1);
}

// A typed message: 1..NET_SAYTEXT_LEN printable characters, sharing the quick messages' rate.
void rl_on_saytext(NetRelay *r, int from, const uint8_t *d, size_t n, uint32_t now) {
    RlSlot *s = &r->slot[from];
    uint8_t b[2 + NET_SAYTEXT_LEN];
    size_t i, len;
    int p;
    if (n < 2) return;
    len = d[0];
    if (len < 1 || len > NET_SAYTEXT_LEN || n != 1 + len) return;
    for (i = 1; i <= len; i++)
        if (d[i] < 32 || d[i] > 126) return;
    for (i = 1; i <= len && d[i] == ' '; i++) {}
    if (i > len) return;                             // only spaces: every console would clean it to nothing and drop it
    if (!rl_bucket(&s->sayMilli, &s->sayLast, now, 1, 3)) return;
    b[0] = (uint8_t)from;
    memcpy(b + 1, d, n);
    for (p = 1; p <= NET_PLAYERS; p++)
        if (p != from) rl_put(r, p, NM_SAYTEXT, b, n + 1, 1);
}

int rl_put_race(NetRelay *r, int player) {
    const NetRace *q = &r->race;
    uint8_t b[16 + 8 * NET_PLAYERS];
    NetW w;
    int p;
    nw_init(&w, b, sizeof b);
    nw_u8(&w, q->state); nw_u8(&w, q->kind); nw_u8(&w, q->host);
    nw_u8(&w, q->joined); nw_u8(&w, q->left); nw_u8(&w, q->winner);
    nw_f64(&w, q->start);
    for (p = 1; p <= NET_PLAYERS; p++) nw_f64(&w, q->finish[p]);
    return rl_put(r, player, NM_RACE, b, w.n, 1);
}

static void tell(NetRelay *r) {
    int p;
    for (p = 1; p <= NET_PLAYERS; p++)
        if (r->slot[p].connected && r->slot[p].established && rl_put_race(r, p)) r->slot[p].lateRace = 1;
}

static int count(unsigned m) { return (int)((m & 1u) + (m >> 1 & 1u) + (m >> 2 & 1u) + (m >> 3 & 1u)); }

static void run(NetRelay *r) {
    r->race.state = NET_RACE_RUN;
    r->race.start = r->time + NET_RACE_COUNTDOWN;
    rl_log(r, "race: kind=%u starts, players=%u", (unsigned)r->race.kind, (unsigned)r->race.joined);
}

// Who is still at it? When only one is left he has won, or comes last: the race is over.
static void settle(NetRelay *r) {
    NetRace *q = &r->race;
    unsigned at = q->joined & ~(unsigned)q->left;
    int p;
    if (q->state == NET_RACE_OPEN) {
        if (!(at & BIT(q->host))) {                  // the one who opened it is gone: the next one has it
            q->host = 0;
            for (p = NET_PLAYERS; p >= 1; p--) if (at & BIT(p)) q->host = (uint8_t)p;
        }
        q->joined = (uint8_t)at;
        q->left = 0;
        if (!at) memset(q, 0, sizeof *q);
        return;
    }
    if (q->state != NET_RACE_RUN) return;
    for (p = 1; p <= NET_PLAYERS; p++) if (q->finish[p] > 0.0) at &= ~(unsigned)BIT(p);
    if (count(at) > 1) return;
    if (!q->winner)
        for (p = 1; p <= NET_PLAYERS; p++) if (at & BIT(p)) q->winner = (uint8_t)p;
    q->state = NET_RACE_DONE;
    rl_log(r, "race: over, winner=%u", (unsigned)q->winner);
}

void rl_on_race(NetRelay *r, int from, const uint8_t *d, size_t n, uint32_t now) {
    NetRace *q = &r->race;
    RlSlot *s = &r->slot[from];
    NetR rd;
    uint8_t op, kind, b = BIT(from);
    uint32_t uid;
    int p, in = (q->joined & b) && !(q->left & b), here = 0;
    if (n != 6 || !rl_bucket(&s->raceMilli, &s->raceLast, now, 2, 6)) return;
    nr_init(&rd, d, n);
    op = nr_u8(&rd);
    kind = nr_u8(&rd);
    uid = nr_u32(&rd);
    if (op == NET_RACE_OP_OPEN) {
        if (kind >= NET_RACE_KINDS || q->state == NET_RACE_OPEN || q->state == NET_RACE_RUN) return;
        memset(q, 0, sizeof *q);
        q->state = NET_RACE_OPEN;
        q->kind = kind;
        q->host = (uint8_t)from;
        q->joined = b;
    } else if (op == NET_RACE_OP_JOIN) {
        if (q->state != NET_RACE_OPEN || in) return;
        q->joined |= b;
        for (p = 1; p <= NET_PLAYERS; p++) here += r->slot[p].connected;
        if (count(q->joined) == here) run(r);        // everybody said yes
    } else if (op == NET_RACE_OP_START) {
        if (q->state != NET_RACE_OPEN || q->host != from || count(q->joined) < 2) return;
        run(r);
    } else if (op == NET_RACE_OP_LEAVE) {
        if (!in || (q->state != NET_RACE_OPEN && q->state != NET_RACE_RUN) || q->finish[from] > 0.0) return;
        q->left |= b;
        settle(r);
    } else if (op == NET_RACE_OP_FINISH) {
        if (q->state != NET_RACE_RUN || !in || q->finish[from] > 0.0 || r->time < q->start) return;
        if (rl_owner_of(r, uid) != from) return;     // reached by a craft that is really his
        q->finish[from] = r->time;
        if (!q->winner) q->winner = (uint8_t)from;
        rl_log(r, "race: %s finished", s->name);
        settle(r);
    } else return;
    tell(r);
}

static void drop(NetRelay *r, int p) {
    NetRace *q = &r->race;
    if (!(q->joined & BIT(p)) || (q->left & BIT(p)) || q->finish[p] > 0.0) return;
    if (q->state != NET_RACE_OPEN && q->state != NET_RACE_RUN) return;
    q->left |= BIT(p);
    settle(r);
    tell(r);
}

void rl_race_gone(NetRelay *r, int player, int bye, uint32_t now) {
    r->slot[player].lostAt = now;
    if (bye || r->race.state == NET_RACE_OPEN) drop(r, player);
}

void rl_race_step(NetRelay *r, uint32_t now) {
    int p;
    if (r->race.state != NET_RACE_RUN) return;
    for (p = 1; p <= NET_PLAYERS; p++)
        if (!r->slot[p].connected && now - r->slot[p].lostAt >= RL_RACE_LOST_MS) drop(r, p);
}
