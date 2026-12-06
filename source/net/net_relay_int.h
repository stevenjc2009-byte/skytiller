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

#define RL_CRAFTS 24            // WORLD_MAX_CRAFTS
#define RL_OWN_MAX 12           // crafts one player may write (WORLD_MAX_CRAFTS / 2; 8 / 6 of them new with 3 / 4 here)
#define RL_FLAGS 32
#define RL_FLAGS_EACH 8         // flags one seat may add while the relay runs
#define RL_LABEL 24
#define RL_RATE_N 32
#define RL_WARP_COUNT 11        // length of world_warp_levels (sim/world.c); a test compares them
#define RL_STALE_MS 2500        // a HELLO from a connected, active address is a late duplicate
#define RL_CLOCK_MS 100
#define RL_FLUSH_MAX 8          // datagrams per player per step
#define RL_IDLE_MS 60000        // silence allowed outside flight (the keyboard stops a console for a while)
#define RL_BURST_ROOM 12        // the burst waits while more than this is unacked: live messages need room
#define RL_GONE_N 32
#define RL_DEAD_N 64            // uids remembered as gone: a late CRAFT must not bring one back
#define RL_RACE_LOST_MS 60000   // a racer whose console is gone this long is out of the race
#define RL_PLAYERS_BYTES (1 + NET_PLAYERS * (5 + NET_NAME_LEN))

typedef struct { uint32_t uid; uint8_t owner, first; uint16_t len; uint8_t *data; } RlCraft;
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
    uint32_t lostAt;                        // when his console went away in a race
    uint8_t used, connected, established, scene, pad, want, can, burstOn;
    double stopAt;
    NetLink *link;
} RlSlot;

typedef struct { uint64_t addr; uint32_t milli, last; uint8_t used; } RlRate;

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
    double time;
    NetLink *scratch;
    RlRate rate[RL_RATE_N];
    NetRace race;                          // not saved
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
// net_relay_race.c
void rl_on_say(NetRelay *r, int from, const uint8_t *d, size_t n, uint32_t now);
void rl_on_race(NetRelay *r, int from, const uint8_t *d, size_t n, uint32_t now);
void rl_race_gone(NetRelay *r, int player, int bye, uint32_t now);   // his console went (bye: he left for good)
void rl_race_step(NetRelay *r, uint32_t now);
int rl_put_race(NetRelay *r, int player);            // the race to one player. 0 = queued
// net_relay_rate.c
int rl_bucket(uint32_t *milli, uint32_t *last, uint32_t now, uint32_t perSec, uint32_t cap);
int rl_allow(NetRelay *r, uint64_t addr, uint32_t now);       // an address with no session
int rl_allow_slot(RlSlot *s, uint32_t now);                   // a player
uint32_t rl_new_token(NetRelay *r, uint32_t now);
// net_relay_save.c
uint32_t relay_crc32(const void *p, size_t n);

#endif
