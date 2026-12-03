// net_sync.h - the client side of multiplayer: local World <-> messages. Host-compilable.
#ifndef SKY_NET_SYNC_H
#define SKY_NET_SYNC_H

#include <stddef.h>
#include <stdint.h>
#include "net/net_link.h"
#include "sim/world.h"

typedef struct NetSync NetSync;
enum { NS_OFF = 0, NS_JOINING, NS_ON, NS_REFUSED, NS_LOST };
typedef struct {
    int state, refuse;            // NS_*, NET_REFUSE_*
    int player, pad;              // my id (1..2), my launch pad (0..1)
    uint32_t rttMs;
    uint8_t warpNow;              // warp level in force
    int warpHeldBy;               // player id holding the warp down, 0 = nobody
    struct { char name[NET_NAME_LEN]; uint8_t connected, scene; } who[NET_PLAYERS + 1];
} NetStatus;

NetSync *netsync_new(const char *name, const char *code, uint32_t clientId);
void netsync_free(NetSync *s);
void netsync_attach(NetSync *s, World *w);    // the world to fill; NULL while in the menus (it keeps the last)
void netsync_take(NetSync *s, const void *data, size_t n, uint32_t nowMs);   // one datagram
void netsync_pre(NetSync *s, uint32_t nowMs);             // before the world steps: apply messages
double netsync_dt(NetSync *s, double dt);                 // the step length to use (clock correction)
void netsync_post(NetSync *s, uint32_t nowMs, NetSend send, void *user);   // after: send what changed
void netsync_scene(NetSync *s, uint8_t scene);            // NET_SCENE_*
void netsync_want_warp(NetSync *s, uint8_t level);
void netsync_leave(NetSync *s, NetSend send, void *user); // BYE
void netsync_status(const NetSync *s, NetStatus *out);
int netsync_request_undock(NetSync *s, uint32_t uid, uint16_t port);   // passenger asks the owner
int netsync_is_remote(const NetSync *s, const Craft *c);

// ---- added by N3 ----
void netsync_want_pad(NetSync *s, int pad);   // before joining: which launch pad I would like
int netsync_ready(const NetSync *s);          // 1 = joined and everything stored has arrived: launch from now
void netsync_stop_at(NetSync *s, double t);   // the game's own warp stop (manoeuvre node), 1e300 = none
int netsync_engines_locked(const NetSync *s); // 1 = rails warp is in force: no throttle, staging, undocking
int netsync_riding(const NetSync *s);         // slot of another player's craft my docked craft is part of, -1 = none
// Put a spawned craft (blueprint_spawn on my pad) into the running world and fly it. Returns its slot,
// -1 = not joined yet / my crafts are used up, -2 = another player's craft stands on the pad (mine there are recovered). Never world_init a world that is attached.
int netsync_launch(NetSync *s, const Craft *c);
int netsync_fly(NetSync *s, int idx);         // world_set_active that a reconnect remembers. 1 = done

#endif
