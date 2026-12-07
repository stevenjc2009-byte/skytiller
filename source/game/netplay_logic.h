// netplay_logic.h - the parts of multiplayer play that need no screen, no network and no g_game:
// keeping the single player flight safe, who stands on my pad. Host tested.
#ifndef SKY_NETPLAY_LOGIC_H
#define SKY_NETPLAY_LOGIC_H

#include "game.h"

// ---- the single player flight, put aside while a session runs ----
typedef struct NplStash NplStash;
// Copy what a session would change (world, flight flags, revert design, save marks), then put an
// empty world in its place. NULL = no memory, nothing was changed. The design in the builder, its
// name and the settings are not part of it: they are the player's in both.
NplStash *npl_begin(GameState *g);
// Another session without leaving the first: an empty world again, the stash is kept.
void npl_fresh(GameState *g);
// Put everything back exactly and free the stash. NULL is fine (nothing happens).
void npl_end(GameState *g, NplStash *s);

// ---- the launch pad ----
enum { NPL_PAD_FREE = 0, NPL_PAD_MINE, NPL_PAD_TAKEN };
// Who is in the way of a craft about to stand at `c`: my own craft, another player's, nobody.
int npl_pad_state(const World *w, const Craft *c);
int npl_pad_taker(const World *w, const Craft *c);   // that other player, 0 = nobody
void npl_pad_clear(World *w, const Craft *c);   // takes my own crafts (and debris) off it

// ---- decisions netplay.c takes (the game side links no host test) ----
// A craft can stand on my berth only once joined and with a berth: berth 0 is a berth, -1 = no launch site yet.
int npl_on_site(int joined, int berth);
// What the link to the relay is doing, from NetSync's state (NS_*): connected, lost (the game keeps trying), or
// refused for good (a relay of another version, a full game, another code: it will not be retried).
enum { NPL_LINK_UP = 0, NPL_LINK_LOST, NPL_LINK_REFUSED };
int npl_link(int nsState);

// ---- crafts ----
int npl_own_craft(const World *w);     // a live craft of mine to fly (rocket first, then astronaut), -1 = none
int npl_nearest_any(const World *w);   // nearest craft to the active one, other players' too; -1 = none

#endif
