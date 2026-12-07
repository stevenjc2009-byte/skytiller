// test_net_soak_ausoak.h - the multiplayer soak: a relay, three honest consoles (World + NetSync) and one hostile
// raw seat over a made-up lossy link, random actions for tens of thousands of ticks, invariants every N ticks.
// Everything is in-process and seeded; the same seed gives the same run (sk_hash says so).
#ifndef SKY_TEST_NET_SOAK_AUSOAK_H
#define SKY_TEST_NET_SOAK_AUSOAK_H

#include "net/net_relay.h"
#include "net/net_relay_int.h"
#include "net/net_sync.h"
#include "net/net_link.h"
#include "sim/world.h"

#define SK_N 3                  // honest consoles, player ids 1..3
#define SK_H 3                  // node index of the hostile seat (player id 4)
#define SK_RELAY 9
#define SK_FRAME_MS (1000.0 / 60.0)
#define SK_LOST 24              // lost datagrams kept for a late arrival
#define SK_QMAX 4000            // packets under way at once: more than this is a runaway
#define SK_SAYS 8192            // typed messages one run may number

typedef struct { double at; int from, to, n, gen; unsigned char b[NET_MTU + 80]; } SkPkt;   // gen: the sender's address generation

typedef struct Sk {
    NetRelay *relay;
    NetSync *s[SK_N];
    World *w[SK_N];
    NetLink *hl;                    // the hostile seat's link
    int hOn, hMode, hLeft;          // joined / 0 quiet 1 garbage 2 flood / he said BYE and waits before coming back
    uint32_t hLast;                 // last time it sent a HELLO
    uint32_t tok[SK_N];             // each console's session token as last seen (a new one = a rejoin)
    unsigned char probe[4][NET_MTU + 80];   // what the relay answered a stranger
    int probeLen[4], nprobe;
    double ms;
    uint32_t t0;
    unsigned rng, seed;
    long tick;
    // network
    int loss[SK_N + 1], dup[SK_N + 1], lat[SK_N + 1], jit[SK_N + 1];    // percent / percent / ms / ms, both ways
    int frozen[SK_N], cut[SK_N], bump[SK_N + 1];
    long until[SK_N];               // tick at which console c's fault ends, 0 = none
    int reborn[SK_N], chaos, nfault;
    SkPkt *q;
    int nq, capq, maxq;
    unsigned char old[SK_N + 1][NET_MTU + 80];                          // newest datagram from the relay to each node
    int oldLen[SK_N + 1];
    struct { int from, to, gen, n; unsigned char b[NET_MTU + 80]; } lost[SK_LOST];   // datagrams the line ate: a straggler that turns up late
    int nlost;
    uint32_t hash;
    long sent, replayed, junk;
    // what the harness made, for the ledger
    int calm;                       // 1 = no staging this run: parts and fuel must balance exactly (until a ship blows up: nboom)
    int nboom;                      // honest ships that exploded, burnt up or shattered in the sim: what they lost is no network loss
    int ledParts;
    double ledFuel, ledMass;
    int nlaunch, nstage, ndock, nundock, nrace, nsay, nreborn, nbyes, nstale;
    // team messages: sender of each text number, how many times each console got it
    unsigned char sayFrom[SK_SAYS];
    unsigned char sayGot[SK_N][SK_SAYS];
    int sayNext;
    // checks
    int badWorld;
    char why[200];                  // first failure, "" = none
} Sk;

// test_net_soak_net_ausoak.c
Sk *sk_new(unsigned seed);
void sk_free(Sk *k);
unsigned sk_rand(Sk *k);
unsigned sk_below(Sk *k, unsigned n);
uint32_t sk_now(const Sk *k);
void sk_tick(Sk *k);
void sk_run(Sk *k, double sec);
void sk_fail(Sk *k, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void sk_net_chaos(Sk *k);               // fresh random loss / dup / latency / jitter per link
void sk_net_heal(Sk *k);                // no loss, no dup, 30 ms + up to 10 ms
void sk_reborn(Sk *k, int c);           // console c starts again from nothing at a new address
void sk_late(Sk *k);                    // every datagram the line ate in the last while arrives now, long after its time
void sk_replay(Sk *k, int node);        // the newest old datagram from the relay arrives again
void sk_hostile_mode(Sk *k, int mode);
void sk_stale_session(Sk *k, int c, uint32_t oldToken);   // a dead session's datagrams to relay and console c
int sk_refuse_probe(Sk *k);             // wrong protocol version from a new address: 1 = refused and no seat taken
int sk_honest_seat(const Sk *k, int p);  // 1 = the seat belongs to one of the honest consoles
int sk_pending(const Sk *k);            // reliable messages not acked, over every link

// test_net_soak_act_ausoak.c
void sk_act(Sk *k);                     // one random action by one random honest console, or (in chaos) a fault; ends faults that are due
void sk_poll(Sk *k, int c);             // every tick: the team messages console c got
void sk_faults_clear(Sk *k);            // heal: every line and console is back (a console that was to restart does)
int sk_ready(Sk *k, int c);
double sk_fuel_of(const Craft *cr);     // kg of propellant / mono / ore in a craft (not the pod's electric charge)
void sk_mine_parts(const Sk *k, int c, int *parts, double *fuel, double *mass);

// test_net_soak_chk_ausoak.c
void sk_check_light(Sk *k);             // every two seconds, whatever is going on
const char *sk_diverged(Sk *k);         // NULL = every console shows what the relay has, the ledger balances, nothing waits for an ack
double sk_settle(Sk *k, double maxSec); // run (two seconds at a time) until sk_diverged is NULL. Seconds it took, -1 = it did not (sk_fail says why)

#endif
