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
    int site, slot, berth;        // my launch site 1..NET_SITES (0 = none) and its slot; berth 0..NET_BERTHS - 1 for blueprint_spawn, -1 = none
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
// Is craft o standing on the pad of a fresh craft c? The one pad rule: the game asks it, and netsync_launch asks it again.
int netsync_pad_near(const World *w, const Craft *o, const Craft *c);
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

// ---- NET_PROTO_VER 4 ----
// My mark is gone (the map's mark button again): the others stop showing it. 1 = sent, 0 = none shown / not now.
// A mark stays until this, or until its player leaves the game.
int netsync_mark_clear(NetSync *s);
// A typed team message: cleaned (ng_say_clean: capitals, one space, at most NET_SAYTEXT_LEN letters), sent to
// the others. Shares the quick messages' rest (2 s). 1 = sent, 0 = not now / nothing left after cleaning.
int netsync_say_text(NetSync *s, const char *text);
// Next typed message from another player, cleaned again on receipt. 1 = got one.
int netsync_said_text(NetSync *s, int *from, char out[NET_SAYTEXT_LEN + 1]);
// KEEP / not KEEP on any craft: mine is set here at once; another player's craft is asked of the console that
// owns it, and every console sees the change with that craft's next CRAFT. 1 = done / asked, 0 = no such craft.
// The ask is dropped if the craft changed hands on the way; press again.
int netsync_keep(NetSync *s, uint32_t uid, int on);
// The software keyboard (swkbd) stops the main loop: call this just before it opens. It sends one keepalive at
// once, so the relay's patience (RL_LIVE_MS 30 s in flight, RL_IDLE_MS 60 s in the lobby / builder) counts
// from the moment the keyboard opens. Keep the keyboard short in flight: past 30 s the relay drops the
// player and hands his crafts over. On the hosting 3DS of a local game the relay stops too.
void netsync_before_block(NetSync *s, uint32_t nowMs, NetSend send, void *user);
// Just after the keyboard closes, before the next netsync_pre: the silence was mine, not the line's, so the
// console's own NET_TIMEOUT_MS (10 s) starts again instead of counting the keyboard as a lost connection.
void netsync_after_block(NetSync *s, uint32_t nowMs);


// ---- launch sites (net_sync_site.c, sim/launchsite.h): one player per site, the joint pad (site 4) two ----
// The relay gives a joining player a site of his own (the one his pad number says, or another free one) and tells
// everybody who holds what; claim / release change it. The answer is the table, not the return value: call
// netsync_site() again after a moment. All of these are quiet (0 / none) until joined.
int netsync_site_claim(NetSync *s, int site);   // ask for site 1..NET_SITES. 1 = sent, 0 = not sent (not joined, no such site,
                                                // queue full, or asked less than NS_SITE_REST_MS ago)
int netsync_site_release(NetSync *s);           // give mine up (it is free for the others, I hold none). 1 = sent
int netsync_site(const NetSync *s, int *slot);  // my site 1..NET_SITES, 0 = none; *slot = my space on it (0 / 1), may be NULL
int netsync_site_berth(const NetSync *s);       // my berth 0..NET_BERTHS - 1 = the pad index for blueprint_spawn; -1 = none.
                                                // (an older relay sends no table: then it is the pad number from WELCOME)
// Who holds a space: the player id (1..NET_PLAYERS), 0 = free or no such space. slot 0..capacity - 1.
int netsync_site_holder(const NetSync *s, int site, int slot);
// His name for the list ("" when free). Valid until the next netsync_pre.
const char *netsync_site_holder_name(const NetSync *s, int site, int slot);
int netsync_site_free(const NetSync *s, int site);   // spaces still free on a site (0 = taken or no such site)
// A claim of mine was refused (somebody holds it): 1 once, with the site asked and the player who holds it
// (0 = no such site). Take it to show "TAKEN BY <name>".
int netsync_site_denied(NetSync *s, int *site, int *holder);

#endif
