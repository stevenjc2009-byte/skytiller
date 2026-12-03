// netplay.h - multiplayer inside the game: the shared world put in place of the single player flight
// and back, its step in every scene, warp wishes, what is not allowed, the notices.
// Every function does nothing (or exactly what single player does) while g_game.online is 0.
#ifndef SKY_NETPLAY_H
#define SKY_NETPLAY_H

#include "game.h"
#include "netplay_logic.h"

// ---- session ----
void netplay_frame(void);      // main.c, once per frame after netgame_frame: start / end of a session seen here
// The session may have ended: single player back now, before the next scene looks at it.
// 1 = from flight_leave (done tidying up), 0 = any other scene about to change (nothing in flight).
void netplay_settle(int fromFlight);
void netplay_leave(void);      // LEAVE SESSION: end it and go to the menu

// ---- the world's step ----
double netplay_begin(World *w, float dt);   // before the controls; the dt to step with (dt itself alone)
void netplay_end(World *w);                 // after the events were read, before nevents = 0
void netplay_after_update(float dt);        // main.c after scene_update: steps the world when the scene did not
void netplay_idle(float dt);                // main.c: one step while the quit question is up

// ---- warp ----
void netplay_set_warp(World *w, int level); // the only way flight code sets warp
int netplay_warp_base(const World *w);      // level the + / - buttons count from
void netplay_ap_warp(World *w);             // after the autopilot flew a step: its level becomes a wish
int netplay_warp_waiting(void);             // 1 = more warp was asked for than is in force

// ---- crafts ----
int netplay_launch(char *msg, int n);       // game_launch in a session: onto my pad. 0 = flying
int netplay_pad(char *msg, int n);          // NPL_PAD_*: is my pad free for the design? msg = words when not
int netplay_fly(World *w, int idx);         // world_set_active, own crafts only. 1 = done
int netplay_take_own(void);                 // flight_enter: something of mine to fly again. 1 = yes
int netplay_riding(void);                   // slot of the other player's craft I am docked on board of, -1 = none
int netplay_hold(World *w, Craft *c, float before);   // after the keys: engines stay off while rails warp is in force (1)
int netplay_not_mine(const World *w, const WorldEvent *e);   // 1 = an event of another player's craft
int netplay_no_crash(World *w);             // 1 = nothing of mine flies, but it is no crash
int netplay_locked(void);                   // 1 = rails warp in force: no engines, staging, undocking (says so)

// ---- words ----
int netplay_refuse(void);                   // 1 = online: "NOT IN MULTIPLAYER" was shown (in flight)
void netplay_notices(void);                 // flight, once per step: lost / back, boarding refused, no room
const char *netplay_other(void);            // the other player's name in capitals, "THE OTHER PLAYER" if unknown

// ---- riding panel (netplay_ride.c): the bottom screen while on board ----
void netplay_ride_update(void);
void netplay_ride_draw(void);

#endif
