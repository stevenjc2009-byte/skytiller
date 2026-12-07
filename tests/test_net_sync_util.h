// test_net_sync_util.h - two to four consoles (World + NetSync) and a relay over a made-up network.
#ifndef SKY_TEST_NET_SYNC_UTIL_H
#define SKY_TEST_NET_SYNC_UTIL_H

#include "net/net_relay.h"
#include "net/net_relay_int.h"
#include "net/net_sync.h"
#include "sim/world.h"

#define NT_HIST 1024
#define NT_MAX 4
typedef struct { double t; Vec2d r; double rot; int soi; } NtPoint;
typedef struct NtSim NtSim;
typedef void (*NtInput)(NtSim *n, int k);      // before console k steps its world

struct NtSim {
    NetRelay *relay;
    int nk;                    // consoles
    NetSync *s[NT_MAX];
    World *w[NT_MAX];
    int cut[NT_MAX];                // 1 = no datagram gets through for console k
    int cutUp[NT_MAX];              // 1 = console k can hear the relay but nothing it sends gets through
    int frozen[NT_MAX];             // 1 = console k does not run at all
    int bump[NT_MAX];               // console k's source address (a new socket / NAT port): every +1 is a new one, the old gets nothing
    double ms;                 // real time
    int latMin, jitter, loss;  // ms one way, ms, percent
    unsigned rng;
    long bytes[NT_MAX][2], dgrams[NT_MAX][2];   // [console][0 up, 1 down]
    NtInput input;
    double user[8];
    int badWorld;              // frames in which world_check failed
    const char *badWhy;
    struct NtPkt *q;
    int nq, capq;
    uint32_t t0;
    int spoil;                 // percent of datagrams to the consoles with 1-4 bytes changed
    long spoiled;
    unsigned char old[1400];   // the newest datagram sent to console 1 ...
    int oldLen, oldOn;         // ... kept while oldOn is 0; 1 = it arrives again right after every other one
};

#define NT_DROP_S (RL_LIVE_MS / 1000.0)   // seconds of silence in flight before the relay drops a console and hands its crafts over
#define NT_SEEDS 6      // the bad-line tests run over this many seeds
NtSim *nt_new(int latMin, int jitter, int lossPercent, unsigned seed);
NtSim *nt_newk(int consoles, int latMin, int jitter, int lossPercent, unsigned seed);
void nt_free(NtSim *n);
unsigned nt_rand(NtSim *n);
void nt_frame(NtSim *n);
void nt_run(NtSim *n, double sec);
// Run until all are joined and synced. Returns 1.
int nt_join(NtSim *n);
void nt_restart(NtSim *n, const void *save, size_t len);   // the relay dies and starts again on that save (len 0: on nothing)
// Run until cond(n) or `sec` passed. Returns cond.
int nt_until(NtSim *n, double sec, int (*cond)(NtSim *n));
uint32_t nt_now(const NtSim *n);

// Put bp into console k's world, in orbit of `body` at polar angle ang, altitude alt (circular), as its flown craft.
int nt_orbit(NtSim *n, int k, const Craft *bp, int body, double ang, double alt);
// On the ground of Earth at polar angle ang.
int nt_ground(NtSim *n, int k, const Craft *bp, double ang);
int nt_parts(const World *w, int remote);      // parts of crafts; remote 0 mine, 1 theirs, 2 all
int nt_count(const World *w, int remote);      // the same for crafts
int nt_debris_parts(const World *w);
// Every craft: exactly one console owns it and both show the same list. NULL = fine, else what is wrong.
const char *nt_agree(NtSim *n);
// Wait (up to 40 s) until the relay and both consoles know all these crafts and that both fly. 1 = they do.
int nt_know(NtSim *n, int crafts);
// Position of craft uid relative to its body in world k.
int nt_rel(const World *w, int uid, Vec2d *r, double *rot);

// Owner's path, to compare a copy with where the owner really was at the copy's world time.
typedef struct { NtPoint p[NT_HIST]; int n; } NtPath;
void nt_note(NtPath *h, const World *w, int uid);
int nt_at(const NtPath *h, double t, Vec2d *r, double *rot);

#endif
