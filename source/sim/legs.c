// legs.c - landing legs. A deployed leg has a FIXED length (2026-12-07: they used to lengthen and shorten by
// themselves when the craft touched the ground, Part.aux = trim; that is gone, part_leg_trim is 0 whatever aux holds).
// What stays: legs_unbury, for saves from before the legs reached further.
#include <math.h>
#include "legs.h"
#include "bodies.h"
#include "terrain.h"
#include "simint.h"

#define BURY_OK 0.1          // m: a foot deeper in the ground than this is lifted out (legs_unbury)

// Height (m) of leg p's foot over the ground, along the ground normal.
static double foot_gap(const Craft *c, const Part *p, Vec2d r, double rot) {
    Vec2f f = part_leg_foot(p);
    Vec2d d = v2d_rot(v2d((double)(f.x - c->com.x), (double)(f.y - c->com.y)), rot), q = v2d_add(r, d);
    double slope, R = v2d_len(q);
    double G = g_bodies[c->soi].radius + terrain_height_slope(c->soi, atan2(q.y, q.x), &slope);
    slope /= G;
    return (R - G) / sqrt(1.0 + slope * slope);
}

void legs_unbury(Craft *c, double time) {
    Vec2d r, up, p0 = c->pos;
    double low = 0.0, gap;
    int i, n = 0;
    for (i = 0; i < c->nparts; i++)
        if (g_parts[c->parts[i].def].kind == PK_LEGS) n++;
    if (!c->alive || c->remote || !n) return;
    craft_recompute(c);   // its size (halfExtent) was worked out with the shorter legs
    if (c->parked) c->parkRel = v2d_add(c->parkRel, v2d_sub(c->pos, p0));
    if (c->onRails || !g_bodies[c->soi].hasSurface) return;
    r = c->parked ? c->parkRel : v2d_sub(c->pos, body_pos(c->soi, time));
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (!part_alive(p) || g_parts[p->def].kind != PK_LEGS || p->anim <= 0.0f) continue;
        gap = foot_gap(c, p, r, c->rot);
        if (gap < low) low = gap;
    }
    if (low > -BURY_OK) return;
    up = v2d_scale(r, -low / v2d_len(r));
    c->pos = v2d_add(c->pos, up);
    if (c->parked) c->parkRel = v2d_add(c->parkRel, up);
}
