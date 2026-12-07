// world.h - everything that exists in a flight: crafts, flags, time, warp.
// Host-compilable. The flight scene owns one World.
#ifndef SKY_WORLD_H
#define SKY_WORLD_H

#include "craft.h"
#include "bodies.h"
#include "shard.h"

#define WORLD_MAX_CRAFTS 24
#define WORLD_MAX_FLAGS 16
#define WORLD_MAX_EVENTS 32

typedef struct {
    int body;
    double ang;       // polar angle on body
    char label[12];
    uint8_t noGoal;   // planted by a debug-moved astronaut: stands, ticks nothing. Saved (v8), not sent
} Flag;

// Things the renderer/fx/hud should react to this step (explosions, separations...).
typedef enum {
    EV_EXPLODE,       // part destroyed by impact/overheat/overspeed: pos, size
    EV_SEPARATE,      // decoupler fired: pos
    EV_CHUTE_OPEN,    // pos
    EV_CHUTE_RIP,
    EV_BURNUP,        // part burnt up (overheat)
    EV_LANDED,        // craft came to rest on ground
    EV_FLAG,          // flag planted
    EV_SOI_CHANGE,    // active craft changed SOI
    EV_WARP_STOP,     // warp dropped or refused: part = WARP_WHY_* (+ child body for encounters)
    EV_CREW_LOST,     // crew with no seat after a split: part = how many
    EV_CHUTE_CUT,     // the player cut an open chute loose (pos); the canopy falls away
    EV_GOAL,          // goal list item ticked (goals.h): part = body, size = GoalKind
    EV_WORLD_FULL,    // no free craft slot: a separated piece was lost (always shown)
    EV_CRAFT_DROPPED, // a far unmanned craft was removed to make room (always shown)
    EV_NO_COMMAND,    // the craft lost its last command part and is now debris
    EV_ION_STOP,      // an ion engine ran out of EC or gas: part = RES_WHY_NO_POWER / RES_WHY_NO_GAS
    EV_DOCKED,        // two crafts docked (dock.c): pos = the port faces, size = port width, part = port def
    EV_SHATTER,       // a solar array / antenna broke into free pieces (debris.c): pos, size, part = def
                      // (the EV_EXPLODE / EV_BURNUP the break pushed is turned into this one)
} EventType;

// EV_WARP_STOP reasons (WorldEvent.part). Encounters add the child body id to WARP_WHY_ENCOUNTER,
// SOI exits add the body being left to WARP_WHY_SOI_EXIT (128 ids each; world_stop.c checks BODY_COUNT fits).
#define WARP_WHY_ATMOSPHERE 0   // rails craft reached the air / hills
#define WARP_WHY_SOI_EXIT 256   // + body id: leaving that body's SOI (encounters stay below it)
#define WARP_WHY_SUN 1          // flying into the Sun's heat
#define WARP_WHY_ORBIT 2        // no valid orbit to put the craft on rails
#define WARP_WHY_ENCOUNTER 128   // + body id: about to enter that body's SOI

typedef struct {
    EventType type;
    Vec2d pos;
    Vec2d vel;
    double t;         // world time pos/vel belong to: physics sub-steps push them at the step's
                      // start, readers run after the step (Earth moves ~100 m per 1/60 s)
    float size;       // m
    int craft;        // craft index
    int part;         // part def id where relevant
} WorldEvent;

// Multiplayer notes between the sim and net_sync (uids, never slots). All 0 in single player.
typedef struct {
    int from, to;             // uids: the craft that hit, the craft that was hit
    int partFrom, partTo;
    float vin, vt;            // closing / sliding speed (m/s); vin 0 = a steady push, no damage
    float px, py;             // contact in the hit craft's frame, from its com (m)
    float nx, ny;             // unit, world axes: direction the hit craft is pushed
    float impulse;            // N s
    double t;                 // world time of the contact
} NetHit;
#define WORLD_NET_HITS 8
enum { NETN_NONE = 0, NETN_BOARD };   // notices for the player: NETN_BOARD = can't board another player's craft
typedef struct {
    int player;               // my player id (1..), 0 = single player
    int cap;                  // most crafts I may own (0 = no limit)
    int refused;              // other players' crafts that found no slot
    int notice;               // NETN_*, the game shows and clears it
    int dockA, dockPa, dockB, dockPb;   // a port of mine (uid A) met a port of another player's craft (uid B)
    NetHit hits[WORLD_NET_HITS];        // contacts of mine with another player's crafts, to send
    int nhits;
} WorldNet;

#define WORLD_SAVENAME_LEN 21          // the saves list name: 20 characters + end

typedef struct {
    double time;                       // universal time (s)
    Craft crafts[WORLD_MAX_CRAFTS];
    int active;                        // index of the controlled craft
    Flag flags[WORLD_MAX_FLAGS];
    int nflags;
    int warpIndex;                     // index into world_warp_levels
    WorldEvent events[WORLD_MAX_EVENTS];
    int nevents;                       // cleared by the consumer each frame
    int serial;      // another world_init: another number (what the map remembers is per world)
    int nextUid;
    uint16_t goals[BODY_COUNT];        // per body: bit GoalKind set = goal done (goals.h)
    char saveName[WORLD_SAVENAME_LEN]; // the player's name for this flight in the saves list, "" = none
    uint8_t pad;     // 1..4 = the launch pad this flight started on (all pads on); 0 = before pads could be picked
    uint8_t site, slot;                // 1..4 = the launch site (launchsite.h) this flight started on, slot 0..capacity-1; 0 = before sites: ground by pad
    Shard shards[SHARD_MAX];           // broken-off panel / antenna pieces (debris.c), not saved
    WorldNet net;                      // multiplayer (remote.c), not saved
    int dbgCheat;                      // debug menu toggles (CHEAT_*) for my active craft only; not saved
} World;

// Warp multipliers. Index 0 = 1x. Levels 1..3 are physics warp (2x,3x,4x),
// the rest are rails warp (only allowed when every simulated craft can be on rails).
extern const float world_warp_levels[];
extern const int world_warp_count;
#define WORLD_PHYS_WARP_MAX 3
// 1 = physics warp freezes / defers crafts far from the active one (0 only for benchmarks).
extern int g_worldFreezeFar;

// Radius above which a craft clears the air and the hills (a stable orbit must stay above it).
double world_safe_radius(int body);
void world_init(World *w);
int world_new_serial(void);   // for a world made without world_init (a loaded save)
// Add a craft (copied). Returns its index or -1 if full.
int world_add_craft(World *w, const Craft *c);
void world_push_event(World *w, EventType t, Vec2d pos, Vec2d vel, float size, int craft, int part);
// Index of the live, non-debris, not-wrecked craft (other than the active one) nearest to the
// active craft's position, or -1 if there is none.
int world_nearest_craft(const World *w);
// Remove every debris craft (not one waiting to be split). Returns how many were removed.
int world_clear_debris(World *w);

// Advance the world by one fixed physics step dt (s) at the current warp:
// physics warp => integrates dt*mult in sub-steps; rails warp => Kepler.
// Handles SOI changes, rails on/off, splitting, crafts far away being culled.
void world_step(World *w, double dt);

// Is the requested warp level allowed right now? (rails warp needs: active craft
// not thrusting, above atmosphere, not grounded). Returns the clamped level.
int world_clamp_warp(const World *w, int level);

// Fire the next stage of the active craft.
void world_stage(World *w);

// EVA: move one astronaut out of the active craft's first crewed pod. Returns new craft index or -1.
int world_eva(World *w);
// Same, out of pod part `part` (a crewed pod of the active craft); -1 = the first crewed pod.
int world_eva_pod(World *w, int part);
// Part index of the n-th (0-based) live crewed pod of c, or -1. world_pod_count = how many.
int world_pod_nth(const Craft *c, int n);
int world_pod_count(const Craft *c);
// Board: if the active craft is an astronaut within 4 m of a hatch (pod part) with a free seat.
int world_board(World *w);
// Plant a flag where the active astronaut stands (must be grounded, not swimming). 1 on success,
// 0 = not on the ground / swimming, -1 = the flag limit (WORLD_MAX_FLAGS) is reached.
int world_plant_flag(World *w);
// Switch control to another craft (map view / cycle).
void world_set_active(World *w, int idx);
// Zero the active craft's stick/walk input (and an astronaut's jetpack) before control moves.
void world_release_controls(World *w);

#endif
