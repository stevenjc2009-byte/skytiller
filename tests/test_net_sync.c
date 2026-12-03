// test_net_sync.c - joining, seeing each other fly, launching again (net_sync*.c).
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
#include "sim/staging.h"
#include "sim/terrain.h"

static int cmp(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

TEST(netsync_join) {
    NtSim *n = nt_new(40, 20, 5, 1);
    NetStatus a, b;
    CHECK(nt_join(n));
    netsync_status(n->s[0], &a);
    netsync_status(n->s[1], &b);
    CHECK(a.state == NS_ON && b.state == NS_ON);
    CHECK(a.player == 1 && b.player == 2 && a.pad != b.pad);
    CHECK(strcmp(a.who[2].name, "BOB") == 0 && strcmp(b.who[1].name, "ANN") == 0);
    nt_run(n, 5.0);
    CHECK_NEAR(n->w[0]->time, n->w[1]->time, 0.05);
    CHECK_NEAR(n->w[0]->time, relay_time(n->relay), 0.1);
    CHECK(n->badWorld == 0);
    nt_free(n);
}

// Both fly a two-stage rocket up at the same time, from two spots, turning, throttling and staging.
static void fly_up(NtSim *n, int k) {
    World *w = n->w[k];
    double t = w->time - n->user[k];
    Craft *c;
    if (w->active < 0 || !w->crafts[w->active].alive || n->user[2 + k] == 0.0) return;
    c = &w->crafts[w->active];
    if (n->user[2 + k] == 1.0 && t > 2.0) {
        world_stage(w);
        n->user[2 + k] = 2.0;
    }
    if (n->user[2 + k] < 2.0) return;
    c->throttle = n->user[4] != 0.0 ? (((int)(t / 2.0) & 1) ? 0.55f : 1.0f) : 1.0f;      // thrust changes
    if (n->user[5] != 0.0) c->throttle = 0.0f;                                          // engines off: coast
    tf_steer(c, TERRAIN_PAD_ANGLE - SKY_PI * 0.5 - (t > 12.0 ? (t - 12.0) * 0.008 : 0.0) * (k ? 1.0 : 0.6));
}

static void measure(NtSim *n, int u0, int u1, NtPath *h, double sec, double *err, double *rotErr, int *cnt) {
    int f, k, uid[2] = { u0, u1 };
    for (f = 0; f < (int)(sec * 60.0); f++) {
        nt_frame(n);
        for (k = 0; k < 2; k++) {
            nt_note(&h[k], n->w[k], uid[k]);
            nt_note(&h[2 + k], n->w[1 - k], uid[k]);        // the copy; looked at 30 frames later, when the truth is known
        }
        for (k = 0; k < 2; k++) {
            const NtPoint *c = &h[2 + k].p[(h[2 + k].n + NT_HIST - 31) % NT_HIST];
            Vec2d r = c->r, truth;
            double rot = c->rot, trot;
            if (h[2 + k].n < 31 || !nt_at(&h[k], c->t, &truth, &trot)) continue;
            err[*cnt] = v2d_len(v2d_sub(r, truth));
            rotErr[*cnt] = fabs(wrap_angle(rot - trot));
            (*cnt)++;
        }
    }
}

static double pct(double *v, int n, double p) {
    if (n < 1) return -1.0;
    qsort(v, (size_t)n, sizeof *v, cmp);
    return v[(int)((double)(n - 1) * p)];
}

static void ascent(int lat, int jit, int loss, unsigned seed, double *p95, double *pmax) {
    static double err[20000], rerr[20000];
    static NtPath h[4];
    static Craft bp;
    NtSim *n = nt_new(lat, jit, loss, seed);
    int i0, i1, u0, u1, cnt = 0;
    long b0;
    double e95, emax;
    tf_ref2(&bp);
    memset(h, 0, sizeof h);
    CHECK(nt_join(n));
    i0 = nt_ground(n, 0, &bp, TERRAIN_PAD_ANGLE);
    i1 = nt_ground(n, 1, &bp, TERRAIN_PAD_ANGLE - 600.0 / g_bodies[BODY_EARTH].radius);
    CHECK(i0 >= 0 && i1 >= 0);
    u0 = n->w[0]->crafts[i0].uid;
    u1 = n->w[1]->crafts[i1].uid;
    n->input = fly_up;
    nt_run(n, 1.0);
    n->user[0] = n->w[0]->time;
    n->user[1] = n->w[1]->time;
    n->user[2] = n->user[3] = 1.0;
    nt_run(n, 4.0);
    // steady thrust
    measure(n, u0, u1, h, 12.0, err, rerr, &cnt);
    e95 = pct(err, cnt, 0.95); emax = pct(err, cnt, 1.0);
    printf("  ascent %d+%dms/%d%%: steady thrust: n %d, 95%% %.2f m, max %.2f m, turn 95%% %.2f deg\n",
           lat, jit, loss, cnt, e95, emax, pct(rerr, cnt, 0.95) * 57.2958);
    CHECK_MSG(e95 < 0.1 && emax < 0.5, "steady thrust: 95%% %.2f m, max %.2f m", e95, emax);
    n->user[4] = 1.0;
    cnt = 0;
    b0 = n->bytes[0][0];
    measure(n, u0, u1, h, 30.0, err, rerr, &cnt);
    *p95 = pct(err, cnt, 0.95); *pmax = pct(err, cnt, 1.0);
    printf("  ascent %d+%dms/%d%%: thrust changes every 2 s: n %d, 95%% %.2f m, max %.2f m, turn 95%% %.2f deg, up %.2f KB/s, alt %.0f m, speed %.0f\n",
           lat, jit, loss, cnt, *p95, *pmax, pct(rerr, cnt, 0.95) * 57.2958, (double)(n->bytes[0][0] - b0) / 30.0 / 1024.0,
           (double)n->w[0]->crafts[n->w[0]->active].altitude, v2d_len(tf_rel_vel(n->w[0], n->w[0]->active)));
    CHECK((double)n->w[0]->crafts[n->w[0]->active].altitude > 5000.0);
    n->user[5] = 1.0;
    nt_run(n, 2.0);
    cnt = 0;
    measure(n, u0, u1, h, 15.0, err, rerr, &cnt);
    e95 = pct(err, cnt, 0.95); emax = pct(err, cnt, 1.0);
    printf("  ascent %d+%dms/%d%%: coast: n %d, 95%% %.2f m, max %.2f m\n", lat, jit, loss, cnt, e95, emax);
    CHECK_MSG(emax < 3.0 || loss > 10 || lat > 150, "coast error max %.2f m", emax);
    CHECK_MSG(n->badWorld == 0, "world_check: %s", n->badWhy ? n->badWhy : "");
    CHECK_MSG(nt_agree(n) == NULL, "%s", nt_agree(n));
    nt_free(n);
}

TEST(netsync_ascent) {
    double p95, pmax;
    unsigned k;
    ascent(30, 10, 0, 3, &p95, &pmax);
    CHECK_MSG(pmax < 2.0, "thrust changes: max %.2f m", pmax);
    for (k = 0; k < NT_SEEDS; k++) {
        ascent(100, 20, 5, 3 + 100 * k, &p95, &pmax);
        CHECK_MSG(pmax < 2.0, "thrust changes: max %.2f m", pmax);
        ascent(150, 100, 20, 3 + 100 * k, &p95, &pmax);
    }
}

// Both launch, then both build and launch again while the old rockets fly on.
TEST(netsync_launch_again) {
    static Craft bp;
    NtSim *n = nt_new(60, 30, 5, 5);
    int i0, u0;
    tf_ref2(&bp);
    CHECK(nt_join(n));
    i0 = nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5);
    nt_orbit(n, 1, &bp, BODY_EARTH, 2.4, 4e5);
    u0 = n->w[0]->crafts[i0].uid;
    nt_run(n, 3.0);
    CHECK(nt_agree(n) == NULL);
    CHECK(nt_count(n->w[0], 2) == 2);
    CHECK(nt_ground(n, 0, &bp, TERRAIN_PAD_ANGLE) >= 0);
    nt_run(n, 3.0);
    CHECK(nt_ground(n, 1, &bp, TERRAIN_PAD_ANGLE - 600.0 / g_bodies[BODY_EARTH].radius) >= 0);
    nt_run(n, 3.0);
    CHECK_MSG(nt_agree(n) == NULL, "%s", nt_agree(n));
    CHECK(nt_count(n->w[0], 2) == 4 && nt_count(n->w[1], 2) == 4);
    CHECK(world_find_uid(n->w[0], u0) >= 0 && world_find_uid(n->w[1], u0) >= 0);
    CHECK(n->w[0]->crafts[world_find_uid(n->w[0], u0)].onRails);
    CHECK(n->w[0]->crafts[0].uid / NET_UID_STRIDE == 1 || n->w[0]->crafts[0].remote);
    // the cap: never more than 12 of mine, the other player's never go
    {
        int k;
        for (k = 0; k < 20; k++) nt_orbit(n, 0, &bp, BODY_EARTH, 0.4 + 0.05 * k, 5e5);
        CHECK(nt_count(n->w[0], 0) == 12);
        nt_run(n, 6.0);
        CHECK_MSG(nt_agree(n) == NULL, "%s", nt_agree(n));
        CHECK(nt_count(n->w[1], 1) == 12 && nt_count(n->w[0], 1) == 2);
    }
    CHECK(n->badWorld == 0);
    nt_free(n);
}

// A world of crafts from before the join (a single-player world) is not lost and gets new uids.
TEST(netsync_flags_and_stage) {
    static Craft bp;
    NtSim *n = nt_new(50, 10, 5, 6);
    int i0, before;
    tf_ref2(&bp);
    CHECK(nt_join(n));
    i0 = nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5);
    nt_run(n, 2.0);
    before = nt_parts(n->w[0], 2);
    n->w[0]->crafts[i0].throttle = 1.0f;
    world_stage(n->w[0]);
    nt_run(n, 1.0);
    world_stage(n->w[0]);
    nt_run(n, 3.0);
    CHECK(nt_count(n->w[0], 2) >= 2);
    CHECK(nt_parts(n->w[0], 2) == before && nt_parts(n->w[1], 2) == before);
    CHECK_MSG(nt_agree(n) == NULL, "%s", nt_agree(n));
    n->w[0]->flags[0].body = BODY_MOON;
    n->w[0]->flags[0].ang = 1.5;
    strcpy(n->w[0]->flags[0].label, "ANN 1");
    n->w[0]->nflags = 1;
    nt_run(n, 2.0);
    CHECK(n->w[1]->nflags == 1 && n->w[1]->flags[0].body == BODY_MOON && strcmp(n->w[1]->flags[0].label, "ANN 1") == 0);
    nt_run(n, 1.0);
    CHECK(n->w[0]->nflags == 1 && n->w[1]->nflags == 1);
    CHECK(n->badWorld == 0);
    nt_free(n);
}

// Launching onto the pad: my own rocket there is recovered, another player's blocks it.
TEST(netsync_pad) {
    static Craft bp;
    NtSim *n = nt_new(40, 10, 0, 7);
    Craft c;
    int i, u;
    tf_ref2(&bp);
    CHECK(nt_join(n));
    blueprint_spawn(&bp, &c, n->w[0]->time, 0, 0);
    i = netsync_launch(n->s[0], &c);
    CHECK(i >= 0);
    u = n->w[0]->crafts[i].uid;
    nt_run(n, 3.0);
    blueprint_spawn(&bp, &c, n->w[1]->time, 0, 0);
    CHECK(netsync_launch(n->s[1], &c) == -2);
    blueprint_spawn(&bp, &c, n->w[0]->time, 0, 0);
    i = netsync_launch(n->s[0], &c);
    CHECK(i >= 0 && n->w[0]->active == i && n->w[0]->crafts[i].uid != u);
    nt_run(n, 3.0);
    CHECK(nt_count(n->w[0], 2) == 1 && nt_count(n->w[1], 2) == 1);
    CHECK_MSG(nt_agree(n) == NULL, "%s", nt_agree(n));
    nt_free(n);
}

// The caller's clock may start anywhere (a 3DS gives the low 32 bits of its time): HELLO must go at once.
static void count_send(void *user, const void *data, size_t n) {      // HELLOs only, not keep-alives
    if (n > 16 && (((const uint8_t *)data)[16] & 0x7f) == NM_HELLO) ++*(int *)user;
}
TEST(netsync_hello_any_clock) {
    static const uint32_t start[] = { 0, 1, 5000, 0x7ffffff0u, 0x80000000u, 0x90000000u, 0xfffffc00u };
    for (size_t i = 0; i < sizeof start / sizeof start[0]; i++) {
        NetSync *s = netsync_new("A", "", 7);
        int sent = 0;
        netsync_pre(s, start[i]);
        netsync_post(s, start[i], count_send, &sent);
        CHECK(sent > 0);
        netsync_free(s);
    }
}
