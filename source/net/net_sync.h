// net_sync.h - the client side of multiplayer: local World <-> messages. Host-compilable.
#ifndef SKY_NET_SYNC_H
#define SKY_NET_SYNC_H

#include <stddef.h>
#include <stdint.h>
#include "net/net_link.h"
#include "net/net_mark.h"
#include "sim/world.h"

typedef struct NetSync NetSync;
enum { NS_OFF = 0, NS_JOINING, NS_ON, NS_REFUSED, NS_LOST };
typedef struct {
    int state, refuse;            // NS_*, NET_REFUSE_*
    int refuseVer;                // NET_PROTO_VER of the relay that refused me
    int player, pad;              // my id (1..NET_PLAYERS), my launch pad (0..NET_PLAYERS - 1)
    uint32_t rttMs;
    uint8_t warpNow;              // warp level in force
    int warpHeldBy;               // player id holding the warp down, 0 = nobody
    struct { char name[NET_NAME_LEN]; uint8_t connected, scene, pad, want; } who[NET_PLAYERS + 1];   // want: warp level, 255 = not flying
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

// ---- four players, quick messages, races, HAND OVER ----
// The highest warp another flying player asks for, when it is above mine. 0 = none. *player: whose it is.
int netsync_warp_asked(const NetSync *s, int *player);
int netsync_say(NetSync *s, int what);                    // NET_SAY_*. 1 = sent, 0 = not now (rate limit, not joined)
int netsync_said(NetSync *s, int *from, int *what);       // next one from another player. 1 = got one
const NetRace *netsync_race(const NetSync *s);
int netsync_race_op(NetSync *s, int op, int kind);        // NET_RACE_OP_* but FINISH. 1 = sent
// HAND OVER: the other player whose parts are in the craft I fly (lowest id), 0 = nobody rides with me.
int netsync_passenger(const NetSync *s);
enum { NS_HAND_OK = 0, NS_HAND_WARP, NS_HAND_NOBODY, NS_HAND_WAIT };   // sent / warp is on or asked for / no passenger / try again
int netsync_hand_over(NetSync *s);
int netsync_hand_failed(NetSync *s);                      // 1 once: the hand over did not happen, I still steer

// ---- "look here" on the map (net_sync_mark.c) ----
// The mark for a tap at pos (system frame) at the world's time: on the craft in `slot` when slot >= 0.
void netsync_mark_at(const World *w, int slot, Vec2d pos, NetMark *m);
Vec2d netsync_mark_pos(const World *w, const NetMark *m); // where that mark is now (system frame)
int netsync_mark(NetSync *s, const NetMark *m);           // show it to the others. 1 = sent, 0 = not now
// Player's mark while it is shown (mine too), ageMs = how long ago it came. 0 = none.
int netsync_mark_get(const NetSync *s, int player, NetMark *out, uint32_t *ageMs);

#endif
