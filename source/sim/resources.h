// resources.h - electricity (EC), monopropellant, ore, SAS hold modes and RCS.
// Contract shared by the sim (resources.c, physics) and the flight UI (hud_bottom.c).
// Host-compilable.
#ifndef SKY_RESOURCES_H
#define SKY_RESOURCES_H

#include "craft.h"
#include "parts.h"

// Craft.sasMode: what SAS points the nose at while Craft.sas is on.
// 2D game: orbits are flat, so there is no normal / anti-normal (2026-12-01).
typedef enum {
    SAS_HOLD = 0,      // hold the current heading (old behaviour)
    SAS_PROGRADE,      // along the velocity (orbital high up, surface-relative low down)
    SAS_RETROGRADE,    // against the velocity
    SAS_RADIAL_IN,     // towards the body centre
    SAS_RADIAL_OUT,    // away from the body centre
    SAS_SURFACE_UP,    // nose straight up from the ground below
    SAS_MODE_COUNT
} SasMode;

// Totals over one craft, for the HUD and the builder.
typedef struct {
    float fuel, fuelMax;     // kg liquid propellant (tanks + SRBs not included in fuel)
    float mono, monoMax;     // kg monopropellant
    float ore, oreMax;       // kg ore
    float ec, ecMax;         // electric charge
    float ecIn, ecOut;       // EC/s made / used right now (last physics step)
    float gas, gasMax;       // kg ion-engine gas
    int nSolar, nSolarDeploy;    // all solar panels / the ones that open (wing, array)
    int nDrill, nConverter, nFuelCell, nLight, nRcs, nLadder;
} ResTotals;

void res_totals(const Craft *c, ResTotals *t);

// Toggle every part of this kind (PK_SOLAR deployables, PK_DRILL, PK_LIGHT, PK_FUELCELL,
// PK_CONVERTER): sets or clears PS_DEPLOYED on all of them together.
// Returns the new state (1 on / open, 0 off / closed), -1 if the craft has none.
// Refuses (returns current state) when the action is impossible right now, with a reason
// in why (may be NULL): e.g. "DRILL NEEDS TO BE LANDED", "NO POWER".
int res_toggle(Craft *c, PartKind kind, char *why, int whyLen);

// 1 when at least one part of this kind is on / open.
int res_kind_on(const Craft *c, PartKind kind);

// 1 when the craft can steer (crewed pod, or a powered probe). SAS and reaction wheels
// need power.
int res_can_steer(const Craft *c);

// ======== added by the sim (2026-12-01); everything above is unchanged ========
#include "world.h"

// Why a drill / refinery / fuel cell is idle. Craft.resWhy holds one code per device kind:
// drills bits 0-3, refinery bits 4-7, fuel cells bits 8-11.
enum {
    RES_WHY_OK = 0,        // running (or off by choice)
    RES_WHY_NO_POWER,      // "NO POWER"
    RES_WHY_NOT_LANDED,    // "NOT LANDED"
    RES_WHY_NO_ORE_HERE,   // "NO ORE HERE" (Sun, gas giants)
    RES_WHY_BINS_FULL,     // "ORE BINS FULL"
    RES_WHY_NO_BINS,       // "NO ORE BINS"
    RES_WHY_NO_ORE,        // "NO ORE" (refinery: bins empty)
    RES_WHY_TANKS_FULL,    // "TANKS FULL" (refinery: fuel and mono tanks full)
    RES_WHY_NO_FUEL,       // "NO FUEL" (fuel cell: its tanks are empty)
    RES_WHY_OPENING,       // "OPENING" (drill still deploying)
    RES_WHY_BATT_FULL      // "BATTERIES FULL" (fuel cell idling, nothing to charge)
};
#define RES_WHY_DRILL_SHIFT 0
#define RES_WHY_CONV_SHIFT 4
#define RES_WHY_CELL_SHIFT 8
// Ion engines (bits 12-15, physics_engines): RES_WHY_NO_POWER or RES_WHY_NO_GAS while one is
// wanted (throttle up) but cannot run. RES_WHY_NO_GAS is above the codes in res_why's table.
#define RES_WHY_ION_SHIFT 12
#define RES_WHY_NO_GAS 11
#define RES_WHY_BIT_UP 12   // "BIT ABOVE GROUND": landed, but no open drill's bit reaches the ground
#define RES_WHY_TOO_HOT 13  // "TOO HOT": the equipment shut itself off before it could blow up (heat.h)

// Short reason the drills / refinery / fuel cells (kind) of c are not working right now,
// or NULL when they run, are off, or the craft has none.
const char *res_why(const Craft *c, PartKind kind);

// Builder numbers for a design (blueprint).
typedef struct {
    float ecMax;      // EC stored (batteries + pods / probe + fuel cells)
    float ecSun;      // EC/s made in full sun at Earth's distance (panels facing the Sun,
                      // wings / arrays open) + isotope cores
    float ecShade;    // EC/s made in shadow: isotope cores only
    float ecCell;     // EC/s the fuel cells add when switched on
    float ecUse;      // EC/s used: command parts idle + reaction wheels at a typical 25%
    float ecUseMax;   // EC/s with every wheel, lamp, drill and refinery running
    float fuelMax;    // kg liquid propellant (tanks; SRB solid fuel not included)
    float monoMax;    // kg monopropellant
    float oreMax;     // kg ore capacity
    float gasMax;     // kg ion-engine gas capacity
    float ecIon;      // EC/s the ion engines use at full throttle
} ResBuildStats;
void res_build_stats(const Craft *bp, ResBuildStats *s);

// Ore richness of a body: 0 = no ore (Sun, Jupiter). Drills mine rate * richness kg/s.
float res_ore_richness(int body);
// Drill speed (kg/s at richness 1) of a part def, 0 if not a drill.
float res_drill_rate(int def);
// EC/s the solar panels of c make right now (time t: Sun direction, shadow, distance).
float res_solar_ec(const Craft *c, double t);
// Sunlight strength at world point pos inside body soi's SOI: 0 in the shadow of soi or
// its parent planet, else (Earth's distance / distance)^2 clamped to RES_SUN_MAX.
double res_sunlight(int soi, Vec2d pos, double t);
#define RES_SUN_MAX 4.0

// 1 when the reaction wheels / SAS have charge (an astronaut needs none).
int res_powered(const Craft *c);

// Per physics step (physics.c, before the engines): deploy animation, deployed panels
// snapping in fast thick air (q = dynamic pressure, Pa), power in / out, drills,
// refinery, fuel cells. landed: craft touching the ground.
void res_step(World *w, int ci, double t, double dt, double q, int landed);
// Reaction wheels used wheelWork (|torque| * s, N*m*s) this step: drains EC for it.
void res_wheel_drain(Craft *c, double wheelWork, double dt);
// Parked or on-rails craft (time warp): power, drills (parked), refinery, fuel cells.
void res_idle_step(World *w, int ci, double dt);
// The same over the stretch t0..t1 of an idle craft's path (it need not end at the world time).
void res_idle_span(World *w, int ci, double t0, double t1);

// SAS target heading (world rotation, rad, 0 = nose up, CCW +) for c->sasMode, or NAN when
// SAS should only stop the spin (SAS_HOLD, or prograde / retrograde below RES_SAS_MIN_V).
// Bodies do not spin, so the surface-relative velocity and the orbital velocity (both
// relative to the SOI body) are the same vector at every height: one rule everywhere.
double res_sas_target(const Craft *c, double t);
#define RES_SAS_MIN_V 1.0   // m/s

// RCS (needs no power; a probe-only craft out of power cannot fire it - res_can_steer):
// nozzle force (craft frame, N) and torque (N*m about the com) for translate rx, ry
// (-1..1, x right, y nose) and turn rot (-1..1, CCW +), draining monopropellant for dt.
// Returns the total thrust (N); 0 when off, out of mono or no thrusters.
double res_rcs(Craft *c, double pfrac, double dt, double rx, double ry, double rot,
               Vec2d *forceLocal, double *torque);
// Torque (N*m) the RCS gives at full turn command (0 when off / no mono).
double res_rcs_torque_cap(const Craft *c, double pfrac);
// Translate acceleration (m/s^2) at full command along unit direction dir (craft frame, x right,
// y nose): 0 when the thrusters cannot push that way or the mono is gone. Ignores rcsOn.
double res_rcs_accel(const Craft *c, Vec2d dir);

#endif
