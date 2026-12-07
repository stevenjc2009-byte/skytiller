// heat.h - re-entry heating per exposed part, cooling, burn-up. Host-compilable.
#ifndef SKY_HEAT_H
#define SKY_HEAT_H

#include "world.h"

// Heating coefficient K in q = K * sqrt(rho) * v^3 (tunable; tests use it as is).
extern float g_heatK;

// Update part temperatures of craft ci for one step. Uses each part's `exposed`
// (from aero_compute this step). Parts over maxTemp burn up (EV_BURNUP).
void heat_step(World *w, int ci, double speed, double rho, double pfrac, double dt);

// Heat flux above which the renderer should draw re-entry plasma on a part.
#define HEAT_PLASMA_FLUX 2.0e5f
// Cool craft ci's parts toward space (260 K) over dt seconds in one exact step: used
// while it is on rails (time warp), where heat_step does not run. Working equipment keeps making
// its heat (near the Sun too). Exact in dt: 60 steps of 1 s end at the same temperature as one of 60 s
// while the surroundings do not change (parked, far from a shadow edge); an orbit crossing into shadow
// is sampled along the orbit (heat.c rail_ambient), so any cut of the same time ends within ~1.5 K.
// Near the Sun it heats instead (walking the path over dt) and parts can burn up: the craft
// then has needSplit set.
void heat_cool_rails(World *w, int ci, double dt);

// Distance from the Sun's centre (m) inside which the player is warned and warp drops once:
// 20 Sun radii, where sunlight alone warms a craft past 800 K. Ordinary parts burn up at
// 7 to 10 Sun radii, heat shields at 1.3.
double heat_sun_warn_radius(void);

// Outside temperature (K) for a craft at world position craftPos, central body `body` at
// bodyPos, air pressure fraction pfrac. orbitAvg != 0 = average over a long step (sun and
// shadow weighted by the share of the orbit spent in each).
double heat_ambient(int body, Vec2d bodyPos, Vec2d craftPos, double pfrac, int orbitAvg);


// ---- equipment heat, radiators, thermostat (heat rework, 2026-12-07) ----
// Re-entry / Sun heating hits any part (heat_step above). WORKING EQUIPMENT (drills, refinery, fuel
// cells that are switched on and not idle) also heats its own part: each makes a power that would take
// it from cold to maxTemp in g_equipHeatSecs seconds if nothing cooled it. RADIATORS: each carries
// PartDef.coolW watts of that heat away, shared out over all working equipment (a craft needs about
// load / coolW of them: heat_design_check says how many). Radiator capacity the working equipment does not
// use is spare: it cools the equipment parts too (coolW / RAD_RATED_DT W/K), so a hot idle part
// does cool down.
// THERMOSTAT: equipment is never left to blow itself up. Stages by how far a part is from its limit
// (heat_part_frac): HEAT_WARN 60% the HUD bar turns red, HEAT_CRIT 80% second warning, HEAT_TRIP 90% the
// kind shuts itself off with the reason "TOO HOT" (res_why, in the SYSTEMS tab), and starts again at
// HEAT_RESUME 50%. Reaching maxTemp (explosion, EV_BURNUP, see event_is_blast) therefore only happens
// when something else heats the part: re-entry or the Sun. The heat steps themselves are exact in the
// step length, so a 60 s warp step trips the thermostat at the right moment and never overshoots.
// The bottom-screen HEAT bar shows only equipment (heat_equip_frac), never the hull's re-entry heating.
extern float g_equipHeatSecs;
// Reference "cold" temperature the heat fractions start from (the HUD's old 290 K).
#define HEAT_REF_K 290.0f
// A part shows its small bar on the craft from this fraction of its way to maxTemp.
#define HEAT_BAR_MIN 0.4f

// (T - 290) / (maxTemp - 290) of one part, clamped 0..1.
float heat_part_frac(const Part *p);
// The same, or 0 while it is below HEAT_BAR_MIN: what the bar on the craft shows (0 = no bar).
float heat_bar_frac(const Part *p);
// 1 for the part kinds that make heat when working (PK_DRILL, PK_CONVERTER, PK_FUELCELL).
int heat_is_equipment(PartKind k);
// 1 when the craft carries any of those.
int heat_has_equipment(const Craft *c);
// HUD heat bar: the hottest equipment part as a fraction of its limit, 0..1. Hull parts do not count.
float heat_equip_frac(const Craft *c);
// Warning stage of the craft's equipment: 0 fine, 1 warm (>= 60%), 2 critical (>= 80%), 3 shut off (TOO HOT).
int heat_equip_stage(const Craft *c);
// 1 while the equipment of this kind must stay off because it is too hot: a part of it reached 90% of its
// limit, and (once shut off) until every one is back under 50%. res_step.c uses it to stop the work.
int heat_equip_hot(const Craft *c, PartKind kind);
// Watts of equipment heat part p of craft c makes right now (0 when idle / off / not equipment),
// after the radiators of the craft have taken their share.
double heat_equip_power(const Craft *c, const Part *p);
// Watts of heat this part carries away from the craft's working equipment (all radiators share it
// out over the equipment). A PK_RADIATOR part returns its PartDef.coolW, every other part 0; heat.c does
// the rest (heat_equip_power drops to 0 once the radiators cover the equipment's total).
double heat_radiator_power(const Part *p);

// Events that get the full explosion treatment: fireball and sparks, camera shake, boom.
// EV_EXPLODE (impact) and EV_BURNUP (a part reached maxTemp).
int event_is_blast(EventType t);

#endif
