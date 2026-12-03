// debris_hit.c - loose pieces (shard.h) against crafts: a piece bounces off a craft's part boxes and
// pushes a craft of mine that flies freely. Pieces never damage or wake anything; crafts that lie
// on the ground, parked crafts and other players' crafts are only bounced off.
#include <math.h>
#include "collide_int.h"
#include "bodies.h"
#include "debris.h"
#include "simint.h"

#define HIT_AGE 0.25f        // s: a newer piece is still coming off its own craft
#define HIT_REACH 10.0       // m beyond halfExtent: open wings and masts (REACH_EXTRA of collide_craft.c)
#define HIT_E 0.4            // bounce
#define HIT_MU 0.3
#define HIT_RHO 8.0          // kg per m^2 of piece
#define HIT_STEP 0.2         // m of travel per check, at most HIT_STEPS
#define HIT_STEPS 8
#define HIT_NEAR 64         // boxes of one craft a piece is checked against

// Deepest overlap of a round spot (radius r) with the boxes: depth (<= 0 = none) and normal, craft frame.
static float spot_hit(const CcBox *b, int n, float x, float y, float r, float *nx, float *ny) {
    float best = 0.0f;
    int i;
    for (i = 0; i < n; i++) {
        float dx = x - b[i].cx, dy = y - b[i].cy, rr = b[i].r + r, ox, oy, d;
        if (dx * dx + dy * dy >= rr * rr) continue;
        ox = fabsf(dx) - b[i].hw;
        oy = fabsf(dy) - b[i].hh;
        if (ox >= r || oy >= r) continue;
        if (ox > 0.0f && oy > 0.0f) {   // off a corner
            float l = sqrtf(ox * ox + oy * oy);
            d = r - l;
            if (d <= best || l < 1e-6f) continue;
            *nx = (dx < 0.0f ? -ox : ox) / l;
            *ny = (dy < 0.0f ? -oy : oy) / l;
        } else {
            d = r - (ox > oy ? ox : oy);
            if (d <= best) continue;
            *nx = ox > oy ? (dx < 0.0f ? -1.0f : 1.0f) : 0.0f;
            *ny = ox > oy ? 0.0f : (dy < 0.0f ? -1.0f : 1.0f);
        }
        best = d;
    }
    return best;
}

// Outline of the boxes: least x, most x, least y, most y.
static void outline(const CcBox *b, int n, float *e) {
    int i;
    e[0] = e[2] = 1e9f;
    e[1] = e[3] = -1e9f;
    for (i = 0; i < n; i++) {
        e[0] = fminf(e[0], b[i].cx - b[i].hw);
        e[1] = fmaxf(e[1], b[i].cx + b[i].hw);
        e[2] = fminf(e[2], b[i].cy - b[i].hh);
        e[3] = fmaxf(e[3], b[i].cy + b[i].hh);
    }
}

// The boxes within R of (x, y), copied out. Returns how many.
static int near_boxes(const CcBox *b, int n, float x, float y, float R, CcBox *out) {
    int i, k = 0;
    for (i = 0; i < n && k < HIT_NEAR; i++)
        if (fabsf(x - b[i].cx) < b[i].hw + R && fabsf(y - b[i].cy) < b[i].hh + R) out[k++] = b[i];
    return k;
}

static int can_push(const Craft *c) {
    return !c->remote && !c->parked && !c->onRails && !c->grounded && !c->evaHost;
}

// rp, vr: the piece's place and speed relative to the craft's com. Returns 1 if they touched.
static int piece_craft(Shard *s, Craft *c, const CcBox *b, int nb, Vec2d rp, Vec2d vr, double dt) {
    float half = 0.5f * (s->w > s->h ? s->w : s->h), r = 0.5f * (s->w < s->h ? s->w : s->h), nx = 0.0f, ny = 0.0f, dep = 0.0f;
    Vec2d ax = s->h > s->w ? v2d(-sin((double)s->rot), cos((double)s->rot)) : v2d(cos((double)s->rot), sin((double)s->rot));
    Vec2d hit = { 0.0, 0.0 }, n, arm, u, J;
    double m = HIT_RHO * (double)(s->w * s->h), iM, iI, k = 0.0, vn, j, jt, den, rn;
    int steps = (int)ceil(v2d_len(vr) * dt / HIT_STEP), i, q;
    if (r < 0.05f) r = 0.05f;
    half = half > r ? half - r : 0.0f;
    if (m < 1.0) m = 1.0;
    if (steps < 1) steps = 1;
    if (steps > HIT_STEPS) steps = HIT_STEPS;
    for (i = 1; i <= steps && dep <= 0.0f; i++) {
        k = dt * (double)(steps - i) / (double)steps;
        for (q = -1; q <= 1; q++) {   // both ends and the middle of the piece
            Vec2d at = v2d_add(v2d_sub(rp, v2d_scale(vr, k)), v2d_scale(ax, (double)q * (double)half)), l;
            float x = 0.0f, y = 0.0f, d;
            l = v2d_rot(at, -c->rot);
            d = spot_hit(b, nb, (float)l.x, (float)l.y, r, &x, &y);
            if (d > dep) { dep = d; nx = x; ny = y; hit = at; }
        }
    }
    if (dep <= 0.0f) return 0;
    n = v2d_rot(v2d((double)nx, (double)ny), c->rot);
    arm = v2d_sub(hit, v2d_scale(n, (double)r));
    u = v2d_sub(vr, v2d(-c->angv * arm.y, c->angv * arm.x));
    vn = v2d_dot(u, n);
    iM = can_push(c) ? 1.0 / (double)c->mass : 0.0;
    iI = can_push(c) ? 1.0 / (double)c->inertia : 0.0;
    if (vn < 0.0) {
        Vec2d t = v2d_perp(n);
        double vt = v2d_dot(u, t);
        rn = v2d_cross(arm, n);
        den = 1.0 / m + iM + rn * rn * iI;
        j = -(1.0 + HIT_E) * vn / den;
        rn = v2d_cross(arm, t);
        jt = clampd(-vt / (1.0 / m + iM + rn * rn * iI), -HIT_MU * j, HIT_MU * j);
        J = v2d_add(v2d_scale(n, j), v2d_scale(t, jt));
        s->vel = v2d_add(s->vel, v2d_scale(J, 1.0 / m));
        s->angv = clampf(s->angv * 0.6f + (float)(jt / m / (0.5 * (double)half + (double)r)), -12.0f, 12.0f);
        c->vel = v2d_sub(c->vel, v2d_scale(J, iM));
        c->angv -= v2d_cross(arm, J) * iI;
    }
    s->rel = v2d_add(v2d_sub(s->rel, v2d_scale(vr, k)), v2d_scale(n, (double)dep));   // back to where it touched
    return 1;
}

void debris_hit_step(World *w, double dt) {
    static float ext[WORLD_MAX_CRAFTS][4];
    static CcBox nb[HIT_NEAR];
    uint8_t have[WORLD_MAX_CRAFTS] = { 0 };
    Vec2d bp = { 0.0, 0.0 }, bv = { 0.0, 0.0 };
    int i, ci, body = -1;
    for (i = 0; i < SHARD_MAX; i++) {
        Shard *s = &w->shards[i];
        Vec2d p, v;
        double reach;
        if (!s->alive || s->rest || s->life > SHARD_LIFE - HIT_AGE) continue;
        if (s->body != body) {
            body = s->body;
            bp = body_pos(body, w->time);
            bv = body_vel(body, w->time);
        }
        p = v2d_add(bp, s->rel);
        v = v2d_add(bv, s->vel);
        reach = HIT_REACH + (double)(s->w > s->h ? s->w : s->h);
        for (ci = 0; ci < WORLD_MAX_CRAFTS; ci++) {
            Craft *c = &w->crafts[ci];
            Vec2d rp, vr, l;
            const CcBox *b;
            float rad, R;
            int n;
            if (!c->alive || c->needSplit || c->soi != s->body || c->mass <= 0.0f || c->inertia <= 0.0f) continue;
            rp = v2d_sub(p, c->pos);
            vr = v2d_sub(v, c->vel);
            if (v2d_len(rp) > (double)c->halfExtent + reach + v2d_len(vr) * dt) continue;
            b = collide_craft_shared_boxes(w, ci, &n, &rad);
            if (!have[ci]) outline(b, n, ext[ci]);
            have[ci] = 1;
            l = v2d_rot(rp, -c->rot);
            R = 0.71f * (s->w > s->h ? s->w : s->h) + 0.1f + (float)(v2d_len(vr) * dt);
            if ((float)l.x < ext[ci][0] - R || (float)l.x > ext[ci][1] + R || (float)l.y < ext[ci][2] - R || (float)l.y > ext[ci][3] + R)
                continue;
            n = near_boxes(b, n, (float)l.x, (float)l.y, R, nb);
            if (n == 0) continue;
            if (piece_craft(s, c, nb, n, rp, vr, dt)) break;   // one craft per step
        }
    }
}
