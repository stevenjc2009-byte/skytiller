// net_sync_race.c - the player's side of quick messages, typed ones and races (NM_SAY, NM_SAYTEXT, NM_RACE).
//
// The relay runs the race; only whether I reached the goal is judged here. A craft counts if it was standing
// on Earth's ground at the start, or was launched later: what already was in space can not win.
#include <math.h>
#include <string.h>
#include "net/net_sync_int.h"
#include "net/ngteam.h"
#include "sim/bodies.h"

#define RACE_OP_LEN 6

void ns_say_rx(NetSync *s, const uint8_t *d, size_t n) {
    if (n != 2 || d[0] < 1 || d[0] > NET_PLAYERS || d[1] >= NET_SAY_COUNT) { s->bad++; return; }
    if (s->nsaid == NS_SAID) memmove(s->said, s->said + 1, (size_t)--s->nsaid * sizeof s->said[0]);
    s->said[s->nsaid].from = d[0];
    s->said[s->nsaid++].what = d[1];
}

int netsync_say(NetSync *s, int what) {
    uint8_t b = (uint8_t)what;
    if (what < 0 || what >= NET_SAY_COUNT || s->state != NS_ON) return 0;
    if (s->sayMs && s->now - s->sayMs < NS_SAY_MS) return 0;
    if (netlink_put(s->link, NM_SAY, &b, 1, 1) != 0) return 0;
    s->sayMs = s->now ? s->now : 1;
    return 1;
}

int netsync_said(NetSync *s, int *from, int *what) {
    if (!s->nsaid) return 0;
    *from = s->said[0].from;
    *what = s->said[0].what;
    memmove(s->said, s->said + 1, (size_t)--s->nsaid * sizeof s->said[0]);
    return 1;
}

// [player, len, text]. Cleaned here as well: whatever came over the line is only shown as capitals and spaces.
void ns_saytext_rx(NetSync *s, const uint8_t *d, size_t n) {
    char raw[NET_SAYTEXT_LEN + 1], clean[NET_SAYTEXT_LEN + 1];
    int k;
    if (n < 2 || d[0] < 1 || d[0] > NET_PLAYERS || d[1] < 1 || d[1] > NET_SAYTEXT_LEN || n != 2u + d[1]) { s->bad++; return; }
    memcpy(raw, d + 2, d[1]);
    raw[d[1]] = 0;
    for (k = 0; k < d[1]; k++) if (!raw[k]) raw[k] = ' ';     // a 0 byte must not cut it short unseen
    if (!ng_say_clean(clean, sizeof clean, raw, NET_SAYTEXT_LEN)) { s->bad++; return; }   // before anything is dropped to make room
    if (s->nsaidText == NS_SAID) memmove(s->saidText, s->saidText + 1, (size_t)--s->nsaidText * sizeof s->saidText[0]);
    memcpy(s->saidText[s->nsaidText].text, clean, sizeof clean);
    s->saidText[s->nsaidText++].from = d[0];
}

int netsync_say_text(NetSync *s, const char *text) {
    char clean[NET_SAYTEXT_LEN + 1];
    uint8_t b[1 + NET_SAYTEXT_LEN];
    NetW o;
    if (s->state != NS_ON || (s->sayMs && s->now - s->sayMs < NS_SAY_MS)) return 0;
    if (!ng_say_clean(clean, sizeof clean, text, NET_SAYTEXT_LEN)) return 0;
    nw_init(&o, b, sizeof b);
    nw_str(&o, clean, NET_SAYTEXT_LEN);
    if (o.err || netlink_put(s->link, NM_SAYTEXT, b, o.n, 1) != 0) return 0;
    s->sayMs = s->now ? s->now : 1;
    return 1;
}

int netsync_said_text(NetSync *s, int *from, char out[NET_SAYTEXT_LEN + 1]) {
    if (!s->nsaidText) return 0;
    *from = s->saidText[0].from;
    memcpy(out, s->saidText[0].text, NET_SAYTEXT_LEN + 1);
    memmove(s->saidText, s->saidText + 1, (size_t)--s->nsaidText * sizeof s->saidText[0]);
    return 1;
}

const NetRace *netsync_race(const NetSync *s) { return &s->race; }

static int put_op(NetSync *s, int op, int kind, uint32_t uid) {
    uint8_t b[RACE_OP_LEN];
    NetW o;
    nw_init(&o, b, sizeof b);
    nw_u8(&o, (uint8_t)op);
    nw_u8(&o, (uint8_t)kind);
    nw_u32(&o, uid);
    return netlink_put(s->link, NM_RACE, b, o.n, 1) == 0;
}

int netsync_race_op(NetSync *s, int op, int kind) {
    if (s->state != NS_ON || op < NET_RACE_OP_OPEN || op >= NET_RACE_OP_FINISH || kind < 0 || kind >= NET_RACE_KINDS) return 0;
    return put_op(s, op, kind, 0);
}

void ns_race_rx(NetSync *s, const uint8_t *d, size_t n) {
    NetR r;
    NetRace q;
    int p, ok;
    memset(&q, 0, sizeof q);
    nr_init(&r, d, n);
    q.state = nr_u8(&r); q.kind = nr_u8(&r); q.host = nr_u8(&r);
    q.joined = nr_u8(&r); q.left = nr_u8(&r); q.winner = nr_u8(&r);
    q.start = nr_f64(&r);
    for (p = 1; p <= NET_PLAYERS; p++) q.finish[p] = nr_f64(&r);
    ok = !r.err && !nr_left(&r) && q.state <= NET_RACE_DONE && q.kind < NET_RACE_KINDS && q.host <= NET_PLAYERS &&
         q.winner <= NET_PLAYERS && q.joined < 1u << NET_PLAYERS && q.left < 1u << NET_PLAYERS &&
         q.start >= 0.0 && q.start <= 1e15;
    for (p = 1; p <= NET_PLAYERS && ok; p++) ok = q.finish[p] >= 0.0 && q.finish[p] <= 1e15;
    if (!ok) { s->bad++; return; }
    q.late = s->syncing != 0;
    if (q.state == NET_RACE_RUN && s->raceStart != q.start) {      // a new one (after a lost connection: the same)
        s->raceStart = q.start;
        s->raceMarked = 0;
        s->nraceBad = 0;
        s->raceEarly = s->w && s->w->time < q.start;
        s->finishMs = s->now - NS_FINISH_MS;
    }
    s->race = q;
}

static int is_bad(const NetSync *s, uint32_t uid) {
    int i;
    for (i = 0; i < s->nraceBad; i++) if (s->raceBad[i] == uid) return 1;
    return 0;
}

static void mark(NetSync *s, uint32_t uid) {
    if (is_bad(s, uid)) return;
    if (s->nraceBad == NS_RACE_BAD) memmove(s->raceBad, s->raceBad + 1, (size_t)--s->nraceBad * sizeof s->raceBad[0]);
    s->raceBad[s->nraceBad++] = uid;
}

static int on_earth(const Craft *c) { return c->soi == BODY_EARTH && (c->grounded || c->parked); }

static int reached(const Craft *c, int kind) {
    int body = kind == NET_RACE_ORBIT ? BODY_EARTH : kind == NET_RACE_MARS_LAND ? BODY_MARS : BODY_MOON;
    if (c->soi != body || c->destroyedFlag) return 0;
    if (kind == NET_RACE_MOON_LAND || kind == NET_RACE_MARS_LAND) return c->grounded;
    // the same test as the orbit goal (goals.c): closed, and the lowest point clears the air and the hills
    return !c->grounded && c->orbit.body == body && c->orbit.e >= 0.0 && c->orbit.e < 1.0 &&
           isfinite(c->orbit.rp) && isfinite(c->orbit.ra) && c->orbit.rp > world_safe_radius(body);
}

void ns_race_tx(NetSync *s) {
    World *w = s->w;
    const NetRace *q = &s->race;
    const Craft *a;
    int i, k;
    if (q->state != NET_RACE_RUN || s->state != NS_ON || s->syncing || w->time < q->start) return;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        if (!c->alive) continue;
        if (!s->raceMarked && s->raceEarly && !on_earth(c)) mark(s, (uint32_t)c->uid);
        if (c->ncGroup && is_bad(s, (uint32_t)c->ncGroup)) mark(s, (uint32_t)c->uid);      // a piece of it
        if (on_earth(c))                                    // back on the ground: as good as new
            for (k = 0; k < s->nraceBad; k++)
                if (s->raceBad[k] == (uint32_t)c->uid) s->raceBad[k--] = s->raceBad[--s->nraceBad];
    }
    s->raceMarked = 1;
    if (!(q->joined >> (s->player - 1) & 1) || (q->left >> (s->player - 1) & 1) || q->finish[s->player] > 0.0) return;
    if (w->active < 0 || w->active >= WORLD_MAX_CRAFTS || !ns_mine(w, w->active)) return;
    a = &w->crafts[w->active];
    if (a->kind != CRAFT_ROCKET || is_bad(s, (uint32_t)a->uid) || !reached(a, q->kind)) return;
    if (s->now - s->finishMs < NS_FINISH_MS) return;        // again until the relay shows me as finished
    if (put_op(s, NET_RACE_OP_FINISH, q->kind, (uint32_t)a->uid)) s->finishMs = s->now;
}
