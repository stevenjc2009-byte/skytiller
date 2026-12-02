// fx.h - particles: smoke trails, sparks, explosions, separation puffs,
// re-entry streaks. Particles live RELATIVE TO A BODY (so they stay put on a
// planet that is itself orbiting the Sun at km/s). Pool is fixed-size; when full
// the oldest smoke is recycled first. Style: docs/art-style.md "Effects".
#ifndef SKY_FX_H
#define SKY_FX_H

#include "camera.h"
#include "../sim/world.h"

void fx_init(void);
void fx_clear(void);

// Spawn effects for w->events[0..nevents). Does NOT clear them (the flight
// scene sets w->nevents = 0 after the HUD and fx have read them).
void fx_on_events(const World *w);

// Continuous emitters for every live craft: smoke from burning engines in
// atmosphere (denser at low altitude), sparks from very hot parts. Call once
// per fixed step after world_step.
void fx_emit(const World *w, float dt);

void fx_update(float dt);
// Draw all particles (call after planetdraw, before or after crafts as noted
// in the implementation: smoke behind crafts, sparks/explosions in front).
void fx_draw_back(const Camera *cam, double t);
void fx_draw_front(const Camera *cam, double t);
int fx_count(void);

#endif
