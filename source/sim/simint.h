// simint.h - internal helpers and tuning constants shared by the sim modules
// (craft/blueprint/physics/aero/heat/collide/staging/world/eva). Not for UI code.
#ifndef SKY_SIMINT_H
#define SKY_SIMINT_H

#include "craft.h"

#define SIM_G0 9.80665
#define SIM_T_SPAWN 290.0f          // part temperature at spawn (K)
// Leg geometry (LEG_HINGE, LEG_TIP, LEG_SWING) is in craft.h: the renderer needs it too.
// Leg swing for a deploy fraction: eased (smoothstep) so the leg starts and stops gently.
static inline float leg_ext(float a) {
    a = a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a;
    return a * a * (3.0f - 2.0f * a);
}
#define FAIRING_SHELL_KG 25.0f      // shell mass per m^2 of (width * height)
#define FAIRING_MAX_H 12.0f         // shell height cap (m)
#define CHUTE_SEMI_FRAC 0.04f       // semi-open drag area as a fraction of full
#define CHUTE_OPEN_TIME 1.5f        // s for each opening phase
#define CHUTE_SEMI_RHO 0.002        // kg/m^3 needed to semi-deploy
#define CHUTE_SEMI_MAXV 300.0       // m/s max speed to semi-deploy
#define CHUTE_FULL_ALT 1200.0       // m above terrain for full deploy
#define CHUTE_TITAN_FULL_ALT 300.0  // Titan, every parachute: its thick air makes a full canopy crawl (ASK-A3)
#define CHUTE_RIP_V 450.0           // m/s deployed chute rips
// Drogue chutes (PartDef.drogue): small, opened first. They may open faster and higher, survive
// more air, and are let go when a main canopy opens fully (staging_devices).
#define DROGUE_SEMI_MAXV 650.0
#define DROGUE_FULL_ALT 8000.0
#define DROGUE_RIP_V 800.0
#define EVA_THRUST 360.0f           // N (4 m/s^2)
#define EVA_FUEL_S 13.5f            // s of jetpack
#define EVA_WALK_V 1.4              // m/s, a person's walking pace (was 2.0 2026-12-06: far too fast)
#define EVA_BRAKE_A 6.0             // m/s^2 tangential stop when walk is let go (eva_ground)
#define EVA_BOARD_DIST 4.0          // m

static inline int part_is_cmd(const Part *p) {
    PartKind k = g_parts[p->def].kind;
    return k == PK_POD || k == PK_PROBE;
}
static inline int part_alive(const Part *p) { return !(p->state & PS_DESTROYED); }

// Remove PS_DESTROYED parts, compacting indices; links to removed parts become -1.
void craft_compact(Craft *c);

// Union-find labelling of the part graph (parent links; parent -1 = no link).
// mode 0: plain connectivity. mode 1: fuel groups (decouplers / side separators
// do not join groups). Destroyed parts get label -1. Labels are root indices.
void sim_label(const Craft *c, int *label, int mode);

// Neighbour on the TOP node of decoupler d (part index), or -1.
int sim_top_neighbour(const Craft *c, int d);
#endif
