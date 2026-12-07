// test_net_hitch.c - lane-vanish: a player whose line hiccups (old 3DS wireless: Wi-Fi blip, new socket = new
// source port, NAT / tunnel rebinding) must not vanish from the other player's screen: name in the player
// list, craft in the world. The relay used to ignore a valid session token from an address it did not know,
// so the player was dropped after NET_TIMEOUT_MS (10 s) and only rejoined after his own 10 s of silence.
#include <stdio.h>
#include <stdlib.h>
#include "t.h"
#include "test_net_sync_util.h"
#include "test_flight_util.h"
#include "net/net_proto.h"
#include "sim/bodies.h"

// What console 0 sees of console 1: is he listed as connected, and does his craft exist as a remote craft.
static int sees_connected(NtSim *n) {
    NetStatus st;
    netsync_status(n->s[0], &st);
    return st.who[2].connected;
}

typedef struct { double goneMs, longest, since; int hidden; int events; } Gap;

static void watch(NtSim *n, Gap *g) {
    int shown = sees_connected(n) && nt_count(n->w[0], 1) >= 1;
    if (!shown) {
        if (!g->hidden) { g->hidden = 1; g->since = n->ms; g->events++; }
        g->goneMs = n->ms - g->since;
        if (g->goneMs > g->longest) g->longest = g->goneMs;
    } else g->hidden = 0;
}

// Console 1's line is dead for `blip` seconds (0 = no outage) and comes back from `bumps` new source addresses,
// one every `gap` seconds, while he keeps flying. Returns how long console 0 saw him gone (listed or craft).
static double run_roam(double blip, int bumps, double gap, double after, int lat, int jit, int loss, unsigned seed) {
    static Craft bp;
    NtSim *n = nt_new(lat, jit, loss, seed);
    Gap g = { 0 };
    int i, f, b;
    tf_ref2(&bp);
    if (!nt_join(n)) { printf("  join failed\n"); nt_free(n); return 1e9; }
    nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5);
    nt_orbit(n, 1, &bp, BODY_EARTH, 2.4, 4e5);
    nt_know(n, 2);
    nt_run(n, 5.0);
    n->cut[1] = blip > 0.0;
    for (b = 0; b < bumps; b++) {
        n->bump[1]++;                                       // the socket was opened again: a new port
        f = (int)((b == bumps - 1 && blip > 0.0 ? blip : gap) * 60.0);
        for (i = 0; i < f; i++) { nt_frame(n); watch(n, &g); }
    }
    n->cut[1] = 0;
    f = (int)(after * 60.0);
    for (i = 0; i < f; i++) { nt_frame(n); watch(n, &g); }
    printf("  blip %.1f bumps %d gap %.1f: hidden %d times, longest %.0f ms, relay says console1 conn %d\n", blip, bumps, gap, g.events, g.longest, sees_connected(n));
    nt_free(n);
    return g.longest;
}

TEST(hitch_new_port_after_blip_keeps_player) {
    static const double blips[] = { 0.3, 1.0, 3.0, 6.0, 9.0 };
    int k;
    for (k = 0; k < 5; k++) {
        double gone = run_roam(blips[k], 1, 0.0, 30.0, 80, 40, 5, 700u + (unsigned)k);
        CHECK_MSG(gone < 500.0, "blip %.1f s + new port: gone from his screen for %.0f ms", blips[k], gone);
    }
}

TEST(hitch_new_port_without_outage_keeps_player) {
    double gone = run_roam(0.0, 1, 0.0, 30.0, 80, 40, 5, 710u);
    CHECK_MSG(gone < 500.0, "new port, line never down: gone for %.0f ms", gone);
}

TEST(hitch_ports_changing_again_and_again_keeps_player) {
    double gone = run_roam(0.0, 4, 0.2, 30.0, 80, 40, 5, 720u);     // 4 new ports in 0.8 s
    CHECK_MSG(gone < 500.0, "four new ports in a row: gone for %.0f ms", gone);
}

// Both ways dead for 12 s and 25 s (longer than the old 10 s patience, shorter than RL_LIVE_MS) with a new port
// after it: he must never leave Ann's screen. 35 s is a real loss: he is dropped, and is back within 8 s of the line.
TEST(hitch_outage_inside_the_patience_keeps_player) {
    static const double secs[] = { 12.0, 25.0 };
    int k;
    for (k = 0; k < 2; k++) {
        double gone = run_roam(secs[k], 1, 0.0, 30.0, 80, 40, 5, 730u + (unsigned)k);
        CHECK_MSG(gone < 500.0, "%.0f s outage + new port: gone from his screen for %.0f ms", secs[k], gone);
    }
}

TEST(hitch_outage_past_the_patience_comes_back_fast) {
    double gone = run_roam(35.0, 1, 0.0, 30.0, 80, 40, 5, 740u);
    CHECK_MSG(gone < 8000.0, "35 s outage + new port: gone for %.0f ms", gone);
}

// Console 1's datagrams to the relay are lost for `quiet` seconds, what the relay sends him still arrives.
static double run_up(double quiet, int lat, int jit, int loss, unsigned seed) {
    static Craft bp;
    NtSim *n = nt_new(lat, jit, loss, seed);
    Gap g = { 0 };
    int i, f;
    tf_ref2(&bp);
    if (!nt_join(n)) { printf("  join failed\n"); nt_free(n); return 1e9; }
    nt_orbit(n, 0, &bp, BODY_EARTH, 0.4, 3e5);
    nt_orbit(n, 1, &bp, BODY_EARTH, 2.4, 4e5);
    nt_know(n, 2);
    nt_run(n, 5.0);
    n->cutUp[1] = 1;
    f = (int)(quiet * 60.0);
    for (i = 0; i < f; i++) { nt_frame(n); watch(n, &g); }
    n->cutUp[1] = 0;
    for (i = 0; i < 60 * 40; i++) { nt_frame(n); watch(n, &g); }
    printf("  upstream quiet %.1f s: hidden %d times, longest %.0f ms\n", quiet, g.events, g.longest);
    nt_free(n);
    return g.longest;
}

// What reached the field: his datagrams to the relay stop for a bit over 10 s (the relay used to drop him after
// NET_TIMEOUT_MS = 10 s and from then ignore his session token), while the relay's own datagrams still reach
// him, so his console never notices anything and keeps flying; it only rejoined after 10 s of hearing nothing.
TEST(hitch_upstream_blackout_keeps_player) {
    static const double q[] = { 3.0, 8.0, 10.5, 12.0, 18.0, 25.0 };
    int k;
    for (k = 0; k < 6; k++) {
        double gone = run_up(q[k], 80, 40, 5, 800u + (unsigned)k);
        CHECK_MSG(gone < 500.0, "upstream blackout %.1f s: gone from his screen for %.0f ms", q[k], gone);
    }
}
