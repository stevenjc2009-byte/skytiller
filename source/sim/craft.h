// craft.h - a flying vessel: a welded rigid body made of parts. Host-compilable.
#ifndef SKY_CRAFT_H
#define SKY_CRAFT_H

#include <stdint.h>
#include "../core/vec.h"
#include "orbit.h"
#include "parts.h"

// Saves store the real part count, so raising this never breaks old saves (v1 files were
// written at 48). Part.parent / Part.stage are int8_t: keep this <= 120 (a stage number may reach
// CRAFT_MAX_PARTS + 1 while stages are renumbered). Raised 64 -> 120 on 2026-12-02: each Craft
// grows ~3.1 KB (static RAM +297 KB in all), a 120-part physics step costs ~1.5x a 64-part one.
#define CRAFT_MAX_PARTS 120
// One-piece landing leg (2026-12-02): stowed it points UP from a hinge near the part's bottom; deploying
// swings the whole leg outward about the hinge. Fractions of the part height; keep in step with
// tools/art/p_util.py leg_piece (LEG_HINGE, LEG_TIP, LEG_SWING_DEG).
#define LEG_HINGE 0.11f             // hinge height above the part bottom
#define LEG_SINK 0.2f               // how far the hinge hub sits inside the hull (share of the leg width)
#define LEG_HUB 0.46f               // hub radius (share of the leg width)
#define LEG_TIP 0.08f               // foot contact point below the part top (stowed)
#define LEG_SWING 2.5307274f        // full swing from straight up (rad, 145 deg)
#define LEG_REACH 0.35f             // a leg gets this share longer as it swings out (stowed it looks the same)

// Part.attach values
enum { ATT_ROOT = 0, ATT_TOP, ATT_BOTTOM, ATT_SIDE_L, ATT_SIDE_R };
// ATT_TOP: this part sits on the parent's TOP node. ATT_BOTTOM: hangs under parent.
// ATT_SIDE_L/R: radial on the parent's left/right side surface (or a stack part
// hanging off a side separator's outer face). Radial parts on the left are drawn
// mirrored (flip = 1).

// Part.state flags
#define PS_ACTIVE     0x01  // engine burning / chute deployed / legs deployed / fired
#define PS_DESTROYED  0x02  // removed (kept only until the craft is rebuilt)
#define PS_CHUTE_FULL 0x04  // chute fully open (else semi when ACTIVE)
#define PS_SHIELDED   0x08  // inside an intact fairing shell (computed)
#define PS_FLAMEOUT   0x10  // engine active but no fuel
#define PS_ARMED      0x20  // chute staged, waiting for thick enough air / slow enough speed
#define PS_HALF       0x40  // fairing shell half (debris): rect = w/2 x aux, flip 0 right / 1 left
#define PS_DEPLOYED   0x80  // deployable is open / toggleable part is on (solar wing/array, drill,
                            // lamp, fuel cell, refinery); Part.anim 0..1 tracks the opening
// Fairing (PK_FAIRING) drawing: not PS_ACTIVE => base + shell of height aux above the base top;
// PS_ACTIVE => base only (shell jettisoned); PS_HALF => one shell half, centred on (x,y).
// Chute anim: semi-open 0..1 over 1.5 s; when PS_CHUTE_FULL is set anim restarts 0..1
// (blend semi -> full canopy). Legs: anim 0 stowed .. 1 deployed; aux = length trim (legs.c).

typedef struct {
    uint8_t def;      // PartId
    int8_t parent;    // parent part index, -1 for root
    uint8_t attach;   // ATT_*
    uint8_t flip;     // 1 = mirrored horizontally
    float x, y;       // local centre (m) in the craft frame
    int8_t stage;     // stage number (0 fires first), -1 none
    uint8_t state;    // PS_* flags
    uint8_t inv;      // 1 = turned 180 deg in the craft frame (a docked craft's far half, dock.c)
    uint8_t dockWith; // docking port: 1 + index of the port it is docked to, 0 = free
    uint8_t seated;   // pods: crew sitting in this pod (dock_crew.c keeps the total = Craft.crew)
    uint8_t owner;    // multiplayer: player who brought this part, 0 = the craft's owner. Not saved
    uint8_t ship;     // which ship it came with (dock_ships.h): 0 = the craft's own, k + 1 = Craft.ships[k]. Saved (v7)
    uint8_t paint;    // paint colour / stripe (paint.h), 0 = as built. Saved (v8)
    float fuel;       // contents: kg propellant / mono / ore, or EC (see part_content)
    float temp;       // K
    float anim;       // 0..1 deploy animation (chutes, legs, fairing split); jet spool 0..1; control surface -1..1
    float aux;        // fairing: shell height (m); legs: length trim (legs.c); control surface: trim -1..1
    float exposed;    // 0..1 aero exposure, recomputed each physics step
    float heatFlux;   // W-ish heating this step (for the plasma effect), computed
    float attOff;     // radial / side-face attach: centre y offset from the parent centre (m)
    // Per-part size and fill (2026-12-02, part_size.c). 0 = the catalogue value, so zeroed and old
    // parts keep their catalogue size and start full.
    float sizeW, sizeH;  // own width / height (m): resized tanks, fairing shell halves
    float emptyFrac;     // 0..1 how much of the tank is left empty at launch (fill = 1 - emptyFrac)
} Part;

typedef enum { CRAFT_ROCKET = 0, CRAFT_DEBRIS, CRAFT_ASTRONAUT } CraftKind;

// Records of one craft's flights (flightlog.c). Zeroed = not flown yet.
typedef struct {
    int flown;        // 1 = has left the ground (the numbers below mean something)
    int flying;       // 1 = in the air now, 0 = at rest on the ground or the sea
    int body;         // where it was launched from: body (-1 = not known) ...
    double ang;       // ... and polar angle there
    double t0;        // world time this flight began
    double topAlt;    // m above Earth's sea level
    double topSpeed;  // m/s from the body it was near
    double longest;   // s, longest flight from lift off to rest
    double farLand;   // m from the launch place to the farthest landing
    int by;           // multiplayer: player whose records these are, 0 = single player
} FlightRec;

// Debug menu toggles (World.dbgCheat, Craft.cheat): tanks / gas / mono never run down; parts never
// burn off from heat (they hold at their limit instead).
#define CHEAT_FUEL 1
#define CHEAT_HEAT 2

#define CRAFT_SHIPS 12   // most ships docked on one craft that keep their own name and records
// One of them (dock_ships.c): what it gets back when it undocks.
typedef struct {
    char name[16];
    uint32_t been;    // as Craft.been
    FlightRec rec;    // as Craft.rec
} DockShip;

typedef struct {
    int alive;
    CraftKind kind;
    int uid;                    // unique id (camera focus, saves)
    char name[16];
    Part parts[CRAFT_MAX_PARTS];
    int nparts;

    // state (world frame, Sun-centred)
    Vec2d pos;                  // world position of the centre of mass
    Vec2d vel;
    double rot;                 // rad, 0 = nose up (+y)
    double angv;                // rad/s, CCW positive

    // derived by craft_recompute()
    float mass;                 // kg
    float inertia;              // kg*m^2 about com
    Vec2f com;                  // local centre of mass
    float halfExtent;           // max distance of any part corner from com (m)

    // flight
    int soi;                    // current central body
    int onRails;                // 1 => propagated by orbit, physics paused
    Orbit orbit;                // valid when onRails, refreshed for display otherwise
    int grounded;               // touching terrain this step
    float throttle;             // 0..1
    int sas;                    // 1 => hold attitude / damp rotation
    float rotInput;             // -1..1 this frame (from controls)
    int nextStage;              // next stage number to fire
    int crew;                   // astronauts aboard
    float evaFuel;              // astronaut jetpack seconds left
    int evaWalkDir;             // -1/0/+1 walking input (astronaut)
    float maxG;                 // peak g this flight (stats)
    int destroyedFlag;          // set when the last command part is gone
    // added by the sim (Skytiller P1)
    int parked;                 // landed at rest and not active: frozen, not simulated
    Vec2d parkRel;              // position relative to the SOI body while parked
    int needSplit;              // parts destroyed / decoupled: world splits it after the step
    int restFrames;             // consecutive steps at rest on the ground
    float thrustNow;            // total thrust this step (N), 0 when coasting
    float altitude;             // m above terrain under the craft (updated each physics step)
    // controls added for power / RCS / SAS holds (contract: resources.h)
    int sasMode;                // SasMode (resources.h), used while sas is on
    int rcsOn;                  // RCS thrusters armed
    float rcsX, rcsY;           // RCS translate input this frame, -1..1, craft frame (x right, y nose)
    // power bookkeeping (res_step.c, saved): EC/s made / used in the last step, and why the
    // drills / refinery / fuel cells are idle (RES_WHY_* codes, 4 bits each, resources.h)
    float ecIn, ecOut;
    int resWhy;
    // not saved (under a gram / a fraction of an EC): what float part storage could not take
    // yet, so tiny per-frame flows still add up (index = PartContent), and fuel-cell kg owed
    double resCarry[6];
    double cellDebt;
    // astronaut ladder climbing (eva.c). Transient, NEVER saved: a loaded astronaut lets go.
    float evaClimb;             // -1..1 climb input (circle-pad y, +1 = up the ladder)
    int evaHost;                // uid of the craft whose ladder is held, 0 = not climbing
    int evaPart;                // part index of that ladder
    float evaS;                 // position along the ladder axis from its centre (m)
    float evaLock;              // s left before a ladder can be grabbed again after letting go
    double evaGraceT;           // world time until which the drop from a landed ship's hatch does no crash damage
                                // (eva.c sets it, collide.c ends it at the first ground contact). Never saved
    int evaStand;               // 1 while he stands on the roof of a landed ship (eva_climb_update): counts as grounded. Never saved
    // the sea (collide_water.c). Transient, never saved: the next physics step sets it again.
    int floating;               // afloat on the sea, not touching the ground (grounded is set too)
    // reaction wheels may tip a ship landed on a tiny moon (collide.c GRIP_G). Not saved
    int handTurn;               // rotInput comes from the player's own stick (flight.c), not an autopilot
    int tipping;                // physics.c: his wheels are turning it there, so its feet let go
    float dockLock;             // s left before this craft may dock again (after undocking). Not saved
    // craft against craft (collide_craft.c). Transient, never saved.
    int ncGroup;                // crafts that split from one craft share this id (the origin craft's uid)
    float ncTime;               // s: > 0 they pass through each other; 0 .. -NC_SOFT_S they only push apart
    Vec2d shatterKick;          // m/s: what a craft hit adds to the pieces that fly off it this step
    // the crash going on (collide.c). Transient, never saved: how many parts it broke, its hardest hit
    // (m/s) and the world time of its last hard hit
    int crashN;
    float crashV;
    double crashT;
    // parts sorted by the last step's air (aero.c). Transient, never saved; aeroN = parts in it, 0 = none
    int aeroN;
    uint8_t aeroOrd[CRAFT_MAX_PARTS];
    // multiplayer (remote.c). Transient, never saved; all 0 in single player.
    int remote;                 // player id whose console runs this craft, 0 = mine
    Vec2d netAcc;               // remote: its acceleration without gravity (m/s^2, world axes)
    Vec2d netErr;               // remote: shown position - owner's position, blended out (remote_step)
    double netErrRot;           // the same for rot
    double netT;                // remote: world time of the newest pose used
    double netHold;             // remote: poses are ignored until this world time (a hit was predicted here)
    int netTouch[2];            // uids of the other players' crafts it touched last ...
    double netTouchT[2];        // ... and the world time of that
    double netHitT[2];          // the last real crash with them (world time) ...
    float netHitV[2];           // ... and its closing speed; 0 = none
    Vec2d netV0, netV1;         // remote, after a predicted hit: its speed before and after (from its body)
    uint32_t been;              // goals.c: bit per body this craft has orbited or come down on. Saved (v7)
    FlightRec rec;              // flightlog.c: the craft's own records. Saved (v7)
    DockShip ships[CRAFT_SHIPS];   // dock_ships.h: the ships docked on this one. Saved (v7)
    int teleported;             // 1 = moved by the debug menu: ticks no goals, sets no records. Saved (v8)
    int cheat;                  // debug toggles in force on this craft (CHEAT_*), set by world_step. Not saved
    int fuelMove;               // dock_fuel.h: FMOVE_* while fuel moves over a docked join. Not saved
    double fuelOwed;            // kg the float tanks rounded off while moving, paid back next step. Not saved
    // rover motor wheels (drive.c, NEW-7 / NEW-8)
    float driveInput;           // -1..1 drive input this frame (circle-pad x on the ground, +1 = right). Not saved
    float driveNow;             // the drive physics uses this step (0: no motor, no charge). Not saved
    int driveTouch;             // motor tyre contacts with the ground in the last step. Not saved
    float driveM;               // m driven on body driveBody, for its DRIVE goal. Saved (v8)
    int driveBody;              // body driveM was driven on. Saved (v8)
    // KEEP mark (debris_class.h): = uid while the player has marked this craft KEEP (space station, satellite), else 0.
    // It holds the uid, not a 1, so a piece copied off a kept craft (world_split: piece = src) is not kept: it gets a
    // new uid in world_add_craft. Use craft_kept(). Saved (v9) as a 0/1 flag
    int keepUid;
} Craft;

// What a part's `fuel` field holds (each part stores at most one resource):
// PC_FUEL liquid propellant (tanks) or solid fuel (SRBs, burnt by that SRB only), kg;
// PC_MONO monopropellant kg; PC_ORE ore kg; PC_EC electric charge (massless); PC_GAS ion-engine gas kg (gasMax).
typedef enum { PC_NONE = 0, PC_FUEL, PC_MONO, PC_ORE, PC_EC, PC_GAS } PartContent;
PartContent part_content(int def);
// Capacity of that content (fuelMax / monoMax / oreMax / ecMax), 0 for PC_NONE.
float part_capacity(int def);
// Content on the pad: tanks, mono tanks and batteries full, ore bins empty.
float part_start_fill(int def);

// Per-part size and fill (part_size.c). part_w / part_h: the part's own rectangle (Part.sizeW /
// sizeH, else the catalogue w x h; only shell halves have their own). Shell halves scale dry mass
// with area; a tank is always its catalogue size, capacity and mass.
float part_w(const Part *p);
float part_h(const Part *p);
int part_resizable(int def);          // fairing shell halves only (tanks have a fixed size)
void part_size_normalise(Part *p);    // drops a size a tank must not have (old saves / blueprints / 0.3.0 players)
int part_fillable(int def);           // tanks whose start fill the builder sets
float part_cap(const Part *p);        // part_capacity scaled by the part's own size
float part_dry(const Part *p);        // dry mass scaled by the part's own size
float part_fill0(const Part *p);      // content at launch: cap * fill (ore bins empty)
float part_fill_frac(const Part *p);  // 1 - emptyFrac, clamped 0..1
// Sets a part's size (clamped to the part's limits; 0 = catalogue) and fill fraction (0..1).
void part_set_size(Part *p, float w, float h);
void part_set_fill(Part *p, float fill);
#define TANK_LEN_MIN 0.5f
#define TANK_LEN_MAX 12.0f
#define SHELL_H_MIN 1.0f

// Local -> world transform of a point.
Vec2d craft_local_to_world(const Craft *c, Vec2f local);
// Velocity of a local point in the world frame.
Vec2d craft_point_vel(const Craft *c, Vec2f local);

// Recompute mass, com, inertia, halfExtent. Keeps every part's WORLD position
// unchanged (shifts c->pos when the com moves). Removes PS_DESTROYED parts first
// (compacting indices and fixing parent links). Returns number of parts.
int craft_recompute(Craft *c);

// 1 if the craft has a pod or probe (a part with kind PK_POD or PK_PROBE).
int craft_has_command(const Craft *c);

// Total propellant / capacity in the fuel group of part i (tanks connected to i
// without crossing a decoupler or side separator), plus the tanks that feed it through fuel lines
// (crossfeed.h).
void craft_fuel_group(const Craft *c, int part, float *fuel, float *cap);

// Bounding box of the parts in local space.
void craft_bounds(const Craft *c, float *minx, float *miny, float *maxx, float *maxy);

// Highest stage number used (+1 = number of stages). -1 if none.
int craft_max_stage(const Craft *c);
int craft_next_live_stage(const Craft *c);   // first stage >= nextStage with a live part, or -1

// Rough delta-v (m/s) and TWR (at body surface g) per stage for the builder stats.
// Fills up to maxStages entries; returns number of stages.
int craft_stage_stats(const Craft *c, float g, float *dv, float *twr, int maxStages);
// Same, plus dvSl[] = delta-v at sea-level Isp (what the first stage really gets); dvSl may be NULL.
int craft_stage_stats2(const Craft *c, float g, float *dv, float *dvSl, float *twr, int maxStages);

// Effective rectangle of a part in local space (centre + size): includes an intact fairing
// shell, a fairing half (PS_HALF), plain w x h otherwise.
void part_rect(const Part *p, float *cx, float *cy, float *w, float *h);
// Mass of one part now (dry + propellant / mono / ore + intact fairing shell; EC weighs nothing).
float part_mass(const Part *p);
// Local position of a leg's foot (uses anim). For non-leg parts: bottom centre.
Vec2f part_leg_foot(const Part *p);
Vec2f part_leg_hinge(const Part *p);   // legs: the pivot the one-piece leg swings about
float part_leg_trim(const Part *p);    // legs: always 0 (the leg length is fixed since 2026-12-07; Part.aux of old saves is ignored)
float part_leg_stretch(const Part *p); // legs: drawn and reaching length / folded length (the swing out)
// Seats in command pods of the craft.
int craft_seats(const Craft *c);
// Recompute PS_SHIELDED from the intact fairings and engine shrouds (called by craft_recompute).
void craft_update_shielding(Craft *c);
// Engine shroud (2026-12-02): a stage decoupler with an engine sitting directly on its top node (engine no
// wider than the decoupler) grows a skirt of the decoupler's width around that engine. The covered engine
// gets no drag or heating. The skirt belongs to the decoupler, so on staging it stays with the lower
// stage: the fired decoupler keeps its height in Part.aux.
int part_shroud_engine(const Craft *c, int i);   // index of the covered engine, -1 if none
float part_shroud_h(const Craft *c, int i);      // skirt height above the decoupler top (m), 0 = none

#endif
