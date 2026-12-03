// test_net_sync_meet.c - two players' crafts crash into each other, dock and undock.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_net_sync_util.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/dock.h"
#include "sim/net_hit.h"
#include "sim/remote.h"
#include "sim/simint.h"
#include "sim/world_int.h"

static void ship(Craft *bp) {
    int pod, t;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    blueprint_attach(bp, P_DOCK_1, pod, ATT_TOP, 0.0f, 0);
    t = blueprint_attach(bp, P_TANK_1x2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(bp);
}

// Console k's craft ub nose to nose with the other's craft ua, the two ports `gap` m apart, closing at v m/s.
static void face(NtSim *n, int k, int ua, int ub, double gap, double v) {
    World *w = n->w[k];
    const Craft *a = &w->crafts[world_find_uid(w, ua)];        // the copy: what this player sees
    Craft *b = &w->crafts[world_find_uid(w, ub)];
    Vec2f ta = { 0, 0 }, tb = { 0, 0 }, na, nb;
    Vec2d axis = v2d_rot(v2d(0.0, 1.0), a->rot), fb;
    dock_face(a, tf_find(a, P_DOCK_1), &ta, &na);
    dock_face(b, tf_find(b, P_DOCK_1), &tb, &nb);
    fb = v2d_add(craft_local_to_world(a, ta), v2d_scale(axis, gap));
    b->soi = a->soi;
    b->onRails = 0;
    b->grounded = 0;
    b->rot = a->rot + SKY_PI;
    b->angv = 0.0;
    b->pos = v2d_sub(fb, v2d_rot(v2d((double)(tb.x - b->com.x), (double)(tb.y - b->com.y)), b->rot));
    b->vel = v2d_sub(a->vel, v2d_scale(axis, v));
    b->dockLock = 0.0f;
}

// ---- crashes ----
static void crash(double v, int lat, int jit, int loss, unsigned seed, int *left0, int *left1, int tell) {
    static Craft bp;
    NtSim *n = nt_new(lat, jit, loss, seed * 100u + (unsigned)v);
    int i0, i1, u0, u1, p0, k, left[2][2], uid[2];
    ship(&bp);
    CHECK(nt_join(n));
    i0 = nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5);
    i1 = nt_orbit(n, 1, &bp, BODY_EARTH, 2.4, 3e5);
    uid[0] = u0 = n->w[0]->crafts[i0].uid;
    uid[1] = u1 = n->w[1]->crafts[i1].uid;
    p0 = n->w[0]->crafts[i0].nparts;
    nt_run(n, 3.0);
    for (k = 0; k < 20 && (world_find_uid(n->w[1], u0) < 0 || world_find_uid(n->w[0], u1) < 0); k++) nt_run(n, 1.0);   // a bad line takes its time
    face(n, 1, u0, u1, 20.0 + v * 1.5, v);      // 1.5 s away
    nt_run(n, 1.5 + 25.0 / v + 6.0);
    for (k = 0; k < 25 && nt_agree(n); k++) nt_run(n, 1.0);       // the news of the last split, sent again: up to 14 s at 20 % loss
    for (k = 0; k < 2; k++) {                    // what is left of the crafts themselves, in both worlds
        int j = world_find_uid(n->w[0], uid[k]), q = world_find_uid(n->w[1], uid[k]);
        left[0][k] = j < 0 ? 0 : n->w[0]->crafts[j].nparts;
        left[1][k] = q < 0 ? 0 : n->w[1]->crafts[q].nparts;
    }
    if (tell)
        printf("  crash %.0f m/s %d+%dms/%d%%: ANN %d -> %d parts, BOB %d -> %d parts (world 1 says %d, %d)\n",
               v, lat, jit, loss, p0, left[0][0], p0, left[0][1], left[1][0], left[1][1]);
    CHECK_MSG(nt_agree(n) == NULL, "%.0f m/s: %s", v, nt_agree(n));
    CHECK_MSG(left[0][0] == left[1][0] && left[0][1] == left[1][1], "%.0f m/s: the worlds tell different damage", v);
    CHECK_MSG(n->badWorld == 0, "%s", n->badWhy);
    *left0 = p0 - left[0][0];
    *left1 = p0 - left[0][1];
    nt_free(n);
}

// The same crash in one single-player world, for comparison.
static void crash_alone(double v) {
    static World w;
    static Craft bp;
    Craft c;
    NtSim fake;
    int i, j, p0;
    ship(&bp);
    i = tf_spawn(&w, &bp);
    p0 = w.crafts[i].nparts;
    tf_place(&w, i, BODY_EARTH, 0.4, 3e5, 0, 0.0, sqrt(g_bodies[BODY_EARTH].gm / (g_bodies[BODY_EARTH].radius + 3e5)));
    blueprint_spawn(&bp, &c, 0.0, 77, 0);
    j = world_add_craft(&w, &c);
    tf_place(&w, j, BODY_EARTH, 0.4001, 3e5, 0, 0.0, sqrt(g_bodies[BODY_EARTH].gm / (g_bodies[BODY_EARTH].radius + 3e5)));
    tf_run(&w, 1.0);
    memset(&fake, 0, sizeof fake);
    fake.w[0] = &w;
    face(&fake, 0, w.crafts[i].uid, w.crafts[j].uid, 20.0 + v * 1.5, v);
    tf_run(&w, 1.5 + 25.0 / v + 6.0);
    printf("  crash %.0f m/s in single player: %d -> %d and %d parts\n", v, p0,
           w.crafts[i].alive ? w.crafts[i].nparts : 0, w.crafts[j].alive ? w.crafts[j].nparts : 0);
}

TEST(netsync_crash) {
    int a, b, i;
    static const int net[3][3] = { { 30, 10, 0 }, { 100, 20, 5 }, { 150, 100, 20 } };
    crash_alone(5.0);
    crash_alone(20.0);
    crash_alone(100.0);
    for (i = 0; i < 10; i++) {                               // the bad line with eight seeds
        int q = i < 2 ? i : 2, lat = net[q][0], jit = net[q][1], loss = net[q][2];
        unsigned seed = (unsigned)i + 41u;
        crash(5.0, lat, jit, loss, seed, &a, &b, i < 3);
        CHECK_MSG((a <= 1 && b <= 1) || a + b == 0, "5 m/s broke %d and %d parts", a, b);   // a bump (or they docked)
        crash(20.0, lat, jit, loss, seed, &a, &b, i < 3);
        CHECK_MSG(a >= 1 && b >= 1, "20 m/s broke %d and %d parts", a, b);
        crash(100.0, lat, jit, loss, seed, &a, &b, i < 3);
        CHECK_MSG(a >= 1 && b >= 1, "100 m/s broke %d and %d parts", a, b);
    }
}

// ---- docking ----
static int s_u[2], s_owner, s_parts;

static int merged(NtSim *n) {
    int i, k, ok = 0;
    for (k = 0; k < 2; k++)
        for (i = 0; i < WORLD_MAX_CRAFTS; i++)
            if (n->w[k]->crafts[i].alive && n->w[k]->crafts[i].nparts == s_parts) ok++;
    return ok == 2 && nt_count(n->w[0], 2) == 1 && nt_count(n->w[1], 2) == 1;
}

static int parted(NtSim *n) {
    int k;
    for (k = 0; k < 2; k++)
        if (nt_count(n->w[k], 2) != 2 || nt_count(n->w[k], 0) != 1) return 0;
    return nt_agree(n) == NULL;
}

static int flown_again(NtSim *n) {
    return parted(n) && n->w[0]->active >= 0 && n->w[1]->active >= 0 &&
           !n->w[0]->crafts[n->w[0]->active].remote && !n->w[1]->crafts[n->w[1]->active].remote;
}

static int the_craft(const World *w) {
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (w->crafts[i].alive) return i;
    return -1;
}

static int my_uid(const World *w) {
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (w->crafts[i].alive && !w->crafts[i].remote) return w->crafts[i].uid;
    return -1;
}

// A merge is several resent messages one after the other: at 20 % loss per hop it has been seen to take 13.8 s.
#define DOCK_WAIT 25.0

static int docking(int times, int lat, int jit, int loss, unsigned seed) {
    static Craft bp;
    NtSim *n = nt_new(lat, jit, loss, seed);
    int r, ok = 0, tries = 0, rode = 0;
    double slow = 0.0, sum = 0.0, sumU = 0.0;
    ship(&bp);
    CHECK(nt_join(n));
    nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5);
    nt_orbit(n, 1, &bp, BODY_EARTH, 2.4, 3e5);
    CHECK(nt_know(n, 2));                          // on a bad line a CRAFT needs 5 s and more
    s_parts = nt_parts(n->w[0], 2);
    for (r = 0; r < times; r++) {
        int mover = r & 1, i, t;
        double t0;
        const Craft *c;
        s_u[0] = my_uid(n->w[0]);
        s_u[1] = my_uid(n->w[1]);
        if (s_u[0] < 0 || s_u[1] < 0) break;
        for (t = 0; t < 4; t++) {                  // a missed approach is flown again, as a player would
            tries++;
            n->w[1 - mover]->crafts[world_find_uid(n->w[1 - mover], s_u[1 - mover])].angv = 0.0;
            nt_run(n, 4.0);                        // the copy settles, the ports rearm
            face(n, mover, s_u[1 - mover], s_u[mover], 0.6, 0.3);
            t0 = n->ms;
            if (nt_until(n, DOCK_WAIT, merged)) break;
        }
        if (t == 4) { printf("  no merge in round %d: %s\n", r, nt_agree(n) ? nt_agree(n) : "lists agree"); break; }
        if (n->ms - t0 > slow) slow = n->ms - t0;
        sum += n->ms - t0;
        nt_run(n, 3.0);
        i = the_craft(n->w[0]);
        c = &n->w[0]->crafts[i];
        s_owner = c->remote ? 1 : 0;
        CHECK_MSG(s_owner == 0, "player 2 merged it");
        CHECK_MSG(nt_agree(n) == NULL, "round %d merged: %s", r, nt_agree(n));
        CHECK(nt_parts(n->w[0], 2) == s_parts && nt_parts(n->w[1], 2) == s_parts);
        rode += netsync_riding(n->s[1]) >= 0 && netsync_riding(n->s[0]) < 0;
        t0 = n->ms;
        if (r % 3 == 0) world_undock(n->w[0], i, tf_find(c, P_DOCK_1));
        else CHECK(netsync_request_undock(n->s[1], (uint32_t)n->w[1]->crafts[the_craft(n->w[1])].uid, 0xFFFF));
        if (!nt_until(n, DOCK_WAIT, flown_again)) {
            printf("  round %d: not apart: %s; crafts %d/%d mine %d/%d\n", r, nt_agree(n) ? nt_agree(n) : "lists agree",
                   nt_count(n->w[0], 2), nt_count(n->w[1], 2), nt_count(n->w[0], 0), nt_count(n->w[1], 0));
            break;
        }
        sumU += n->ms - t0;
        CHECK(nt_parts(n->w[0], 2) == s_parts && nt_parts(n->w[1], 2) == s_parts);
        CHECK(nt_parts(n->w[0], 0) == s_parts / 2 && nt_parts(n->w[1], 0) == s_parts / 2);
        ok++;
    }
    printf("  docking %d+%dms/%d%%: %d of %d docked and undocked (%d approaches), riding known %d times, merge %.0f ms mean, %.0f ms worst, undock %.0f ms mean\n",
           lat, jit, loss, ok, times, tries, rode, ok ? sum / ok : 0.0, slow, ok ? sumU / ok : 0.0);
    CHECK(rode == ok);
    CHECK_MSG(n->badWorld == 0, "%s", n->badWhy);
    nt_free(n);
    return ok;
}

TEST(netsync_dock) {
    unsigned k;
    CHECK(docking(8, 30, 10, 0, 51) == 8);
    CHECK(docking(8, 100, 20, 5, 52) == 8);
    CHECK(docking(50, 60, 60, 20, 53) == 50);
    for (k = 1; k < NT_SEEDS; k++) CHECK_MSG(docking(10, 60, 60, 20, 53 + 100 * k) == 10, "seed %u", k);
}

// A player vanishes for 30 s at every moment of a docking; afterwards: every craft once, one owner each.
TEST(netsync_dock_drop) {
    static Craft bp;
    int at, who, done = 0, bad = 0, merges = 0;
    ship(&bp);
    for (who = 0; who < 2; who++)
        for (at = 0; at < 12; at++) {
            NtSim *n = nt_new(80, 40, 10, 61u + (unsigned)(at * 2 + who));
            const char *why;
            CHECK(nt_join(n));
            nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5);
            nt_orbit(n, 1, &bp, BODY_EARTH, 2.4, 3e5);
            CHECK(nt_know(n, 2));
            s_parts = nt_parts(n->w[0], 2);
            s_u[0] = my_uid(n->w[0]);
            s_u[1] = my_uid(n->w[1]);
            face(n, at & 1, s_u[1 - (at & 1)], s_u[at & 1], 0.6, 0.3);
            nt_run(n, 0.9 + at * 0.12);
            n->cut[who] = 1;
            nt_run(n, 30.0);
            n->cut[who] = 0;
            nt_run(n, 25.0);
            why = nt_agree(n);
            done++;
            merges += nt_count(n->w[0], 2) == 1;
            if (why || nt_parts(n->w[0], 2) != s_parts || nt_parts(n->w[1], 2) != s_parts || n->badWorld) {
                bad++;
                printf("  drop who %d at %d: %s, parts %d/%d of %d, crafts %d/%d, bad %s\n", who, at, why ? why : "agree", nt_parts(n->w[0], 2),
                       nt_parts(n->w[1], 2), s_parts, nt_count(n->w[0], 2), nt_count(n->w[1], 2), n->badWorld ? n->badWhy : "-");
            }
            if (!bad) CHECK(nt_count(n->w[0], 2) == 1 || (my_uid(n->w[0]) > 0 && my_uid(n->w[1]) > 0));
            nt_free(n);
        }
    printf("  drop while docking: %d runs, %d wrong, %d ended docked\n", done, bad, merges);
    CHECK(bad == 0);
    CHECK(merges > 0);
}

// A HIT is for the console that missed the contact: it counts once, and only from another player's craft.
TEST(netsync_hit_message) {
    static Craft bp;
    NtSim *n = nt_new(40, 10, 0, 45);
    NetHit h;
    World *w;
    Craft *c;
    Vec2d v;
    int i0, i1, p0;
    ship(&bp);
    CHECK(nt_join(n));
    i0 = nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5);
    i1 = nt_orbit(n, 1, &bp, BODY_EARTH, 2.4, 3e5);
    nt_run(n, 3.0);
    w = n->w[0];
    c = &w->crafts[i0];
    memset(&h, 0, sizeof h);
    h.from = n->w[1]->crafts[i1].uid;
    h.to = c->uid;
    h.partTo = tf_find(c, P_DOCK_1);
    h.vin = 60.0f;
    h.nx = 1.0f;
    h.impulse = 2.0f * c->mass;
    p0 = c->nparts;
    v = c->vel;
    CHECK(net_hit_apply(w, &h) == 1);
    CHECK_NEAR(v2d_len(v2d_sub(c->vel, v)), 2.0, 0.1);
    CHECK(c->nparts < p0);
    CHECK(net_hit_apply(w, &h) == 0);               // the same crash again
    h.from = c->uid;
    h.to = n->w[1]->crafts[i1].uid;
    CHECK(net_hit_apply(w, &h) == 0);               // never on a copy
    nt_free(n);
}
