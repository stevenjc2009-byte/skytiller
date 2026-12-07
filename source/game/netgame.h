// netgame.h - the running multiplayer session: one NetSync plus the wireless under it.
// The lobby starts and stops it, main.c pumps it, flight / map / HUD ask it questions.
// Every function is safe to call when no session runs (netgame_on() == 0 then).
#ifndef SKY_NETGAME_H
#define SKY_NETGAME_H

#include "net/net_sync.h"
#include "sim/world.h"

enum { NG_OFF = 0, NG_SERVER, NG_HOST, NG_GUEST };

// ---- start / stop (lobby) ----
int netgame_start_server(const char *hostport, const char *name, const char *code);   // 0 = started
int netgame_start_host(const char *name);                    // local play: run the relay here
int netgame_start_guest(int scanIndex, const char *name);    // local play: join a found game
void netgame_stop(void);                                     // BYE, free everything
int netgame_mode(void);                                      // NG_*
int netgame_on(void);                                        // 1 = a session runs (joined or joining)
int netgame_joined(void);                                    // 1 = joined and everything stored has arrived
const char *netgame_problem(void);                           // plain words for the player, "" = fine
void netgame_status(NetStatus *out);
const char *netgame_name(int player);                        // 1..NET_PLAYERS: the name, "" = unknown

// ---- pump ----
void netgame_frame(void);             // main.c, once per frame, every scene: wireless in, keep-alive out
double netgame_pre(World *w, double dt);   // flight, before world_step: apply messages, returns the dt to step with
void netgame_post(World *w);          // flight, after world_step: send what changed
void netgame_scene(int scene);        // NET_SCENE_*

// ---- questions (0 / -1 / false when no session runs) ----
NetSync *netgame_sync(void);          // NULL = no session
uint32_t netgame_serial(void);        // which session netgame_sync() is: 1, 2, ... (an address can repeat, this never)
int netgame_is_remote(const Craft *c);     // 1 = another player's craft
int netgame_pad(void);                // my launch pad index, 0 alone
int netgame_berth(void);              // the berth (0..4, sim/launchsite.h) my launch site is on; -1 = no site (not joined)
int netgame_engines_locked(void);

#endif
