// test_net_sync_long.c - a player who vanishes and returns, half an hour of play, broken messages.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_net_sync_util.h"
#include "test_flight_util.h"
#include "net/net_proto.h"
#include "net/net_craft.h"
#include "net/net_sync_int.h"
#include "sim/bodies.h"
#include "sim/remote.h"
#include "sim/simint.h"
#include "sim/terrain.h"

// Console k is gone for NT_DROP_S + 20 s in flight (20 s past the relay dropping it): the other gets its crafts, then it gets them back and flies on.
static void drop_flight(int k, int freeze, int lat, int jit, int loss, unsigned seed) {
    static Craft bp;
    NtSim *n = nt_new(lat, jit, loss, seed + 71u + (unsigned)(k * 2 + freeze));
    int i, u, held, parts;
    double alt;
    tf_ref2(&bp);
    CHECK(nt_join(n));
    nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5);
    nt_orbit(n, 1, &bp, BODY_EARTH, 2.4, 4e5);
    CHECK(nt_know(n, 2));                    // the relay can only hand over what reached it
    i = n->w[k]->active;
    u = n->w[k]->crafts[i].uid;
    parts = nt_parts(n->w[k], 2);
    alt = (double)n->w[k]->crafts[i].altitude;
    if (freeze) n->frozen[k] = 1;            // the lid is closed: the world there stands still
    n->cut[k] = 1;
    nt_run(n, NT_DROP_S + 20.0);
    held = nt_count(n->w[1 - k], 0);
    CHECK_MSG(held == 2, "the other holds %d crafts", held);
    n->frozen[k] = 0;
    n->cut[k] = 0;
    nt_run(n, 15.0);
    CHECK_MSG(nt_agree(n) == NULL, "%s", nt_agree(n));
    i = world_find_uid(n->w[k], u);
    CHECK(i >= 0 && !n->w[k]->crafts[i].remote && n->w[k]->active == i);
    CHECK(nt_count(n->w[0], 0) == 1 && nt_count(n->w[1], 0) == 1);
    CHECK(nt_parts(n->w[k], 2) == parts);
    if (i >= 0) CHECK_MSG(fabs((double)n->w[k]->crafts[i].altitude - alt) < 3000.0, "altitude %.0f -> %.0f", alt, (double)n->w[k]->crafts[i].altitude);
    CHECK_NEAR(n->w[0]->time, n->w[1]->time, 0.1);
    CHECK_MSG(n->badWorld == 0, "%s", n->badWhy);
    nt_free(n);
}

TEST(netsync_drop_flight) {
    int k, f;
    unsigned q;
    for (q = 0; q < NT_SEEDS; q++)
        for (k = 0; k < 2; k++)
            for (f = 0; f < 2; f++) {
                drop_flight(k, f, 60, 20, 5, 100 * q);
                drop_flight(k, f, 100, 100, 20, 100 * q);
            }
}

// ---- half an hour ----
static void busy(NtSim *n, int k) {          // both burn, turn and stage now and then
    World *w = n->w[k];
    Craft *c;
    double t = fmod(w->time, 60.0);
    if (w->active < 0 || !w->crafts[w->active].alive || w->crafts[w->active].remote) return;
    c = &w->crafts[w->active];
    c->throttle = t < 8.0 ? 0.3f : 0.0f;
    c->rotInput = t > 10.0 && t < 12.0 ? (k ? 0.3f : -0.3f) : 0.0f;
}

TEST(netsync_half_hour) {
    static Craft bp;
    NtSim *n = nt_new(80, 40, 5, 91);
    int k, i, m, worst = 0, mins = getenv("NET_LONG") ? 30 : 1;     // NET_LONG=1: the whole half hour
    long up0[2], dn0[2], dg[2];
    double t0;
    tf_ref2(&bp);
    CHECK(nt_join(n));
    for (k = 0; k < 2; k++)
        for (i = 0; i < 12; i++) nt_orbit(n, k, &bp, BODY_EARTH, 0.4 + 2.0 * k + 0.12 * i, 3e5 + 3e4 * i);
    CHECK(nt_count(n->w[0], 0) == 12 && nt_count(n->w[1], 0) == 12);
    nt_run(n, 20.0);
    CHECK_MSG(nt_agree(n) == NULL, "%s", nt_agree(n));
    n->input = busy;
    for (k = 0; k < 2; k++) { up0[k] = n->bytes[k][0]; dn0[k] = n->bytes[k][1]; dg[k] = n->dgrams[k][0]; }
    t0 = n->ms;
    for (m = 0; m < mins; m++) {
        const char *why;
        long b = n->bytes[0][0];
        nt_run(n, 60.0);
        b = (n->bytes[0][0] - b) / 60;
        if ((int)b > worst) worst = (int)b;
        n->input = NULL;                         // let the last messages arrive, then compare
        nt_run(n, 2.0);
        why = nt_agree(n);
        CHECK_MSG(why == NULL, "minute %d: %s", m, why ? why : "");
        n->input = busy;
    }
    t0 = (n->ms - t0) * 0.001;
    for (k = 0; k < 2; k++) {
        double up = (double)(n->bytes[k][0] - up0[k]) / t0 / 1024.0, dn = (double)(n->bytes[k][1] - dn0[k]) / t0 / 1024.0;
        printf("  %d min, 12 + 12 crafts, console %d: up %.2f KB/s (%.1f datagrams/s), down %.2f KB/s, worst minute up %.2f KB/s, crafts mine %d theirs %d\n",
               mins, k, up, (double)(n->dgrams[k][0] - dg[k]) / t0, dn, worst / 1024.0, nt_count(n->w[k], 0), nt_count(n->w[k], 1));
        CHECK(up < 8.0 && dn < 8.0);
        CHECK(nt_count(n->w[k], 2) <= WORLD_MAX_CRAFTS);
    }
    CHECK_NEAR(n->w[0]->time, n->w[1]->time, 0.1);
    CHECK_MSG(n->badWorld == 0, "%s", n->badWhy);
    nt_free(n);
}

// ---- broken messages ----
// The relay's own messages with bytes changed, cut short or made up never break a world.
TEST(netsync_fuzz) {
    static Craft bp;
    NtSim *n = nt_new(40, 10, 0, 97);
    long hurt = 0;
    int f, k, i, c0;
    tf_ref2(&bp);
    CHECK(nt_join(n));
    nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5);
    nt_orbit(n, 1, &bp, BODY_EARTH, 0.4002, 3e5);
    nt_run(n, 3.0);
    c0 = nt_count(n->w[0], 0);
    for (f = 0; f < 60 * 120; f++) {
        for (k = 0; k < 2; k++) {                 // straight into the message handlers, past the checksum
            unsigned char b[300];
            int len = (int)(nt_rand(n) % 280u);
            for (i = 0; i < len; i++) b[i] = (unsigned char)nt_rand(n);
            if (len > 8 && nt_rand(n) % 2u) {      // a real uid in front gets past the first checks
                uint32_t u = (uint32_t)n->w[1 - k]->crafts[n->w[1 - k]->active >= 0 ? n->w[1 - k]->active : 0].uid;
                memcpy(b + (nt_rand(n) % 2u ? 0 : 1), &u, 4);
            }
            if (nt_rand(n) % 3u == 0) ns_rx(n->s[k], (uint8_t)(1u + nt_rand(n) % (NM_COUNT + 2u)), b, (size_t)len);
            else {                                 // as a whole datagram
                netsync_take(n->s[k], b, (size_t)len, nt_now(n));
            }
            hurt++;
        }
        nt_frame(n);
    }
    printf("  fuzz: %ld made-up messages, worlds broken in %d frames%s%s, my crafts %d -> %d / %d\n", hurt, n->badWorld,
           n->badWorld ? ": " : "", n->badWorld ? n->badWhy : "", c0, nt_count(n->w[0], 0), nt_count(n->w[1], 0));
    CHECK(n->badWorld == 0);
    nt_free(n);
}

// Every real message the relay sends, with 1-4 bytes changed.
TEST(netsync_fuzz_real) {
    static Craft bp;
    NtSim *n = nt_new(40, 10, 5, 98);
    tf_ref2(&bp);
    CHECK(nt_join(n));
    n->spoil = 10;
    nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5);
    nt_orbit(n, 1, &bp, BODY_EARTH, 0.4002, 3e5);
    n->input = busy;
    nt_run(n, 180.0);
    CHECK_MSG(n->badWorld == 0, "%s", n->badWhy);
    n->spoil = 0;
    n->input = NULL;
    nt_run(n, 30.0);
    printf("  fuzz of real datagrams: %ld spoiled, worlds broken in %d frames, after 30 s clean: %s\n", n->spoiled, n->badWorld,
           nt_agree(n) ? nt_agree(n) : "both agree");
    CHECK_MSG(n->badWorld == 0, "%s", n->badWhy);
    nt_free(n);
}

// Real CRAFT, POSE and GROUP messages with 1-5 bytes changed, straight into the handler.
TEST(netsync_fuzz_craft) {
    static Craft bp;
    static uint8_t b[9000];
    NtSim *n = nt_new(40, 10, 0, 99);
    int f, pi;
    long sent = 0;
    uint32_t ver = 100000;
    tf_ref2(&bp);
    CHECK(nt_join(n));
    nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5);
    pi = nt_orbit(n, 1, &bp, BODY_EARTH, 0.4001, 3e5);
    nt_run(n, 3.0);
    for (f = 0; f < 60 * 60; f++) {
        NetW o;
        NetPose q;
        uint8_t type = NM_CRAFT;
        unsigned k, what = nt_rand(n) % 3u;
        const Craft *c = &n->w[1]->crafts[pi];
        nw_init(&o, b, sizeof b);
        if (what == 2) {
            type = NM_POSE;
            nw_u32(&o, (uint32_t)c->uid);
            net_pose_get(c, n->w[1]->time, 0.0f, 0.0f, &q);
            net_pose_write(&o, &q);
        } else {
            size_t len;
            uint32_t uid = (uint32_t)c->uid + (nt_rand(n) % 2u ? 0u : nt_rand(n) % 30u);
            if (what == 1) { type = NM_GROUP; nw_u8(&o, NM_CRAFT); nw_u16(&o, 0); }
            nw_u32(&o, uid);
            nw_u32(&o, ver += 4);
            if (net_craft_write(&o, c, n->w[1]->time) != 0) continue;
            len = o.n - (what == 1 ? 3u : 0u);
            if (what == 1) { b[1] = (uint8_t)len; b[2] = (uint8_t)(len >> 8); }
        }
        k = 1u + nt_rand(n) % 5u;
        while (k--) {
            unsigned at = nt_rand(n) % (unsigned)o.n;
            if (nt_rand(n) % 3u == 0 && at + 8 < o.n) memset(b + at, 0xff, 8);     // not a number
            else b[at] = (uint8_t)nt_rand(n);
        }
        ns_rx(n->s[0], type, b, nt_rand(n) % 10u ? o.n : nt_rand(n) % (o.n + 1u));
        sent++;
        nt_frame(n);
    }
    printf("  fuzz of real CRAFT / POSE / GROUP: %ld sent, worlds broken in %d frames%s%s, refused %ld\n", sent, n->badWorld,
           n->badWorld ? ": " : "", n->badWorld ? n->badWhy : "", (long)n->s[0]->bad);
    CHECK_MSG(n->badWorld == 0, "%s", n->badWhy);
    nt_free(n);
}
