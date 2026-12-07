// net_relay_int.h - NetRelay internals shared by the net_relay*.c files.
//
// MEMORY (bounded, documented): NetRelay owns NET_PLAYERS + 1 NetLinks (about 92 KB each: one per
// player slot and one scratch link that only parses HELLO), up to RL_CRAFTS stored crafts of at most
// NET_MSG_MAX bytes each (heap, exact size, worst case 24 x 12 KB = 288 KB), RL_FLAGS flags and a
// RL_RATE_N entry rate table. Worst case in all: about 800 KB.
//
// Ownership rule: with at least one player connected every stored craft is owned by a connected
// player; crafts of a player who is away wait with that owner (frozen) only while nobody is there.
#ifndef SKY_NET_RELAY_INT_H
#define SKY_NET_RELAY_INT_H

#include "net/net_relay.h"
#include "net/net_link.h"
#include "net/net_buf.h"
#include "net/net_mark.h"

#define RL_CRAFTS 24            // WORLD_MAX_CRAFTS
#define RL_OWN_MAX 12           // crafts one player may write (WORLD_MAX_CRAFTS / 2; 8 / 6 of them new with 3 / 4 here)
#define RL_FLAGS 32
#define RL_FLAGS_EACH 8         // flags one seat may add while the relay runs
#define RL_LABEL 24
#define RL_RATE_N 32
#define RL_LOCK_N 16            // addresses remembered for wrong join codes
#define RL_LOCK_BAD 5           // wrong codes from one address ...
#define RL_LOCK_WINDOW_MS 60000 // ... within this long: locked out
#define RL_LOCK_BASE_MS 30000   // first lockout; each later one is twice as long
#define RL_LOCK_MAX_MS 3600000
#define RL_LOCK_FORGET_MS 3600000   // quiet this long after a lockout ended: the strikes are forgotten
#define RL_STOP_PAST_S 10.0     // a warp stopAt more than this far in the past counts as "none"
#define RL_WARP_COUNT 11        // length of world_warp_levels (sim/world.c); a test compares them
#define RL_STALE_MS 2500        // a HELLO from a connected, active address is a late duplicate
#define RL_CLOCK_MS 100
#define RL_FLUSH_MAX 8          // datagrams per player per step
#define RL_IDLE_MS 60000        // silence allowed outside flight (the keyboard stops a console for a while)
// Silence allowed in flight before the seat is dropped and the crafts handed over. NOT NET_TIMEOUT_MS (10 s, what
// a console waits before it rejoins by itself): a console whose datagrams to the relay stopped for 10 s but that
// still hears the relay never notices, and once the relay has dropped it the relay ignores its session token and
// sends nothing, so it only rejoins after 10 more seconds of silence: 10-20 s "gone" from the other screen (0.3.0/1).
// Longer than the console's own 10 s, so a console that does notice rejoins (same seat, no hand-over) first.
#define RL_LIVE_MS 30000
#define RL_THIRD_MAX 24         // fragments queued for a player (36 fit) beyond which a HIT / DOCK / UNDOCK from ANOTHER player is dropped: the last 12 are for state
#define RL_BURST_ROOM 12        // the burst waits while more than this is unacked: live messages need room
#define RL_GONE_N 32
#define RL_DEAD_N 64            // uids remembered as gone: a late CRAFT must not bring one back
#define RL_RACE_LOST_MS 60000   // a racer whose console is gone this long is out of the race
#define RL_PLAYERS_BYTES (1 + NET_PLAYERS * (5 + NET_NAME_LEN))

// Per-slot, per-class rate limits for the messages that have no bucket of their own (SAY, MARK, KEEP, RACE and
// SITE_* have). Token bucket: RL_x_PER_S tokens a second, at most RL_x_BURST saved up. Over the limit = dropped,
// no answer. Each limit is 4x the most an honest console sends (source/net/net_sync*.c, source/game/netplay*.c):
//  HIT    <= 8 a frame (WORLD_NET_HITS), one crash per pair per NET_SAME_S: honest 4 a second, burst 8 -> 16/s, burst 16
//  DOCK   REQ/OK share one bucket: one pair per NS_DOCK_MS and its OK, a change of pair resends at once: honest 3/s -> 12/s, burst 6
//  UNDOCK one per tap (ASK_AGAIN rest) or per port picked: honest 2/s -> 8/s, burst 4
//  OWN    a hand over is retried after NS_GIVE_MS (5 s) for each of <= 12 crafts: honest 2.4/s -> 10/s, burst 6 (a dropped one is asked again)
//  WARP   on change only (a button press, or the stop time every WARP_TX_MS while warping): honest 6/s -> 24/s, burst 8
//  EVENT  at most 2 a frame at 60 fps = 120/s, but a crash showers ~30/s: honest 30/s -> 120/s, burst 48 (cosmetic, unreliable)
//  PING   4/s in the first 3 s, then 1/s, plus one before a blocking load: honest 5/s -> 20/s, burst 8
#define RL_HIT_PER_S 16
#define RL_HIT_BURST 16
#define RL_DOCK_PER_S 12
#define RL_DOCK_BURST 6
#define RL_UNDOCK_PER_S 8
#define RL_UNDOCK_BURST 4
#define RL_OWN_PER_S 10
#define RL_OWN_BURST 6
#define RL_WARP_PER_S 24
#define RL_WARP_BURST 8
#define RL_EVENT_PER_S 120
#define RL_EVENT_BURST 48
#define RL_PING_PER_S 20
#define RL_PING_BURST 8
enum { RLC_HIT, RLC_DOCK, RLC_UNDOCK, RLC_OWN, RLC_WARP, RLC_EVENT, RLC_PING, RLC_N };

typedef struct { uint32_t milli, last; } RlBucket;
// ghost: 1..RL_GHOSTS = the ship belongs to that displaced identity (a stranger took his seat while he was away); 0 = nobody
// (not saved: a restarted relay forgets who was displaced, the ship then stays with whoever holds it)
typedef struct { uint32_t uid; uint8_t owner, first, ghost; uint16_t len; uint8_t *data; } RlCraft;
#define RL_GHOSTS 8              // displaced players the relay remembers (the oldest is forgotten first)
typedef struct { char name[NET_NAME_LEN]; uint32_t clientId; uint8_t used; } RlGhost;
typedef struct { uint8_t used, body; double ang; char label[RL_LABEL]; } RlFlag;

typedef struct {
    char name[NET_NAME_LEN];
    uint32_t clientId, token, lastRx, clockAt, burstPos;
    uint64_t addr;
    uint32_t rxMilli, rxLast;               // own rate bucket: nobody else can empty it
    uint32_t lateCraft, lateOwn, lateFlag;  // bit per craft / flag: did not fit in the queue, sent again
    uint32_t goneQ[RL_GONE_N];              // GONE that did not fit
    uint8_t goneWhy[RL_GONE_N], ngone, latePlayers, flags, lateRace;
    uint32_t sayMilli, sayLast, raceMilli, raceLast;   // rate buckets of SAY and RACE
    uint32_t markMilli, markLast;                      // ... and of MARK
    uint32_t keepMilli, keepLast;                      // ... and of KEEP
    uint32_t siteMilli, siteLast;                      // ... and of SITE_CLAIM / SITE_RELEASE
    RlBucket cls[RLC_N];                    // HIT, DOCK_REQ/OK, UNDOCK, OWN, WARP, EVENT, PING (RLC_*)
    uint8_t lateSites;                      // the site table did not fit: sent again as it is then
    uint8_t markOn, mark[NET_MARK_BYTES];   // his mark, shown until he clears it or leaves (not saved)
    uint8_t lateMark;                       // bit p - 1: player p's mark (or that it is gone) did not fit, sent again
    uint32_t lostAt;                        // when his console went away in a race
    uint8_t used, connected, established, scene, pad, want, can, burstOn;
    double stopAt;
    NetLink *link;
} RlSlot;

typedef struct { uint64_t addr; uint32_t milli, last; uint8_t used; } RlRate;
// Wrong join codes per address (net_relay_rate.c): RL_LOCK_BAD within RL_LOCK_WINDOW_MS, and that address is
// ignored for RL_LOCK_BASE_MS, doubling each time it comes back (strikes), at most RL_LOCK_MAX_MS.
typedef struct { uint64_t addr; uint32_t windowAt, until, last; uint8_t used, locked, bad, strikes; } RlLock;

struct NetRelay {
    char code[NET_CODE_LEN];
    uint32_t seed, counter, lastStep, now, unknownMilli, unknownLast, refuseLogAt, logMilli, logLast, logDropped;
    RelaySend send;
    RelayLog log;
    uint32_t (*rnd)(void *user);
    void *rndUser;
    void *user;
    RlSlot slot[NET_PLAYERS + 1];          // index = player id, [0] unused
    RlCraft craft[RL_CRAFTS];              // used when data != NULL; indexes never shift
    RlFlag flag[RL_FLAGS];
    int nflag, started, dirty;
    uint32_t dead[RL_DEAD_N], ndead;       // the newest gone uids, 0 = free
    RlGhost ghost[RL_GHOSTS];              // players whose seat a stranger took (net_relay_join.c); not saved
    uint8_t ghostNext;
    double time;
    NetLink *scratch;
    RlRate rate[RL_RATE_N];
    RlLock lock[RL_LOCK_N];
    NetRace race;                          // not saved
    uint8_t berth[NET_BERTHS];             // who holds each launch berth (player id, 0 = free); not saved: nobody is here after a restart
};

// net_relay.c
void rl_log(NetRelay *r, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void rl_flush(NetRelay *r, RlSlot *s, uint32_t now);
int rl_put(NetRelay *r, int player, uint8_t type, const void *d, size_t n, int reliable);   // only if established
// net_relay_join.c
void rl_hello(NetRelay *r, uint64_t addr, const uint8_t *d, size_t n, uint32_t now);
void rl_disconnect(NetRelay *r, int player, const char *why, uint32_t now);
int rl_players_bytes(const NetRelay *r, uint8_t *b, size_t cap);
void rl_players_msg(NetRelay *r);                  // PLAYERS to every established player
void rl_pump_burst(NetRelay *r, RlSlot *s);        // the joiner's PLAYERS / crafts / flags, as the queue has room
void rl_refuse(NetRelay *r, uint64_t addr, uint8_t why, uint32_t now);
// net_relay_msg.c
void rl_dispatch(NetRelay *r, int from, uint8_t type, const uint8_t *d, size_t n, uint32_t now);
RlCraft *rl_find_craft(NetRelay *r, uint32_t uid);
void rl_give(NetRelay *r, RlCraft *c, int newOwner);   // relay-side hand over: sets first
int rl_owned(const NetRelay *r, int player);
void rl_own_msg(NetRelay *r, uint32_t uid, int owner);   // OWN to every established player
// net_relay_late.c: state that did not fit in a player's queue is sent again as soon as there is room
void rl_late_reset(RlSlot *s);
void rl_put_craft(NetRelay *r, int player, RlCraft *c);
void rl_put_own(NetRelay *r, int player, RlCraft *c);
void rl_put_gone(NetRelay *r, int player, uint32_t uid, uint8_t why);
void rl_put_flag(NetRelay *r, int player, RlFlag *f);
void rl_pump_late(NetRelay *r, int player, uint32_t now);
int rl_flag_bytes(const RlFlag *f, uint8_t *b, size_t cap);
// net_relay_check.c: may this player send this? 1 = yes
int rl_hit_ok(NetRelay *r, int from, const uint8_t *d, size_t n);
int rl_dock_ok(NetRelay *r, int from, uint8_t type, const uint8_t *d, size_t n);
int rl_owner_of(NetRelay *r, uint32_t uid);          // 0 = not stored
// net_relay_warp.c
double rl_warp_mult(int level);
void rl_clock_advance(NetRelay *r, uint32_t now);
int rl_clock_bytes(const NetRelay *r, uint32_t now, uint8_t *b, size_t cap);
// net_relay_mark.c
void rl_on_mark(NetRelay *r, int from, const uint8_t *d, size_t n, uint32_t now);
void rl_on_markclr(NetRelay *r, int from, size_t n);
void rl_mark_gone(NetRelay *r, int player);          // he left: his mark goes on every screen
int rl_put_mark(NetRelay *r, int player, int whose); // whose mark as it is now (MARK or MARKCLR) to player. 0 = queued
void rl_marks_to(NetRelay *r, int player);           // every mark there is, to one who just got everything else
void rl_on_keep(NetRelay *r, int from, const uint8_t *d, size_t n, uint32_t now);
// net_relay_site.c: launch sites, one player per berth
void rl_on_site_claim(NetRelay *r, int from, const uint8_t *d, size_t n, uint32_t now);
void rl_on_site_release(NetRelay *r, int from, size_t n, uint32_t now);
void rl_site_enter(NetRelay *r, int player);         // a player joined: the site his pad number says, or any free one
void rl_site_leave(NetRelay *r, int player);         // he left or timed out: his berth is free
int rl_put_sites(NetRelay *r, int player);           // the table as it is now. 0 = queued
int rl_site_of(const NetRelay *r, int player, int *slot);   // the site (1..NET_SITES) a player holds, 0 = none
// net_relay_race.c
void rl_on_say(NetRelay *r, int from, const uint8_t *d, size_t n, uint32_t now);
void rl_on_saytext(NetRelay *r, int from, const uint8_t *d, size_t n, uint32_t now);
void rl_on_race(NetRelay *r, int from, const uint8_t *d, size_t n, uint32_t now);
void rl_race_gone(NetRelay *r, int player, int bye, uint32_t now);   // his console went (bye: he left for good)
void rl_race_step(NetRelay *r, uint32_t now);
int rl_put_race(NetRelay *r, int player);            // the race to one player. 0 = queued
// net_relay_rate.c
int rl_bucket(uint32_t *milli, uint32_t *last, uint32_t now, uint32_t perSec, uint32_t cap);
int rl_allow(NetRelay *r, uint64_t addr, uint32_t now);       // an address with no session
int rl_allow_slot(RlSlot *s, uint32_t now);                   // a player
int rl_allow_class(RlSlot *s, int cls, uint32_t now);         // may this player send one more of RLC_* class cls? 1 = yes
void rl_class_reset(RlSlot *s, uint32_t now);                 // all class buckets full (a new session)
uint32_t rl_new_token(NetRelay *r, uint32_t now);
// net_relay_rate.c
int rl_lock_check(NetRelay *r, uint64_t addr, uint32_t now);  // 1 = this address is locked out: ignore it
void rl_lock_bad(NetRelay *r, uint64_t addr, uint32_t now);   // it sent a wrong join code
void rl_lock_good(NetRelay *r, uint64_t addr);                // it sent the right one
// net_relay_save.c
uint32_t relay_crc32(const void *p, size_t n);

#endif
