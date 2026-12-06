// legs.c - landing legs on uneven ground (Part.aux = length trim, share of the leg's length; craft.c
// part_leg_foot applies it, so the contact point and the drawn leg are the same).
#include <math.h>
#include "legs.h"
#include "bodies.h"
#include "terrain.h"
#include "simint.h"

#define TRIM_RATE 0.8        // leg lengths/s: a leg with a hanging foot gets longer
#define FOLD_V 0.25          // m/s: fastest shortening of a leg under load
#define FOLD_DROP 0.01       // m: slower in low gravity, the speed of a fall of this height
#define FOLD_GAP 0.01        // m: a shortening leg's foot never lifts further off the ground than this
#define FOLD_TILT 0.02       // rad: a craft leaning over a leg by more than this is tipping, not standing
#define TIP_W 0.02           // rad/s: ... and a craft turning faster is tipping: legs never push it over
#define GAP_OK 0.004         // m: closer than this the foot stands
#define GAP_PRESS 0.002      // m: a leg ends this much too long, so it carries its share (at 1 g)
#define RISE_V 0.03          // m/s: a craft rebounding faster than this comes down again: legs stay as they are
#define AIR_GAP 0.3          // m: every foot this high = flying again, legs go back to normal
#define LEAN_GAP 0.02        // m: SAS leans over for a foot hanging higher than this
#define LEAN_WMAX 0.1        // rad/s
#define LEAN_K 0.25
#define BURY_OK 0.1          // m: a foot deeper in the ground than this is lifted out (legs_unbury)

double legs_lean_rate(double g, double halfExtent) {
    double w = halfExtent > 0.0 ? LEAN_K * sqrt(g / halfExtent) : 0.0;
    return w > LEAN_WMAX ? LEAN_WMAX : w;
}

// Height (m) of leg p's foot over the ground, along the ground normal, and which side of the com
// it stands on (CCW +).
static double foot_gap(const Craft *c, const Part *p, Vec2d r, double rot, double *side) {
    Vec2f f = part_leg_foot(p);
    Vec2d d = v2d_rot(v2d((double)(f.x - c->com.x), (double)(f.y - c->com.y)), rot), q = v2d_add(r, d);
    double slope, R = v2d_len(q);
    double G = g_bodies[c->soi].radius + terrain_height_slope(c->soi, atan2(q.y, q.x), &slope);
    *side = v2d_cross(v2d_scale(q, 1.0 / R), d);
    slope /= G;
    return (R - G) / sqrt(1.0 + slope * slope);
}

void legs_unbury(Craft *c, double time) {
    Vec2d r, up, p0 = c->pos;
    double low = 0.0, gap, side;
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
        gap = foot_gap(c, p, r, c->rot, &side);
        if (gap < low) low = gap;
    }
    if (low > -BURY_OK) return;
    up = v2d_scale(r, -low / v2d_len(r));
    c->pos = v2d_add(c->pos, up);
    if (c->parked) c->parkRel = v2d_add(c->parkRel, up);
}

static int is_out(const Part *p) {
    return part_alive(p) && g_parts[p->def].kind == PK_LEGS && p->anim > 0.999f;
}

void legs_adapt(Craft *c, Vec2d r, double rot, double angv, double vUp, int touching, int hard,
                int nearGround, double dt) {
    double gap[CRAFT_MAX_PARTS], low = 1e9, g, press, fold, tilt = wrap_angle(rot - atan2(-r.x, r.y));
    uint8_t left[CRAFT_MAX_PARTS];
    int i, n = 0, stand[2] = { 0, 0 }, out[2] = { 0, 0 };   // [1] = feet on the CCW side of the com
    c->legLean = 0;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        double side;
        if (!is_out(p)) continue;
        n++;
        gap[i] = left[i] = 0;
        if (!nearGround) continue;
        gap[i] = foot_gap(c, p, r, rot, &side);
        left[i] = side > 0.0;
        if (gap[i] < low) low = gap[i];
        if (gap[i] <= GAP_OK) stand[left[i]] = 1;
        else if (gap[i] > LEAN_GAP && part_leg_trim(p) >= LEG_TRIM_MAX - 0.001f) out[left[i]] = 1;
    }
    if (n == 0) return;
    if (low <= GAP_OK) touching = 1;   // low gravity: a foot hopping a hair off the ground still stands
    g = g_bodies[c->soi].gm / v2d_dot(r, r);
    press = GAP_PRESS * g / 9.81;
    fold = sqrt(2.0 * g * FOLD_DROP);
    if (fold > FOLD_V) fold = FOLD_V;
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        double trim, step, sn, lean, turn;
        if (!is_out(p)) continue;
        trim = (double)part_leg_trim(p);
        lean = left[i] ? tilt : -tilt;   // how far the craft leans over this leg, and turns that way
        turn = left[i] ? angv : -angv;
        if (!nearGround || (!touching && low > AIR_GAP)) {   // flying: back to the normal pose
            step = TRIM_RATE * dt;
            p->aux = (float)(trim > step ? trim - step : trim < -step ? trim + step : 0.0);
            continue;
        }
        if (!touching) continue;
        sn = (double)g_parts[p->def].h * (1.0 - (double)LEG_HINGE - (double)LEG_TIP) *
             (1.0 + (double)LEG_REACH) * -cos((double)LEG_SWING);   // foot height per leg length
        if (out[!left[i]] && stand[left[i]]) {   // the other side cannot reach: shorten, never while leaning this way
            if (!hard && gap[i] < FOLD_GAP && lean < FOLD_TILT && turn < TIP_W) trim -= fold * dt / sn;
        } else if (gap[i] > GAP_OK && turn > -TIP_W && vUp < RISE_V) {
            step = (gap[i] + press) / sn;
            trim += step < TRIM_RATE * dt ? step : TRIM_RATE * dt;
        }
        p->aux = clampf((float)trim, LEG_TRIM_MIN, LEG_TRIM_MAX);
    }
    if (touching && !hard && out[0] != out[1] && !(out[1] ? stand[1] : stand[0])) c->legLean = out[1] ? 1 : -1;
}
