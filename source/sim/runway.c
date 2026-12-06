// runway.c - see runway.h.
#include <math.h>
#include "runway.h"
#include "bodies.h"
#include "terrain.h"

void runway_reseat_old(World *w) {
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        Craft *c = &w->crafts[i];
        Vec2d rel, up;
        double len, ang, rise, above;
        if (!c->alive || c->soi != BODY_EARTH || c->onRails) continue;
        rel = c->parked ? c->parkRel : v2d_sub(c->pos, body_pos(BODY_EARTH, w->time));
        len = v2d_len(rel);
        if (!(len > 0.0)) continue;
        ang = atan2(rel.y, rel.x);
        rise = terrain_strip_rise(ang);
        if (rise == 0.0) continue;
        above = len - (g_bodies[BODY_EARTH].radius + terrain_height(BODY_EARTH, ang) - rise);   // over the old ground
        if (above > RUNWAY_NEAR) continue;
        up = v2d_scale(rel, rise / len);
        if (c->parked) c->parkRel = v2d_add(c->parkRel, up);
        c->pos = v2d_add(c->pos, up);   // parked too: switching crafts reads it before the next step
    }
}
