// test_net_soak_ausoak.c - the multiplayer soak: a relay, three honest consoles and a hostile seat over a lossy line,
// random actions and faults, invariants every two seconds and after every heal. See docs/MULTIPLAYER.md for the protocol.
//   AUSOAK_SEEDS=N       seeds 1..N (default 20)           AUSOAK_SEEDS=first:count   seeds first..first+count-1
//   AUSOAK_EPOCHS=E      chaos + heal rounds per seed (default 2)
//   AUSOAK_V=1           one line per epoch
// A failing seed prints its one-line repro.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "t.h"
#include "test_net_soak_ausoak.h"
#include "sim/terrain.h"

typedef struct { int ok; uint32_t hash; double worst; long ticks; char why[200]; int nlaunch, nstage, ndock, nundock, nreborn, nstale, nfault, nbyes; long junk, replayed; int maxq; } SkResult;

static int env_int(const char *name, int def) { const char *v = getenv(name); return v && *v ? atoi(v) : def; }

static void chaos_run(Sk *k, double sec) {
    int i, f = (int)(sec * 60.0 + 0.5);
    for (i = 0; i < f && !k->why[0]; i++) {
        if (sk_below(k, 24) == 0) sk_act(k);
        sk_tick(k);
        if (k->tick % 120 == 0) sk_check_light(k);
    }
}

// The first one in alone, then the others one by one: player ids are their numbers + 1, whatever the line does.
static int join_all(Sk *k) {
    int c, t;
    k->frozen[1] = k->frozen[2] = 1;
    for (c = 0; c < SK_N; c++) {
        for (t = 0; t < 40 && !sk_ready(k, c); t++) { sk_run(k, 1.0); k->frozen[c] = 0; }
        k->frozen[c] = 0;
        for (t = 0; t < 60 && !netsync_ready(k->s[c]); t++) sk_run(k, 1.0);
        if (!netsync_ready(k->s[c])) { sk_fail(k, "console %d never joined", c); return 0; }
    }
    sk_hostile_mode(k, 0);
    for (t = 0; t < 30 && !k->hOn; t++) sk_run(k, 1.0);
    if (!k->hOn) { sk_fail(k, "the hostile seat never got a seat"); return 0; }
    return !k->why[0];
}

static SkResult run_seed(unsigned seed, int epochs, int verbose) {
    SkResult r;
    Sk *k = sk_new(seed);
    int e, prevSites = terrain_sites();
    memset(&r, 0, sizeof r);
    terrain_set_sites(1);                       // berth pads exist
    k->calm = seed % 4u != 0u;                  // one run in four stages rockets: debris may be culled, so its ledger is an upper bound
    if (join_all(k)) {
        for (e = 0; e < epochs && !k->why[0]; e++) {
            double took;
            sk_net_chaos(k);
            if (env_int("AUSOAK_LINE", 1) == 0) sk_net_heal(k);       // AUSOAK_LINE=0: a clean line (tells a sim effect from a network one)
            k->chaos = 1;
            sk_hostile_mode(k, (int)sk_below(k, 3));
            chaos_run(k, 20.0 + (double)sk_below(k, 40));
            sk_net_heal(k);
            k->chaos = 0;
            sk_hostile_mode(k, 0);
            sk_faults_clear(k);
            sk_run(k, 3.0);
            sk_replay(k, (int)sk_below(k, SK_N));
            sk_replay(k, SK_H);
            if (!getenv("AUSOAK_NOLATE")) sk_late(k);
            took = sk_settle(k, 45.0);
            if (took > r.worst) r.worst = took;
            if (!k->why[0]) sk_refuse_probe(k);
            if (verbose)
                printf("  seed %u epoch %d: settled %.0f s, %d crafts, %d launches %d docks %d undocks %d stages %d faults %d reborn %d stale\n", seed, e,
                       took, relay_crafts(k->relay), k->nlaunch, k->ndock, k->nundock, k->nstage, k->nfault, k->nreborn, k->nstale);
        }
    }
    r.ok = !k->why[0];
    snprintf(r.why, sizeof r.why, "%s", k->why);
    r.hash = k->hash;
    r.ticks = k->tick;
    r.nlaunch = k->nlaunch; r.nstage = k->nstage; r.ndock = k->ndock; r.nundock = k->nundock; r.nreborn = k->nreborn;
    r.nstale = k->nstale; r.nfault = k->nfault; r.nbyes = k->nbyes; r.junk = k->junk; r.replayed = k->replayed; r.maxq = k->maxq;
    terrain_set_sites(prevSites);
    sk_free(k);
    return r;
}

TEST(ausoak_soak) {
    const char *spec = getenv("AUSOAK_SEEDS");
    unsigned first = 1, count = 20;
    int epochs = env_int("AUSOAK_EPOCHS", 2), verbose = env_int("AUSOAK_V", 0), fails = 0;
    unsigned i;
    long ticks = 0;
    clock_t t0 = clock();
    if (spec && *spec) {
        if (strchr(spec, ':')) { first = (unsigned)atoi(spec); count = (unsigned)atoi(strchr(spec, ':') + 1); }
        else count = (unsigned)atoi(spec);
    }
    for (i = 0; i < count; i++) {
        unsigned seed = first + i;
        SkResult r;
        if (count > 20 || verbose) { printf("  ausoak seed %u ...\n", seed); fflush(stdout); }
        r = run_seed(seed, epochs, verbose);
        ticks += r.ticks;
        if (!r.ok) {
            fails++;
            printf("  ausoak FAIL seed %u: %s\n    repro: AUSOAK_SEEDS=%u:1 AUSOAK_EPOCHS=%d TAG=-ausoak sh tools/test.sh ausoak_soak\n", seed, r.why, seed, epochs);
        } else if (verbose || count > 3)
            printf("  ausoak ok seed %u: %ld ticks, worst settle %.0f s, %d launches %d docks %d undocks %d stages, %d faults %d reborn %d stale sessions, %ld junk %ld replays %d byes, max queue %d\n",
                   seed, r.ticks, r.worst, r.nlaunch, r.ndock, r.nundock, r.nstage, r.nfault, r.nreborn, r.nstale, r.junk, r.replayed, r.nbyes, r.maxq);
        CHECK_MSG(r.ok, "seed %u: %s", seed, r.why);
    }
    if (count > 20 || verbose)
        printf("  ausoak: %u seeds, %ld ticks, %d failed, %.1f s\n", count, ticks, fails, (double)(clock() - t0) / CLOCKS_PER_SEC);
}

// The same seed twice makes the same datagrams: without that a failing seed could not be repeated.
TEST(ausoak_deterministic) {
    SkResult a = run_seed(7, 1, 0), b = run_seed(7, 1, 0);
    CHECK_MSG(a.ok && b.ok, "%s %s", a.why, b.why);
    CHECK_MSG(a.hash == b.hash && a.ticks == b.ticks, "seed 7 twice: %08x vs %08x", (unsigned)a.hash, (unsigned)b.hash);
}

// Seeds that once failed (with the epochs they failed at), kept so they stay fixed. 2: a ship handed over for a dock was docked again here
// while the OWN was on its way (parts twice). 15, 78: the soak's own ships crashed or were cleared as debris (ledger). 55: a stranger
// took a seat number the line had just freed (the check followed seat numbers). 192, 239, 241: a seat held by the hostile peer or a stranger never acks, so
// its full queue is no divergence. 329: a GONE from the new owner got to the giver before the OWN (the ship stayed here, twice). 362: a merge
// into a ship that was being handed over (the relay refused the whole group, the merged-in ship was lost).
TEST(ausoak_regress_seeds) {
    static const struct { unsigned seed; int epochs; } list[] = { { 2, 2 }, { 15, 2 }, { 55, 3 }, { 78, 3 }, { 192, 4 }, { 239, 4 }, { 241, 4 }, { 329, 4 }, { 362, 4 } };
    unsigned i;
    for (i = 0; i < sizeof list / sizeof list[0]; i++) {
        SkResult r = run_seed(list[i].seed, list[i].epochs, 0);
        CHECK_MSG(r.ok, "seed %u: %s (AUSOAK_SEEDS=%u:1 AUSOAK_EPOCHS=%d)", list[i].seed, r.why, list[i].seed, list[i].epochs);
    }
}
