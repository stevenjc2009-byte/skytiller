// debugmenu_net.h - DEBUG MENU in multiplayer, the parts without a screen (host tested, no g_game / g_fl).
// Rule: a debug command changes only crafts of mine (Craft.remote == 0) and never the shared clock;
// when it cannot be done online, dbg_refusal() says why and the menu shows that on screen.
// debugmenu_place.c holds the teleport maths itself (World passed in), debugmenu_move.c the screen side.
#ifndef SKY_DEBUGMENU_NET_H
#define SKY_DEBUGMENU_NET_H

#include "../sim/world.h"
#include "../sim/debris_class.h"

enum { DBGC_TELEPORT = 0, DBGC_CLEAN_DEBRIS, DBGC_FUEL, DBGC_HEAT, DBGC_AUTOPILOT, DBGC_COUNT };

// What the session looks like to the debug menu (filled by debugmenu.c from netgame).
typedef struct {
    int online;        // g_game.online
    int railsLocked;   // rails warp in force (netgame_engines_locked)
    int raceMine;      // I am in a race that is running and not over for me
} DbgNet;

// NULL = the command may run. Else a short upper-case reason (fits 39 characters) for the screen.
// turningOn: FUEL / HEAT switched on (switching them off is always fine).
const char *dbg_refusal(const World *w, int cmd, int turningOn, const DbgNet *n);

// Crafts a debug command may touch: alive, not another player's copy.
int dbg_own_craft(const World *w, int slot);
// CLEAR ALL DEBRIS takes exactly these: my own crafts that debris_classify (sim/debris_class.h) calls debris:
// never the flown craft, a KEEP-marked one, a crewed or intact ship, a docked one, another player's.
int dbg_may_clear(const World *w, int slot);
int dbg_clear_debris(World *w);   // kills those, returns how many
// tally[reason] = crafts per DebrisWhy (every slot, all owners); returns how many dbg_clear_debris would take.
int dbg_debris_tally(const World *w, int tally[DC_COUNT]);
DebrisWhy dbg_debris_why(const World *w, int slot);
int dbg_on_pad(const World *w, const Craft *c);   // at rest in Earth's pad / runway zone
// A part of another player's is aboard (docked): the ship is not mine alone.
int dbg_foreign_parts(const World *w, const Craft *c);

// Something of another player's within `dist` m of world position p (any body).
int dbg_remote_near(const World *w, Vec2d p, double dist);
// Earth only: the polar angle lies on a launch pad, its blend or the runway (online: never land there,
// another player's craft stood on it blocks his launch, see npl_pad_taker).
int dbg_pad_zone(int body, double ang);

#endif
