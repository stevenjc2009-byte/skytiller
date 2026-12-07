// test_net_soak_chk_ausoak.c - the invariants of the soak. Light ones run every two seconds of simulated time whatever
// the line does; the settle check runs after the line was healed and needs every console to agree with the relay.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_net_soak_ausoak.h"
#include "net/net_link_int.h"
#include "net/net_sync_int.h"
#include "sim/remote.h"

static int stride_of(uint32_t uid) { return (int)(uid / NET_UID_STRIDE); }

// ---- the relay itself, whatever happened to it ----
static const char *relay_bad(Sk *k) {
    const NetRelay *r = k->relay;
    int p, q, i, j, n = 0, used = 0, own[NET_PLAYERS + 1] = { 0 }, nf = 0, perSeat[NET_PLAYERS + 1] = { 0 };
    static char why[120];
    for (p = 1; p <= NET_PLAYERS; p++) {
        const RlSlot *s = &r->slot[p];
        used += s->used;
        if (memchr(s->name, 0, sizeof s->name) == NULL) return "seat name not terminated";
        if (s->flags > RL_FLAGS_EACH) return "per-seat flag count over the limit";
        if (netlink_pending(s->link) > NL_SQ) return "relay queue to a player over its limit";
        for (q = p + 1; q <= NET_PLAYERS; q++) {
            const RlSlot *o = &r->slot[q];
            if (s->used && o->used && s->clientId == o->clientId && strcmp(s->name, o->name) == 0) return "one person on two seats";
            if (s->connected && o->connected && s->addr == o->addr) return "two seats on one address";
            if (s->connected && o->connected && s->token == o->token) return "two seats with one token";
        }
    }
    if (used > NET_PLAYERS) return "more seats than players";
    for (i = 0; i < RL_CRAFTS; i++) {
        const RlCraft *c = &r->craft[i];
        if (!c->data) continue;
        n++;
        if (c->owner < 1 || c->owner > NET_PLAYERS) return "stored craft with a bad owner";
        own[c->owner]++;
        if (c->len < 8 || c->len > NET_MSG_MAX) return "stored craft with a bad length";
        if (stride_of(c->uid) < 1 || stride_of(c->uid) > NET_PLAYERS) { snprintf(why, sizeof why, "stored craft uid %u outside every player's range", (unsigned)c->uid); return why; }
        for (j = i + 1; j < RL_CRAFTS; j++) if (r->craft[j].data && r->craft[j].uid == c->uid) return "two stored crafts with one uid";
    }
    if (n != relay_crafts(r) || n > RL_CRAFTS) return "craft count wrong";
    for (p = 1; p <= NET_PLAYERS; p++) if (own[p] > RL_OWN_MAX) { snprintf(why, sizeof why, "player %d owns %d crafts", p, own[p]); return why; }
    for (i = 0; i < RL_FLAGS; i++) if (r->flag[i].used) nf++;
    if (nf != r->nflag || nf > RL_FLAGS) return "flag count wrong";
    (void)perSeat;
    if (r->ndead > 0xFFFFFFF0u) return "dead list counter";
    for (i = 0; i < NET_BERTHS; i++)
        if (r->berth[i] > NET_PLAYERS || (r->berth[i] && !r->slot[r->berth[i]].connected)) return "berth held by nobody there";
    return NULL;
}

void sk_check_light(Sk *k) {
    const char *why = relay_bad(k);
    int c, i, j;
    if (why) { sk_fail(k, "relay: %s (tick %ld)", why, k->tick); return; }
    if (k->maxq > SK_QMAX) sk_fail(k, "%d datagrams under way at once (tick %ld)", k->maxq, k->tick);
    for (c = 0; c < SK_N; c++) {
        if (netlink_pending(k->s[c]->link) > NL_SQ) sk_fail(k, "console %d's queue is over its limit (tick %ld)", c, k->tick);
        for (i = 0; i < WORLD_MAX_CRAFTS; i++)
            for (j = i + 1; j < WORLD_MAX_CRAFTS; j++)
                if (k->w[c]->crafts[i].alive && k->w[c]->crafts[j].alive && k->w[c]->crafts[i].uid == k->w[c]->crafts[j].uid)
                    sk_fail(k, "console %d has uid %d twice (tick %ld)", c, k->w[c]->crafts[i].uid, k->tick);
    }
}

// ---- settled: every console says what the relay says ----
static char s_why[240];
#define BAD(...) (snprintf(s_why, sizeof s_why, __VA_ARGS__), s_why)

static int honest(uint32_t uid) { int p = stride_of(uid); return p >= 1 && p <= SK_N; }

static const char *crafts_bad(Sk *k) {
    const NetRelay *r = k->relay;
    int i, c, j, nrel = 0, parts = 0;
    double fuel = 0.0, mass = 0.0;
    for (i = 0; i < RL_CRAFTS; i++) {
        const RlCraft *rc = &r->craft[i];
        int np = -1, from = -1;
        if (!rc->data) continue;
        if (!honest(rc->uid)) continue;
        nrel++;
        for (c = 0; c < SK_N; c++) {
            const Craft *cr;
            j = world_find_uid(k->w[c], (int)rc->uid);
            if (j < 0) return BAD("console %d lacks craft %u (relay owner %d)", c, (unsigned)rc->uid, rc->owner);
            cr = &k->w[c]->crafts[j];
            if (rc->owner == c + 1 ? cr->remote != 0 : cr->remote != rc->owner)
                return BAD("console %d has craft %u as owner %d, relay says %d", c, (unsigned)rc->uid, cr->remote ? cr->remote : c + 1, rc->owner);
            if (np >= 0 && cr->nparts != np) return BAD("craft %u: console %d has %d parts, console %d has %d", (unsigned)rc->uid, c, cr->nparts, from, np);
            if (np < 0 || rc->owner == c + 1) { np = cr->nparts; from = c; }
        }
        j = world_find_uid(k->w[from], (int)rc->uid);
        parts += k->w[from]->crafts[j].nparts;
        mass += (double)k->w[from]->crafts[j].mass;
        fuel += sk_fuel_of(&k->w[from]->crafts[j]);
    }
    for (c = 0; c < SK_N; c++) {
        int mine = 0;
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
            const Craft *cr = &k->w[c]->crafts[i];
            if (!cr->alive) continue;
            if (stride_of((uint32_t)cr->uid) == 4) { return BAD("console %d shows craft %d of the hostile seat", c, cr->uid); }
            if (!honest((uint32_t)cr->uid)) return BAD("console %d has craft %d of nobody's range", c, cr->uid);
            if (!rl_find_craft((NetRelay *)r, (uint32_t)cr->uid)) return BAD("console %d has craft %d the relay does not (duplicated or not gone)", c, cr->uid);
            mine++;
        }
        if (mine != nrel) return BAD("console %d has %d crafts, the relay %d", c, mine, nrel);
    }
    if (k->calm && !k->nboom && (parts != k->ledParts || fabs(fuel - k->ledFuel) > 1e-3 * k->ledFuel + 1.0 || fabs(mass - k->ledMass) > 1e-3 * k->ledMass + 1.0))
        return BAD("ledger: %d parts, %.1f kg fuel, %.1f kg mass; the harness made %d, %.1f, %.1f", parts, fuel, mass, k->ledParts, k->ledFuel, k->ledMass);
    if ((!k->calm || k->nboom) && (parts > k->ledParts || fuel > k->ledFuel * 1.001 + 1.0 || mass > k->ledMass * 1.001 + 1.0))
        return BAD("ledger over: %d parts, %.1f kg fuel, %.1f kg mass; the harness made %d, %.1f, %.1f", parts, fuel, mass, k->ledParts, k->ledFuel, k->ledMass);
    return NULL;
}

static const char *views_bad(Sk *k) {
    const NetRelay *r = k->relay;
    int c, p, b, late = 0;
    for (p = 1; p <= NET_PLAYERS; p++) {
        const RlSlot *s = &r->slot[p];
        if (!s->connected || !sk_honest_seat(k, p)) continue;     // a hostile or stranger seat never acks: its queue only has to stay bounded
        late |= s->lateCraft || s->lateOwn || s->lateFlag || s->lateRace || s->latePlayers || s->lateSites || s->lateMark || s->ngone;
        if (late) return BAD("relay still has something it could not fit in player %d's queue", p);
    }
    for (c = 0; c < SK_N; c++) {
        NetStatus st;
        const NetRace *q = netsync_race(k->s[c]);
        const NetRace *rq = &r->race;
        int site = -1;
        netsync_status(k->s[c], &st);
        if (st.state != NS_ON) return BAD("console %d is not joined (state %d)", c, st.state);
        for (p = 1; p <= NET_PLAYERS; p++) {
            if (st.who[p].connected != r->slot[p].connected) return BAD("console %d: player %d connected %d, relay %d", c, p, st.who[p].connected, r->slot[p].connected);
            if (r->slot[p].connected && st.who[p].scene != r->slot[p].scene) return BAD("console %d: player %d scene %d, relay %d", c, p, st.who[p].scene, r->slot[p].scene);
        }
        for (b = 0; b < NET_BERTHS; b++) if (r->berth[b] == c + 1) site = b;
        if (netsync_site_berth(k->s[c]) != site) return BAD("console %d: berth %d, relay %d", c, netsync_site_berth(k->s[c]), site);
        if (q->state != rq->state || q->kind != rq->kind || q->host != rq->host || q->winner != rq->winner || q->joined != rq->joined || q->left != rq->left)
            return BAD("console %d: race state %d/%d, relay %d/%d", c, q->state, q->joined, rq->state, rq->joined);
        for (p = 1; p <= NET_PLAYERS; p++) {
            NetMark m;
            uint32_t age;
            if ((netsync_mark_get(k->s[c], p, &m, &age) != 0) != (r->slot[p].markOn && r->slot[p].connected))
                return BAD("console %d: mark of player %d shown %d, relay %d", c, p, netsync_mark_get(k->s[c], p, &m, &age) != 0, r->slot[p].markOn);
        }
        if (st.warpNow != relay_warp_now(r)) return BAD("console %d: warp %d, relay %d", c, st.warpNow, relay_warp_now(r));
    }
    return NULL;
}

const char *sk_diverged(Sk *k) {
    const char *w = crafts_bad(k);
    if (!w) w = views_bad(k);
    if (!w && sk_pending(k))
        w = BAD("%d reliable messages still unacknowledged (consoles %d %d %d, hostile %d, relay seats %d %d %d %d)", sk_pending(k),
                netlink_pending(k->s[0]->link), netlink_pending(k->s[1]->link), netlink_pending(k->s[2]->link), netlink_pending(k->hl),
                netlink_pending(k->relay->slot[1].link), netlink_pending(k->relay->slot[2].link), netlink_pending(k->relay->slot[3].link),
                netlink_pending(k->relay->slot[4].link));
    return w;
}

// Run until the consoles agree with the relay and nothing waits for an ack. Returns the seconds it took, -1 = it did not.
double sk_settle(Sk *k, double maxSec) {
    double t0 = k->ms;
    const char *w;
    int i;
    sk_check_light(k);
    for (i = 0; i < (int)(maxSec / 2.0); i++) {
        if (!(w = sk_diverged(k)) && !k->why[0]) return (k->ms - t0) / 1000.0;
        sk_run(k, 2.0);
        if (k->why[0]) return -1.0;
    }
    if ((w = sk_diverged(k)) != NULL) { sk_fail(k, "no agreement %.0f s after the line was healed: %s", maxSec, w); return -1.0; }
    return (k->ms - t0) / 1000.0;
}
