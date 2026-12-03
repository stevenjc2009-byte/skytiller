// test_net_sync_warp.c - the shared clock and the shared warp: never past an event, both orbits the same.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_net_sync_util.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/remote.h"
#include "sim/simint.h"
#include "sim/world_int.h"

static void small(Craft *bp) {
    int pod, t;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    t = blueprint_attach(bp, P_TANK_1x2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(bp);
}

static int at_1x(NtSim *n) {
    NetStatus a, b;
    netsync_status(n->s[0], &a);
    netsync_status(n->s[1], &b);
    return a.warpNow == 0 && b.warpNow == 0 && relay_warp_now(n->relay) == 0;
}

static void orbit_of(const World *w, const Craft *c, Orbit *o) {
    orbit_from_state(o, c->soi, g_bodies[c->soi].gm, v2d_sub(c->pos, body_pos(c->soi, w->time)),
                     v2d_sub(c->vel, body_vel(c->soi, w->time)), w->time);
}

// Both players ask for `level`; after `sec` one asks for 1x; the worlds agree again.
static void warp_both(int level, double sec, int lat, int jit, int loss) {
    static Craft bp;
    NtSim *n = nt_new(lat, jit, loss, 11u + (unsigned)level);
    int i0, i1, u[2], k, f, seen = 0;
    double t0, worst = 0.0, gap = 0.0, a0[2], a1, ph = 0.0;
    small(&bp);
    CHECK(nt_join(n));
    i0 = nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 8e5);
    i1 = nt_orbit(n, 1, &bp, BODY_EARTH, 2.4, 3e6);
    u[0] = n->w[0]->crafts[i0].uid;
    u[1] = n->w[1]->crafts[i1].uid;
    CHECK(nt_know(n, 2));                // the relay must know both crafts, or warp is not shared yet
    t0 = relay_time(n->relay);
    a0[0] = (double)n->w[0]->crafts[i0].altitude;
    a0[1] = (double)n->w[1]->crafts[i1].altitude;
    netsync_want_warp(n->s[0], (uint8_t)level);
    netsync_want_warp(n->s[1], (uint8_t)level);
    for (f = 0; f < (int)(sec * 60.0); f++) {
        double d, over;
        nt_frame(n);
        if (relay_warp_now(n->relay) > seen) seen = relay_warp_now(n->relay);
        d = fabs(n->w[0]->time - n->w[1]->time);
        if (d > worst) worst = d;
        for (k = 0; k < 2; k++) {
            over = n->w[k]->time - relay_time(n->relay);
            if (over > gap) gap = over;
        }
    }
    netsync_want_warp(n->s[0], 0);
    CHECK(nt_until(n, 5.0, at_1x));
    nt_run(n, 3.0);
    for (k = 0; k < 2; k++) {               // the owner's orbit against the copy, at the same world time
        double t = relay_time(n->relay);
        const Craft *o = &n->w[k]->crafts[world_find_uid(n->w[k], u[k])];
        const Craft *c = &n->w[1 - k]->crafts[world_find_uid(n->w[1 - k], u[k])];
        Orbit q, p;
        Vec2d r1, v1, r2, v2;
        orbit_of(n->w[k], o, &q);
        orbit_of(n->w[1 - k], c, &p);
        orbit_state_at(&q, t, &r1, &v1);
        orbit_state_at(&p, t, &r2, &v2);
        a1 = v2d_len(v2d_sub(r1, r2));
        if (a1 > ph) ph = a1;
        CHECK_MSG(fabs((double)o->altitude - a0[k]) < 2000.0, "orbit of %d changed by %.0f m", k, (double)o->altitude - a0[k]);
    }
    printf("  warp %.0fx %d+%dms/%d%%: reached level %d, %.0f s of world time, clocks apart max %.2f s (%.1f ms real), past the relay max %.4f s, after: clocks %.4f s, orbits %.3f m apart\n",
           (double)world_warp_levels[level], lat, jit, loss, seen, relay_time(n->relay) - t0, worst,
           worst / (double)world_warp_levels[level] * 1000.0, gap, fabs(n->w[0]->time - n->w[1]->time), ph);
    CHECK(seen == level);
    CHECK_MSG(gap <= 0.2, "a world ran %.3f s past the relay", gap);
    CHECK_MSG(fabs(n->w[0]->time - n->w[1]->time) < 0.2, "clocks %.3f s apart after warp", fabs(n->w[0]->time - n->w[1]->time));
    CHECK_MSG(ph < 5.0, "orbits %.2f m apart", ph);
    CHECK_MSG(nt_agree(n) == NULL, "%s", nt_agree(n));
    CHECK_MSG(n->badWorld == 0, "%s", n->badWhy);
    nt_free(n);
}

TEST(netsync_warp) {
    warp_both(8, 20.0, 100, 20, 5);
    warp_both(10, 10.0, 100, 20, 5);
    warp_both(10, 10.0, 30, 220, 20);
}

// Player 1 flies to the Moon at the highest warp: never inside the Moon's reach with an Earth orbit.
static double soi_run(int lat, int jit, int loss, unsigned seed) {
    static Craft bp;
    NtSim *n = nt_new(lat, jit, loss, seed);
    const Body *e = &g_bodies[BODY_EARTH];
    double R = e->radius + 6e5, ang, deep = 0.0, at = -1.0, over = 0.0;
    double ap = v2d_len(v2d_sub(body_pos(BODY_MOON, 0.0), body_pos(BODY_EARTH, 0.0)));
    double vt = sqrt(e->gm * (2.0 / R - 2.0 / (R + ap * 1.01)));
    int i, f, why = 0, warped = 0, stopped = 0, entered = 0, j;
    small(&bp);
    if (!nt_join(n)) return -1.0;
    nt_orbit(n, 1, &bp, BODY_EARTH, 2.4, 3e6);
    i = nt_orbit(n, 0, &bp, BODY_EARTH, 0.0, 6e5);
    CHECK(nt_know(n, 2));                // the relay must have heard that both fly, or one warps on alone
    for (ang = 0.0; ang < SKY_TAU; ang += 0.02) {
        Craft tmp;
        tf_place(n->w[0], i, BODY_EARTH, ang, 6e5, 0, 0.0, vt);
        tmp.pos = n->w[0]->crafts[i].pos;
        tmp.soi = BODY_EARTH;
        orbit_of(n->w[0], &n->w[0]->crafts[i], &tmp.orbit);
        at = world_next_stop(&tmp, n->w[0]->time, 20.0 * 86400.0, &why);
        if (at > n->w[0]->time && why == WARP_WHY_ENCOUNTER + BODY_MOON) break;
        at = -1.0;
    }
    CHECK(at > 0.0);
    netsync_want_warp(n->s[0], 10);
    netsync_want_warp(n->s[1], 10);
    for (f = 0; f < 60 * 60 && !entered; f++) {
        Vec2d d;
        nt_frame(n);
        d = v2d_sub(n->w[0]->crafts[i].pos, body_pos(BODY_MOON, n->w[0]->time));
        if (n->w[0]->crafts[i].soi == BODY_EARTH && g_bodies[BODY_MOON].soi - v2d_len(d) > deep) deep = g_bodies[BODY_MOON].soi - v2d_len(d);
        if (!at_1x(n)) warped = 1;                     // the wish itself may need seconds to get through
        if (!stopped && warped && at_1x(n)) { stopped = 1; over = relay_time(n->relay) - at; }
        if (stopped && n->w[0]->crafts[i].soi == BODY_MOON) entered = 1;
    }
    printf("  moon trip %d+%dms/%d%%: event %.0f s ahead; stopped %.2f s from it after %.1f s; deepest with the old orbit %.1f m; entered %d\n",
           lat, jit, loss, at - n->w[0]->time, over, f / 60.0, deep, entered);
    CHECK(stopped && entered);
    CHECK_MSG(deep < 3000.0, "%.0f m deep", deep);
    CHECK_MSG(n->badWorld == 0, "%s", n->badWhy);
    nt_run(n, 8.0);
    j = world_find_uid(n->w[1], n->w[0]->crafts[i].uid);
    CHECK_MSG(j >= 0 && n->w[1]->crafts[j].soi == BODY_MOON, "j %d soi %d owner soi %d warp %d want %d t %.0f alt %.0f", j, j < 0 ? -1 : n->w[1]->crafts[j].soi, n->w[0]->crafts[i].soi, relay_warp_now(n->relay), n->w[0]->warpIndex, relay_time(n->relay) - at, (double)n->w[0]->crafts[i].altitude);
    CHECK_MSG(nt_agree(n) == NULL, "%s", nt_agree(n));
    nt_free(n);
    return over;
}

TEST(netsync_warp_stops_at_event) {
    unsigned k;
    for (k = 0; k < NT_SEEDS; k++) {
        double a = soi_run(100, 20, 5, 23 + 100 * k), b = soi_run(30, 220, 20, 23 + 100 * k);
        CHECK_MSG(fabs(a) < 2.0 && fabs(b) < 2.0, "seed %u: stopped %.2f and %.2f s from the event", k, a, b);
    }
}

// The other player does not want warp: held at 1x and told who holds it; once in the hangar, not held.
TEST(netsync_warp_needs_both) {
    static Craft bp;
    NtSim *n = nt_new(60, 20, 5, 31);
    NetStatus st;
    small(&bp);
    CHECK(nt_join(n));
    nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 8e5);
    nt_orbit(n, 1, &bp, BODY_EARTH, 2.4, 8e5);
    nt_run(n, 2.0);
    netsync_want_warp(n->s[0], 8);
    nt_run(n, 3.0);
    CHECK(relay_warp_now(n->relay) == 0);
    netsync_status(n->s[0], &st);
    CHECK(st.warpHeldBy == 2);
    netsync_scene(n->s[1], NET_SCENE_BUILD);
    nt_run(n, 2.0);
    CHECK(relay_warp_now(n->relay) == 8);
    netsync_status(n->s[0], &st);
    CHECK(st.warpHeldBy == 0);
    nt_free(n);
}
