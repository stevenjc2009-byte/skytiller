// test_net_soak_act_ausoak.c - what the honest consoles do at random, and the faults of their lines and machines.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_net_soak_ausoak.h"
#include "test_flight_util.h"
#include "test_net_meet_util.h"
#include "net/net_sync_int.h"
#include "sim/blueprint.h"
#include "sim/debris_class.h"
#include "sim/bodies.h"
#include "sim/debris_class.h"
#include "sim/remote.h"

#define SHIP_PARTS 4            // what nm_ship builds

static int honest(uint32_t uid) { uint32_t p = uid / NET_UID_STRIDE; return p >= 1 && p <= SK_N; }

double sk_fuel_of(const Craft *cr) {          // propellant only: the pod's charge runs down by itself
    double f = 0.0;
    int j;
    for (j = 0; j < cr->nparts; j++) if (part_content(cr->parts[j].def) != PC_EC) f += (double)cr->parts[j].fuel;
    return f;
}

int sk_ready(Sk *k, int c) { return !k->frozen[c] && !k->cut[c] && netsync_ready(k->s[c]); }

static int alive_n(const World *w, int remote) {         // remote: 0 mine, 1 theirs, 2 all
    int i, n = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) n += w->crafts[i].alive && (remote == 2 || (w->crafts[i].remote != 0) == remote);
    return n;
}

void sk_mine_parts(const Sk *k, int c, int *parts, double *fuel, double *mass) {
    int i;
    *parts = 0; *fuel = 0.0; *mass = 0.0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *cr = &k->w[c]->crafts[i];
        if (!cr->alive || cr->remote) continue;
        *parts += cr->nparts;
        *mass += (double)cr->mass;
        *fuel += sk_fuel_of(cr);
    }
}

static void ledger_add(Sk *k, const Craft *cr) {
    k->ledParts += cr->nparts;
    k->ledMass += (double)cr->mass;
    k->ledFuel += sk_fuel_of(cr);
}

// Make a ship at one of the made-up orbits (distinct altitudes, so nothing meets by chance) and fly it.
static void do_launch(Sk *k, int c) {
    static Craft bp;
    Craft cr;
    World *w = k->w[c];
    int i, berth = netsync_site_berth(k->s[c]), rocket = !k->calm && sk_below(k, 3) == 0;
    int n = k->nlaunch;
    double alt = 2.5e5 + 2.5e4 * (double)(n % 20), ang = 0.37 * (double)n + 0.1;
    if (berth < 0 || alive_n(w, 0) >= 3 || alive_n(w, 2) >= 12) return;
    if (rocket) tf_ref2(&bp); else nm_ship(&bp, 1 + (int)sk_below(k, 2));
    blueprint_spawn(&bp, &cr, w->time, 0, berth);
    i = netsync_launch(k->s[c], &cr);
    if (i < 0) return;
    tf_place(w, i, BODY_EARTH, ang, alt, 0, 0.0, sqrt(g_bodies[BODY_EARTH].gm / (g_bodies[BODY_EARTH].radius + alt)));
    ledger_add(k, &w->crafts[i]);
    k->nlaunch++;
}

static int pick(Sk *k, int c, int wantMine, int minParts, int maxParts) {   // a craft uid in c's world, 0 = none
    World *w = k->w[c];
    int i, n = 0, want;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *cr = &w->crafts[i];
        if (cr->alive && honest((uint32_t)cr->uid) && cr->nparts >= minParts && cr->nparts <= maxParts && cr->kind != CRAFT_DEBRIS &&
            (!wantMine || !cr->remote)) n++;
    }
    if (!n) return 0;
    want = (int)sk_below(k, (unsigned)n);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *cr = &w->crafts[i];
        if (cr->alive && honest((uint32_t)cr->uid) && cr->nparts >= minParts && cr->nparts <= maxParts && cr->kind != CRAFT_DEBRIS &&
            (!wantMine || !cr->remote) && want-- == 0) return cr->uid;
    }
    return 0;
}

// Two untouched ships nose to nose, the second one mine: they dock if the line lets them.
static void do_dock(Sk *k, int c) {
    int ua = pick(k, c, 0, SHIP_PARTS, SHIP_PARTS), ub = pick(k, c, 1, SHIP_PARTS, SHIP_PARTS);
    World *w = k->w[c];
    const Craft *a;
    NtSim fake;
    if (!ua || !ub || ua == ub) return;
    a = &w->crafts[world_find_uid(w, ua)];
    if (a->remote > SK_N || a->soi != w->crafts[world_find_uid(w, ub)].soi) return;     // the hostile seat flies nothing
    if (a->dockLock > 0.0f || w->crafts[world_find_uid(w, ub)].dockLock > 0.0f) return;   // a locked port does not dock (nm_face would zero the lock)
    memset(&fake, 0, sizeof fake);
    fake.w[c] = w;
    nm_face(&fake, c, ua, (int)sk_below(k, 2), ub, (int)sk_below(k, 2), 0.6, 0.0);   // no closing speed: a pair that does not dock must not crash (a destroyed tank leaves the ledger)
    k->ndock++;
}

static void do_stage(Sk *k, int c) {
    World *w = k->w[c];
    int i, uid = pick(k, c, 1, 8, 40);
    if (!uid) return;
    i = world_find_uid(w, uid);
    netsync_fly(k->s[c], i);
    world_stage(w);
    k->nstage++;
}

// Clear Debris deletes debris on purpose: what it takes leaves the ledger (the same crafts world_clear_debris takes).
static void ledger_clear_debris(Sk *k, World *w) {
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        if (!c->alive || i == w->active || c->remote || c->kind != CRAFT_DEBRIS || c->needSplit || craft_kept(c) || c->crew > 0) continue;   // (kept and crewed craft are spared)
        k->ledParts -= c->nparts;
        k->ledMass -= (double)c->mass;
        k->ledFuel -= sk_fuel_of(c);
    }
    world_clear_debris(w);
}

static void do_misc(Sk *k, int c, unsigned a) {
    NetSync *s = k->s[c];
    World *w = k->w[c];
    char text[16];
    switch (a) {
    case 0: netsync_site_claim(s, 1 + (int)sk_below(k, NET_SITES)); break;      // 4 is the joint pad
    case 1: netsync_site_release(s); break;
    case 2: { int u = pick(k, c, 0, 2, 99); if (u) { netsync_request_undock(s, (uint32_t)u, 0xFFFF); k->nundock++; } break; }
    case 3: { int u = pick(k, c, 0, 1, 99); if (u) netsync_keep(s, (uint32_t)u, (int)sk_below(k, 2)); break; }
    case 4: ledger_clear_debris(k, w); break;
    case 5:
        if (k->sayNext < SK_SAYS - 1) {
            snprintf(text, sizeof text, "M%05d", k->sayNext);
            if (netsync_say_text(s, text)) { k->sayFrom[k->sayNext++] = (unsigned char)(c + 1); k->nsay++; }
        }
        break;
    case 6: netsync_say(s, (int)sk_below(k, NET_SAY_COUNT)); break;
    case 7: {
        NetMark m;
        int u = pick(k, c, 0, 1, 99);
        netsync_mark_at(w, u ? world_find_uid(w, u) : -1, v2d(1000.0 * (double)sk_below(k, 100), 0.0), &m);
        netsync_mark(s, &m);
        break;
    }
    case 8: netsync_mark_clear(s); break;
    case 9: netsync_race_op(s, NET_RACE_OP_OPEN + (int)sk_below(k, 4), (int)sk_below(k, NET_RACE_KINDS)); k->nrace++; break;
    case 10: netsync_want_warp(s, (uint8_t)sk_below(k, 4)); break;
    case 11: netsync_scene(s, (uint8_t)(sk_below(k, 4) ? NET_SCENE_FLY : (int)sk_below(k, 3))); break;
    default: break;
    }
}

// ---- faults ----
static void fault_start(Sk *k, int c) {
    unsigned a = sk_below(k, 8);
    long sec;
    if (c == 0 || k->until[c]) return;                  // ANN stays: somebody is always there to look after the rest
    if (a < 2) { k->cut[c] = 1; sec = 3 + (long)sk_below(k, 7); }                          // a short hole
    else if (a < 4) { k->cut[c] = 1; sec = 11 + (long)sk_below(k, 15); }                   // long enough to rejoin by himself
    else if (a == 4) { k->cut[c] = 1; sec = 31 + (long)sk_below(k, 20); }                  // the relay drops him and hands his ships over
    else if (a == 5) { k->frozen[c] = 1; sec = 31 + (long)sk_below(k, 20); }               // the console is stopped (the keyboard)
    else if (a == 6) {                                                                     // the console dies and starts again
        int p, ok = netlink_pending(k->s[c]->link) == 0 && netsync_ready(k->s[c]);
        double f, m;
        sk_mine_parts(k, c, &p, &f, &m);
        if (!ok || p == 0) return;
        k->frozen[c] = 1;
        k->reborn[c] = 1;
        sec = 12 + (long)sk_below(k, 35);
    } else { k->bump[c]++; return; }                                                       // a new source address (NAT)
    k->until[c] = k->tick + sec * 60;
    k->nfault++;
}

static void fault_end(Sk *k, int c) {
    if (k->reborn[c]) {
        int p, ok = 1, i;
        double f, m;
        sk_mine_parts(k, c, &p, &f, &m);
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) {         // everything it flies must be at the relay, or a restart would lose it for real
            const Craft *cr = &k->w[c]->crafts[i];
            if (cr->alive && !cr->remote && !rl_find_craft(k->relay, (uint32_t)cr->uid)) ok = 0;
        }
        if (ok) sk_reborn(k, c);
        k->reborn[c] = 0;
    }
    k->cut[c] = k->frozen[c] = 0;
    k->until[c] = 0;
}

void sk_faults_clear(Sk *k) {
    int c;
    for (c = 0; c < SK_N; c++) if (k->until[c] || k->cut[c] || k->frozen[c]) fault_end(k, c);
}

static void faults_step(Sk *k) {
    int c;
    for (c = 0; c < SK_N; c++) if (k->until[c] && k->tick >= k->until[c]) fault_end(k, c);
}

// ---- every tick ----
void sk_poll(Sk *k, int c) {
    char t[NET_SAYTEXT_LEN + 1];
    int from, idx;
    while (netsync_said_text(k->s[c], &from, t)) {
        if (t[0] != 'M' || sscanf(t + 1, "%d", &idx) != 1) continue;     // the hostile seat's own words
        if (idx < 0 || idx >= SK_SAYS || !k->sayFrom[idx]) { sk_fail(k, "console %d heard \"%s\", which nobody sent (tick %ld)", c, t, k->tick); continue; }
        if (from != k->sayFrom[idx]) sk_fail(k, "console %d heard \"%s\" from player %d, sent by %d (tick %ld)", c, t, from, k->sayFrom[idx], k->tick);
        if (from == c + 1) sk_fail(k, "console %d heard its own \"%s\" (tick %ld)", c, t, k->tick);
        if (++k->sayGot[c][idx] > 1) sk_fail(k, "console %d heard \"%s\" twice (tick %ld)", c, t, k->tick);
    }
    while (netsync_said(k->s[c], &from, &idx)) {}
}

void sk_act(Sk *k) {
    int c = (int)sk_below(k, SK_N);
    unsigned a = sk_below(k, 40);
    faults_step(k);
    if (a == 0 && k->chaos) { fault_start(k, c); return; }
    if (!sk_ready(k, c)) return;
    if (a < 6) do_launch(k, c);
    else if (a < 12) do_dock(k, c);
    else if (a < 14 && !k->calm) do_stage(k, c);
    else do_misc(k, c, a % 13u);
}
