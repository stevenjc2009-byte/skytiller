// net_sync_int.h - NetSync internals shared by the net_sync*.c files.
//
// One NsTrack per craft uid this console knows about: who owns it (as the relay says), what was sent.
// "Mine" in the World is Craft.remote == 0. The relay is the authority on ownership: a craft I hand
// over stays mine until the relay's own OWN message comes back.
#ifndef SKY_NET_SYNC_INT_H
#define SKY_NET_SYNC_INT_H

#include "net/net_sync.h"
#include "net/net_buf.h"
#include "net/net_craft.h"
#include "sim/world.h"

#define NS_TRACKS 64
#define NS_POSE_MS 95           // 10 a second in physics
#define NS_POSE_NEAR_MS 45      // 20 a second within NS_NEAR of another player's craft
#define NS_POSE_DEBRIS_MS 200
#define NS_POSE_SLOW_MS 1000    // parked / on rails
#define NS_NEAR 2000.0          // m
#define NS_FULL_MS 5000         // slow values (fuel, heat) of a craft in physics
#define NS_FULL_SLOW_MS 20000   // of a parked / railed one
#define NS_GIVE_MS 5000         // a hand over not confirmed by then did not happen (time with the line down does not count)
#define NS_CRAFT_T_MAX 1e11     // s a CRAFT's own time may differ from my world time (the wire allows 1e12): 3000 years, 11 days of everybody at 100000x
#define NS_QUIET_MS 2000        // silence from the relay that stops that clock
#define NS_DOCK_MS 2000         // a dock request is not repeated before this
#define NS_POSE_BYTES 96        // biggest POSE message
#define NS_EARLY 4              // crafts whose first POSEs are kept until their CRAFT comes
#define NS_EARLY_MS 3000        // such a POSE is too old after this
#define NS_POSES 10             // per frame (the link keeps 12 unreliable messages)
#define NS_SAID 6               // quick messages waiting to be shown
#define NS_SAY_MS 2000         // between two of mine
#define NS_RACE_BAD 48
#define NS_FINISH_MS 1000
#define NS_DGRAMS 6             // datagrams per frame
#define NS_SITE_REST_MS 300     // between two claims of mine (the relay takes one a second, four at once)

typedef struct {
    uint32_t uid, version;      // version of the newest CRAFT sent or seen
    uint32_t sig;               // shape signature of what was last sent
    uint32_t poseMs, fullMs;    // when last sent
    uint32_t seenVer;           // newest version that came from the relay
    uint8_t used, owner;
    uint8_t inRelay;            // sent at least once, or came from the relay
    uint8_t sure;               // the relay has it for certain (everything was acked since)
    uint8_t seen;               // came up while the relay sent what it has
    uint8_t dead;               // GONE is queued; the track stays until that is acked
    uint8_t giveTo;             // handing over to this player, waiting for the relay's OWN
    uint32_t giveMs;
    int np;                     // parts when last sent (cheap change test)
    Vec2d r0, v0;               // last frame, relative to the SOI body
    int soi0, have0;
    double t0;
    Vec2d accRaw;               // the same for the last frame alone
    Vec2d acc;                  // measured acceleration without gravity (world axes)
} NsTrack;

struct NetSync {
    char name[NET_NAME_LEN], code[NET_CODE_LEN];
    uint32_t clientId;
    NetLink *link;
    World *w;
    int state, refuse, player, pad, wantPad;
    uint32_t now, helloMs, pingMs, startMs;
    int syncing;                // the relay is sending what it has stored
    int keepOld;                // the relay lost what it had: keep mine
    int everOn, needSync;
    uint8_t scene, want, warpNow;
    // clock
    int haveClock, haveOff;
    double lastT;               // newest world time the relay ever told (kept over a lost connection)
    double clkTime;             // newest CLOCK: world time, at relay ms clkMs
    uint32_t clkMs;
    double offMs;               // relay ms - my ms for the fastest message seen, plus half the round trip
    double offRaw;              // same without the round trip
    uint32_t rttMin, rttN;
    // warp
    uint32_t warpMs;
    uint32_t clockRx;           // my ms when the newest CLOCK was taken (its list of who wants what is my check that WARP arrived)
    uint8_t sentWant, sentCan, sentScene, lockThrottle;
    double sentStop, gameStop, evStop;
    int warpSent;
    // who
    struct { char name[NET_NAME_LEN]; uint8_t connected, scene, pad, want; } who[NET_PLAYERS + 1];
    uint8_t heldBy, refuseVer;  // who the relay says holds the warp down; the number of a relay that refused me
    NsTrack tr[NS_TRACKS];
    uint32_t activeUid;         // what I flew last
    int evMark;
    uint32_t flagKnown;         // bit per World flag: the relay has it
    struct { uint32_t uid, ms; uint8_t n, b[NS_POSE_BYTES]; } early[NS_EARLY];   // newest POSE of a craft not known here yet
    uint32_t frame;
    // docking
    struct { int on; uint32_t a, b, ms; uint16_t pa, pb; } dock;   // merge b into a when b becomes mine
    uint32_t dockMs, dockA, dockB;
    uint32_t tagMs;
    uint32_t bad;               // messages refused
    // quick messages and races (net_sync_race.c)
    struct { uint8_t from, what; } said[NS_SAID];
    int nsaid;
    struct { uint8_t from; char text[NET_SAYTEXT_LEN + 1]; } saidText[NS_SAID];   // typed ones
    int nsaidText;
    uint32_t sayMs, finishMs;
    // "look here" (net_sync_mark.c): the newest mark of each player, mine too
    struct { NetMark m; uint32_t ms; uint8_t on; } mark[NET_PLAYERS + 1];
    uint32_t markMs;             // when I last sent one
    // launch sites (net_sync_site.c): who holds each berth (player id, 0 = free), as the relay says
    uint8_t site[NET_BERTHS];
    uint8_t siteSeen;           // 1 = the relay has sent a table (an older relay never does: then the seat's pad number is the berth)
    uint32_t siteMs;             // when I last asked for one
    struct { uint8_t on, site, holder; } siteDenied;   // the relay refused my claim, until the game asks
    NetRace race;
    double raceStart;
    int raceEarly, raceMarked;  // heard of before its start; the crafts that can not win are marked
    uint32_t raceBad[NS_RACE_BAD];      // uids that were already away from Earth's ground at the start
    int nraceBad;
    int share;                     // crafts I may have at the moment, without those kept for players who left
    uint32_t handUid;           // the ship of my HAND OVER, until the relay answers
    int giveFail;               // a HAND OVER was not confirmed: the player is told
    int holdTx;                 // tests: nothing of the world is sent
    uint8_t buf[NET_MSG_MAX], buf2[NET_MSG_MAX];
};

// net_sync.c
NsTrack *ns_track(NetSync *s, uint32_t uid, int make);
int ns_other(const NetSync *s);             // another connected player's id (the lowest), 0 = nobody
int ns_mine(const World *w, int i);         // slot i is a live craft of mine
// Version of a craft: a counter and, in the low three bits, the player who wrote it.
#define NS_VER_NEXT(v, player) ((((v) >> 3) + 1) << 3 | (uint32_t)(player))
// net_sync_clock.c
void ns_clock_reset(NetSync *s);
void ns_clock_seen(NetSync *s, uint32_t relayMs, double t, uint32_t sentMs);
void ns_on_clock(NetSync *s, const uint8_t *d, size_t n);
void ns_on_pong(NetSync *s, const uint8_t *d, size_t n);
int ns_relay_time(const NetSync *s, double *t);   // best guess of the relay's world time now
void ns_warp_tx(NetSync *s);
// net_sync_tx.c
void ns_measure(NetSync *s);                // acceleration of each craft of mine, every frame
void ns_tx(NetSync *s);
int ns_put_craft(NetSync *s, int slot, NsTrack *t);   // one CRAFT now. 0 = queued
// net_sync_rx.c
void ns_dispatch(NetSync *s, uint8_t type, const uint8_t *d, size_t n);   // any message of the relay
void ns_rx(NetSync *s, uint8_t type, const uint8_t *d, size_t n);
void ns_synced(NetSync *s);                 // the relay sent everything it has
int ns_apply_craft(NetSync *s, uint32_t uid, uint32_t ver, const uint8_t *d, size_t n, int owner, int force);
void ns_gain(NetSync *s, int slot);         // a remote craft became mine
// net_sync_dock.c
void ns_dock_tx(NetSync *s);
int ns_give(NetSync *s, uint32_t uid, int player);
void ns_on_dock(NetSync *s, uint8_t type, const uint8_t *d, size_t n);
void ns_dock_gained(NetSync *s, uint32_t uid);
// net_sync_mark.c
void ns_mark_rx(NetSync *s, const uint8_t *d, size_t n);
void ns_markclr_rx(NetSync *s, const uint8_t *d, size_t n);
// net_sync_site.c
void ns_sites_rx(NetSync *s, const uint8_t *d, size_t n);
void ns_site_denied_rx(NetSync *s, const uint8_t *d, size_t n);
void ns_keep_rx(NetSync *s, const uint8_t *d, size_t n);   // only with a world
// net_sync_race.c
void ns_say_rx(NetSync *s, const uint8_t *d, size_t n);
void ns_saytext_rx(NetSync *s, const uint8_t *d, size_t n);
void ns_race_rx(NetSync *s, const uint8_t *d, size_t n);
void ns_race_tx(NetSync *s);                // every frame with a world: has my craft reached the goal?
// net_sync_hit.c
void ns_hit_tx(NetSync *s);
void ns_hit_rx(NetSync *s, const uint8_t *d, size_t n);
void ns_event_tx(NetSync *s);
void ns_event_rx(NetSync *s, const uint8_t *d, size_t n);
void ns_flag_tx(NetSync *s);
void ns_flag_rx(NetSync *s, const uint8_t *d, size_t n);

#endif
