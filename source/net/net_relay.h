// net_relay.h - the relay: clock, players, ownership, stored crafts. No physics, no sockets.
// The Linux server and the local-play host both run exactly this. Host-compilable.
#ifndef SKY_NET_RELAY_H
#define SKY_NET_RELAY_H

#include <stddef.h>
#include <stdint.h>
#include "net/net_proto.h"

typedef struct NetRelay NetRelay;        // heap object
// addr: the transport's own number for a peer (the server: ip:port packed; local play: node id).
typedef void (*RelaySend)(void *user, uint64_t addr, const void *data, size_t n);
typedef void (*RelayLog)(void *user, const char *line);

NetRelay *relay_new(const char *joinCode, uint32_t seed, RelaySend send, RelayLog log, void *user);
// rnd: where session tokens come from (the server: the system's random numbers). Without it they come
// from the seed, which is good enough only between two consoles in one room.
void relay_set_random(NetRelay *r, uint32_t (*rnd)(void *user), void *user);
void relay_free(NetRelay *r);
void relay_take(NetRelay *r, uint64_t addr, const void *data, size_t n, uint32_t nowMs);
void relay_step(NetRelay *r, uint32_t nowMs);     // call 20..60 times a second
int relay_players(const NetRelay *r);             // connected now
double relay_time(const NetRelay *r);             // world time
uint8_t relay_warp_now(const NetRelay *r);        // the one rule for warp (see docs/MULTIPLAYER.md)
int relay_crafts(const NetRelay *r);
// Save state as bytes (versioned + checksum). Write returns the size (call with NULL to ask), 0 = fail.
size_t relay_save(const NetRelay *r, void *buf, size_t cap);
int relay_load(NetRelay *r, const void *buf, size_t n);    // 0 ok, -1 refused (relay unchanged)

// The server saves when something other than the clock changed (or every minute while played).
int relay_dirty(const NetRelay *r);
void relay_clean(NetRelay *r);

#endif
