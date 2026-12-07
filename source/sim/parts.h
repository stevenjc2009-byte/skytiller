// parts.h - static part catalogue. Host-compilable.
// Sprite names are the PNG file names produced by tools/gen_art.py (gfx/parts/<sprite>.png).
#ifndef SKY_PARTS_H
#define SKY_PARTS_H

#include <stdint.h>

// Kinds are never saved (saves store PartId); new kinds go at the end anyway.
typedef enum {
    PK_POD, PK_PROBE, PK_TANK, PK_ENGINE, PK_SRB, PK_DECOUPLER, PK_SIDESEP,
    PK_ADAPTER, PK_NOSE, PK_FIN, PK_FAIRING, PK_CHUTE, PK_HEATSHIELD, PK_LEGS,
    PK_ASTRONAUT,   // EVA astronaut (not offered in the builder)
    PK_SOLAR,       // solar panel: makes ecRate in sunlight (deployLen > 0: opens, PS_DEPLOYED)
    PK_BATTERY,     // stores ecMax
    PK_FUELCELL,    // toggled (PS_DEPLOYED = on): burns liquid propellant from its fuel group for ecRate
    PK_GENERATOR,   // always-on isotope generator: ecRate all the time, no fuel
    PK_RCS,         // monopropellant thruster: rcsThrust per nozzle, ispVac/ispSl
    PK_MONOTANK,    // monopropellant tank: monoMax
    PK_DRILL,       // ore drill: deploys deployLen, mines ore into ore tanks, uses ecRate (< 0)
    PK_ORETANK,     // ore storage: oreMax
    PK_CONVERTER,   // toggled: ore -> liquid propellant + monopropellant, uses ecRate (< 0)
    PK_LIGHT,       // toggled lamp: lightRange, uses ecRate (< 0)
    PK_LADDER,      // climbable by an EVA astronaut
    PK_FLAG,        // flag on a mast (waves in the wind)
    PK_SHELL,       // fairing shell half: sits on a PK_FAIRING base's side, sized per part (2026-12-02)
    // ---- fuel line (fuel-line batch 2026-12-02; see crossfeed.h) ----
    PK_FUELLINE,    // radial pipe: feeds its parent tank's fuel to the tank it points at
    PK_GASTANK,     // ion gas tank: gasMax kg of ion-engine gas (burnt by PartDef.ion engines only)
    PK_WING,        // wing / control surface (FEAT-1): lift from the angle of attack, aero_wing.c
    PK_DOCK,        // docking port (GAME-3, dock.c): joins two crafts face to face
    PK_ANTENNA,     // folding antenna (2026-12-02): opens / folds (PS_DEPLOYED), looks only
    PK_WHEEL,       // landing gear wheel (PLANE-1): rolls; PS_DEPLOYED = brakes on, wheel.c
    PK_RADIATOR     // radiator (2026-12-07): carries coolW watts of equipment heat away, heat.c
} PartKind;

// Category order is the builder's tab order. CAT_NONE: never shown in the builder.
typedef enum {
    CAT_COMMAND, CAT_FUEL, CAT_ENGINE, CAT_COUPLING, CAT_AERO, CAT_UTILITY, CAT_POWER, CAT_MINING,
    CAT_FLAME,    // heat shields and the radiator: own builder tab (2026-12-07)
    CAT_ROVER,    // ground vehicles: wheels, rover frame, cab and light bar (2026-12-07)
    CAT_LEGACY,   // retired parts: listed only while the debug menu is on (builder_logic.c bl_set_legacy).
                  // Still real parts: saves look them up by sprite name, QR codes and netplay by id
    CAT_COUNT,
    CAT_NONE = CAT_COUNT
} PartCat;

// PartId values are stored in world saves: NEVER reorder or remove; append only.
typedef enum {
    // command
    P_POD1, P_POD3, P_PROBE,
    // fuel (width x height in metres)
    P_TANK_1x1, P_TANK_1x2, P_TANK_1x4,
    P_TANK_2x1, P_TANK_2x2, P_TANK_2x4, P_TANK_2x6, P_TANK_2x8,
    P_TANK_3x2, P_TANK_3x4, P_TANK_3x8,
    // engines
    P_ENG_WREN, P_ENG_KESTREL, P_ENG_HERON, P_ENG_LUMEN, P_ENG_GOLIATH,
    // coupling
    P_DECOUPLER_1, P_DECOUPLER_2, P_DECOUPLER_3, P_SIDESEP, P_ADAPTER_21, P_ADAPTER_32,
    // aero
    P_NOSE_1, P_NOSE_2, P_NOSE_3, P_FIN, P_FAIRING_2, P_FAIRING_3,
    // utility
    P_CHUTE, P_CHUTE_RADIAL, P_HEATSHIELD_2, P_HEATSHIELD_3, P_LEGS,
    // not buildable: EVA astronaut (1-part craft)
    P_ASTRONAUT,
    // ---- content batch 2026-12-01 (appended: ids above keep their values) ----
    // power
    P_SOLAR_TILE, P_SOLAR_DRUM, P_SOLAR_WING, P_SOLAR_ARRAY, P_BATT_PACK, P_BATT_1, P_BATT_2,
    P_FUELCELL, P_RTG,
    // RCS + monopropellant
    P_RCS_QUAD, P_RCS_SINGLE, P_MONO_PACK, P_MONO_1, P_MONO_2,
    // mining
    P_DRILL_S, P_DRILL_L, P_ORE_1, P_ORE_2, P_ORE_POD, P_CONVERTER,
    // utility
    P_LIGHT_S, P_LIGHT_L, P_LADDER, P_LADDER_L, P_FLAG_MAST, P_LEGS_S, P_LEGS_L, P_HEATSHIELD_1,
    // coupling
    P_SIDESEP_L,
    // aero
    P_FIN_S, P_FIN_L, P_FAIRING_1,
    // engines: one-piece solid boosters (added 2026-12-01)
    P_SRB_S, P_SRB_L,
    // aero: one fairing shell half (SFS-style fairings, 2026-12-02)
    P_FAIRING_SHELL,
    // ---- fuel line batch 2026-12-02 ----
    P_FUEL_LINE,
    // ---- FEAT-4 ion engine (2026-12-02): runs on EC + gas ----
    P_ION_ENGINE, P_GAS_TANK,
    // ---- FEAT-1 planes (2026-12-02): wings, elevator, air-breathing jets ----
    P_WING_S, P_WING_L, P_ELEVATOR, P_JET_S, P_JET_L,
    // docking ports (GAME-3, 2026-12-02)
    P_DOCK_1, P_DOCK_2,
    // ---- sizes batch 2026-12-02 (17:47 / 17:52): a 0.6 m "mini" class, parts that fit every pod ----
    // command
    P_POD_THIMBLE, P_POD_DUET, P_POD_CITADEL, P_PROBE_SPECK, P_PROBE_BEACON, P_PROBE_ORACLE,
    // fuel
    P_TANK_0S, P_TANK_0M, P_TANK_0L, P_TANK_1S, P_TANK_3S, P_TANK_3L, P_MONO_3, P_GAS_TANK_2,
    // engines (the last two are side-mounted)
    P_ENG_FINCH, P_ENG_ROBIN, P_ENG_PLOVER, P_ENG_MAGPIE, P_ENG_ALBATROSS, P_ENG_CONDOR,
    P_ENG_LIMPET, P_ENG_BARNACLE,
    // coupling
    P_DECOUPLER_0, P_ADAPTER_10, P_ADAPTER_31, P_FLARE_01, P_FLARE_12, P_FLARE_23, P_FLARE_13,
    // aero + utility
    P_NOSE_0, P_HEATSHIELD_0, P_HEATSHIELD_1L, P_CHUTE_BIG, P_DROGUE, P_DROGUE_RADIAL,
    // power
    P_BATT_0, P_BATT_3,
    // utility: folding antennas
    P_ANT_WHIP, P_ANT_DISH, P_ANT_TOWER,
    // one-piece landing legs (2026-12-02)
    P_LEGS_TRUSS, P_LEGS_SHELL, P_LEGS_XL,
    // landing gear wheel (PLANE-1, 2026-12-03)
    P_WHEEL,
    // rover motor wheel (NEW-7, wave 4): drives along the ground on electric charge
    P_ROVER_WHEEL,
    // radiator + rover bodies (2026-12-07): radiator cools drills / refineries, rover frame / cab / light bar
    P_RADIATOR, P_ROVER_CHASSIS, P_ROVER_CAB, P_ROVER_LIGHTBAR,
    P_COUNT
} PartId;

// Loop bound for builder part lists: 0 .. P_BUILDER_COUNT-1. Ids are no longer
// contiguous (P_ASTRONAUT sits in the middle), so filter with part_buildable().
#define P_BUILDER_COUNT P_COUNT

// Attachment node flags
#define NODE_TOP     0x01   // stack node at local y = +h/2
#define NODE_BOTTOM  0x02   // stack node at local y = -h/2
#define NODE_SURFACE 0x04   // radial parts may attach to this part's side surface
#define NODE_RADIAL  0x08   // THIS part is radial: attaches to a parent's side surface only
#define NODE_SIDEOUT 0x10   // side separator: a stack part may attach to its outer face
#define NODE_SHELL   0x20   // THIS part is a fairing shell half: attaches to a fairing base's side only

typedef struct {
    const char *name;       // short display name (<= 16 chars: tests/test_part_names.c)
    const char *desc;       // one-line description for the builder (<= 38 chars)
    const char *sprite;     // sprite name in the parts atlas
    PartKind kind;
    PartCat cat;
    float w, h;             // metres (h along craft local y)
    float topW, botW;       // node widths (m) for adapters/cones; = w otherwise
    float dryMass;          // kg
    float fuelMax;          // kg propellant (liquid tanks; solid fuel for PK_SRB, burnt by that SRB only)
    float thrust;           // N at vacuum (engines, SRBs)
    float ispVac, ispSl;    // s (engines, SRBs, RCS)
    float gimbal;           // rad max gimbal (0 = fixed)
    float cd;               // drag coefficient for its exposed face
    float maxTemp;          // K
    float crashTol;         // m/s impact tolerance
    float torque;           // N*m reaction wheel (pods/probes)
    uint8_t crew;           // seats
    uint8_t nodes;          // NODE_* flags
    uint8_t stageable;      // gets a stage slot (engines, SRBs, decouplers, chutes, legs, fairings, sidesep)
    float force;            // decoupler/sidesep/fairing push (N*s impulse); shell half: push (m/s)
    float area;             // chute: full-open drag area Cd*A (m^2); fin: lift area (m^2)
    // ---- power / RCS / mining (behaviour by the sim; 0 = none) ----
    float ecMax;            // electric charge stored (EC): batteries, pods, probe
    float ecRate;           // EC/s: > 0 produced (solar in full sun, fuel cell on, isotope core),
                            // < 0 used while active (reaction wheel turning, drill, refinery, lamp)
    float monoMax;          // kg monopropellant stored (mono tanks)
    float oreMax;           // kg ore stored (ore bins)
    float rcsThrust;        // N per nozzle (RCS)
    float deployLen;        // m a deployable reaches when open (solar wing/array span, drill
                            // bit depth below its bottom, leg foot drop below the leg bottom)
    float lightRange;       // m lit by a lamp
    uint8_t climbable;      // 1 = an EVA astronaut can climb it (ladders)
    // ---- ion engine (FEAT-4) ----
    float gasMax;           // kg ion-engine gas stored (PK_GASTANK)
    uint8_t ion;            // 1 = PK_ENGINE that burns gas + EC (ecRate < 0 = EC/s at full throttle)
    // ---- FEAT-1 planes ----
    // PK_WING: `area` = lift area (m^2), `gimbal` = control-surface travel (rad, 0 = fixed wing).
    // ---- sizes batch 2026-12-02 ----
    uint8_t drogue;         // 1 = chute that may open higher and faster (staging.c)
    uint8_t nozN;           // engine nozzles drawn with a flame (0 = one, centred, botW wide)
    float nozX;             // nozN > 1: gap between nozzle centres; nozN == 1: offset toward the
                            // outer side of a side engine (m)
    float nozW;             // exit width of one nozzle (m); 0 = from botW
    float jetMach;          // > 0: air-breathing jet (PK_ENGINE): no thrust in vacuum / thin air or
                            // at or above this Mach; spools up (Part.anim = spool 0..1), jet.c
    // ---- NEW-7 rover wheels ----
    float driveF;           // PK_WHEEL with a motor: push at the tyre at full drive (N), 0 = rolls
                            // freely; uses -ecRate EC/s at full drive (drive.c)
    // ---- radiator (2026-12-07) ----
    float coolW;            // PK_RADIATOR: watts of equipment heat it carries away (heat.c)
} PartDef;

extern const PartDef g_parts[P_COUNT];

const char *part_cat_name(PartCat c);
// 1 if the builder may offer / place part id (a valid id that is not the EVA astronaut).
int part_buildable(int id);

#endif
