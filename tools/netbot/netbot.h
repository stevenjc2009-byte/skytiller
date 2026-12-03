// netbot.h - netbot: the game's own simulation (source/core, sim, net) run headless as one player
// over a real UDP socket. See README.md.
#ifndef NB_NETBOT_H
#define NB_NETBOT_H

#include <stdio.h>
#include <stdint.h>
#include "net/net_sync.h"
#include "sim/autopilot.h"
#include "sim/world.h"

#define NB_MAX_LINES 600
#define NB_DT (1.0 / 60.0)

typedef struct Bot {
    World *w;
    NetSync *ns;
    char pname[NET_NAME_LEN], code[NET_CODE_LEN];
    uint32_t cid, t0;
    int wantPad;
    FILE *log;
    uint32_t now;
    uint32_t frame;
    int quit, exitCode, exitOnRefuse;
    // script
    char *line[NB_MAX_LINES];
    int nline, pc;
    int wait;                       // NB_W_*
    double waitUntil;               // real seconds (frames / 60) or world time
    char waitName[16];
    double waitStart;
    // flight
    Autopilot ap;
    int apOn;
    char apStatus[48];
    int ascent;                     // phase 1..4 of the ascent controller, 0 = off
    double ascPe;
    int holdOn;                     // heading controller
    double holdAng;
    int pitchOn;
    double pitchDeg;
    // log
    int logHz;
    double logNext;
    uint32_t logRealMs, nsLogMs;
    char lastBad[64];
    // hostile traffic (tests of the real programs)
    unsigned rng;
    int mutOut, mutIn;              // per mille of datagrams altered / cut
    int junkPerSec;
    uint32_t junkMs;
    // counters
    long sent, got, sentBytes, gotBytes;
    int leftNet;                    // after "leave": no datagrams
    int leave, rejoin;              // requests from the script, done by the main loop
    int bad, lastState;             // world_check failures, last net state logged
    int verbose;
} Bot;

enum { NB_W_NONE = 0, NB_W_TIME, NB_W_JOIN, NB_W_CRAFT, NB_W_GONE, NB_W_ASCENT, NB_W_DOCK, NB_W_WORLD, NB_W_FOREVER, NB_W_NAMEGONE };

// netbot.c
void nb_say(Bot *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));   // one log line "L t text"
double nb_wall(const Bot *b);         // real seconds since start (frames / 60)
int nb_send_raw(Bot *b, const void *d, size_t n);
// nb_script.c
int nb_script_load(Bot *b, const char *path);
void nb_script_step(Bot *b);          // before world_step
// nb_craft.c
int nb_blueprint(const char *name, Craft *bp);          // 0 ok, -1 unknown
void nb_place(World *w, int ci, int body, double ang, double alt, int aboveTerrain, double vr, double vt);
void nb_steer(Craft *c, double target);
int nb_find_name(const World *w, const char *name, int remoteOk);   // slot, -1 none
int nb_spawn(Bot *b, const char *bp, const char *name);   // launch on my pad, 0 ok
// nb_fly.c
void nb_fly_step(Bot *b);             // ascent / heading / pitch / autopilot, before world_step
void nb_ascend_start(Bot *b, double pe);
int nb_ascend_done(const Bot *b);
// nb_log.c
void nb_log_state(Bot *b);            // all crafts, one line
void nb_log_events(Bot *b);           // world events of this step
void nb_log_status(Bot *b);
// nb_fuzz.c
size_t nb_mutate(Bot *b, uint8_t *d, size_t n, size_t cap);   // alter / cut a datagram; returns new length (0 = drop)
void nb_junk(Bot *b);                 // send random datagrams

#endif
