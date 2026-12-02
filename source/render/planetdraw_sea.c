// planetdraw_sea.c - Earth's sea in the flight view. The terrain arc (planetdraw_terrain.c)
// hands every span whose ground lies below sea level to pd_sea_span(): the water is drawn
// opaque behind the crafts (seabed -> surface, darker with depth) and remembered, then
// planetdraw_sea_front() lays it again, see-through, over the crafts (what sits under
// water looks under water) with a bright waterline on top.
#include "planetdraw_int.h"
#include "planetdraw.h"
#include "../gfx/draw.h"

#define SEA_MAX (PD_MAX_FINE + 2)

typedef struct {
    Vec2f p[4];        // seabed a, surface a, surface b, seabed b (a triangle: p[3] == p[2])
    float lit;
    Vec2f l0, l1;      // waterline segment (surface)
    Vec2f d0, d1;      // the same moved 1.3 px down
    int line;          // has a waterline (both ends at the surface)
} SeaSpan;

static SeaSpan s_sea[SEA_MAX];
static int s_nsea;

static const PdCol k_seaTop = { 34.0f, 96.0f, 142.0f };
static const PdCol k_seaDeep = { 10.0f, 34.0f, 66.0f };
static const PdCol k_line = { 176.0f, 214.0f, 232.0f };

void pd_sea_begin(void) { s_nsea = 0; }

static uint32_t deep_col(float depth, float lit, float alpha) {
    float k = depth / 60.0f;
    if (k > 1.0f) k = 1.0f;
    if (k < 0.0f) k = 0.0f;
    return pd_u32(pd_mul(pd_mix(k_seaTop, k_seaDeep, k), lit), alpha);
}

static void draw_span(const SeaSpan *s, float alpha, const float *depth) {
    uint32_t top = deep_col(0.0f, s->lit, alpha);
    pd_quad(s->p[0], deep_col(depth[0], s->lit, alpha), s->p[1], top, s->p[2], top, s->p[3],
            deep_col(depth[1], s->lit, alpha));
}

// One fine span a -> b of the terrain arc. ra / rb: ground radius, Rs: sea radius (m);
// ga / gb: ground screen points; sa / sb: screen points at sea level above them.
void pd_sea_span(const PdView *v, double ra, double rb, double Rs, Vec2f ga, Vec2f gb, Vec2f sa, Vec2f sb,
                 float lit) {
    SeaSpan *s;
    float depth[2];
    if ((ra >= Rs && rb >= Rs) || s_nsea >= SEA_MAX) return;
    s = &s_sea[s_nsea++];
    s->lit = lit;
    depth[0] = (float)(Rs - ra);
    depth[1] = (float)(Rs - rb);
    if (ra < Rs && rb < Rs) {          // under water all the way
        s->p[0] = ga; s->p[1] = sa; s->p[2] = sb; s->p[3] = gb;
        s->l0 = sa; s->l1 = sb;
    } else {                           // the coast: water ends where the ground meets sea level
        double t = (Rs - ra) / (rb - ra);
        Vec2f x = v2f(ga.x + (gb.x - ga.x) * (float)t, ga.y + (gb.y - ga.y) * (float)t);
        if (ra < Rs) { s->p[0] = ga; s->p[1] = sa; s->p[2] = x; s->p[3] = x; s->l0 = sa; s->l1 = x; depth[1] = 0.0f; }
        else         { s->p[0] = x; s->p[1] = x; s->p[2] = sb; s->p[3] = gb; s->l0 = x; s->l1 = sb; depth[0] = 0.0f; }
    }
    {   // the waterline: 1.3 px thick, pushed down along the screen normal of the segment
        float dx = s->l1.x - s->l0.x, dy = s->l1.y - s->l0.y, L = sqrtf(dx * dx + dy * dy);
        s->line = L > 1e-3f;
        if (s->line) {
            float nx = -dy / L * 1.3f, ny = dx / L * 1.3f;
            // "down" = towards the ground below: the side of the seabed point
            Vec2f g = s->p[0].x == s->p[1].x && s->p[0].y == s->p[1].y ? s->p[3] : s->p[0];
            if ((g.x - s->l0.x) * nx + (g.y - s->l0.y) * ny < 0.0f) { nx = -nx; ny = -ny; }
            s->d0 = v2f(s->l0.x + nx, s->l0.y + ny);
            s->d1 = v2f(s->l1.x + nx, s->l1.y + ny);
        }
    }
    (void)v;
    draw_span(s, 1.0f, depth);   // kept in s_sea for the front pass (one flat tint there)
}

void planetdraw_sea_front(void) {
    int i;
    for (i = 0; i < s_nsea; i++) {
        const SeaSpan *s = &s_sea[i];
        uint32_t c = pd_u32(pd_mul(k_seaTop, s->lit), 0.42f);
        pd_quad(s->p[0], c, s->p[1], c, s->p[2], c, s->p[3], c);
        if (s->line) {
            uint32_t lc = pd_u32(pd_mul(k_line, 0.35f + 0.65f * s->lit), 0.85f);
            pd_quad(s->l0, lc, s->l1, lc, s->d1, lc, s->d0, lc);
        }
    }
}
