// planetdraw_pad.c - the Earth launch pad: concrete slab, flame grate and a
// steel lattice service tower, drawn from primitives in the pad's own frame
// (x = metres to the right along the ground, y = metres up).
#include "planetdraw_int.h"
#include "../gfx/draw.h"
#include "../sim/terrain.h"

typedef struct {
    const PdView *v;
    Vec2d o;      // pad centre, camera-relative (m)
    Vec2d up, rt; // unit vectors
} Pad;

static Vec2f pp(const Pad *p, double x, double y) {
    return pd_proj(p->v, v2d(p->o.x + p->rt.x * x + p->up.x * y, p->o.y + p->rt.y * x + p->up.y * y));
}

static void box(const Pad *p, double x0, double y0, double x1, double y1, uint32_t top, uint32_t bot) {
    pd_quad(pp(p, x0, y1), top, pp(p, x1, y1), top, pp(p, x1, y0), bot, pp(p, x0, y0), bot);
}

static void beam(const Pad *p, double x0, double y0, double x1, double y1, float thickM, uint32_t c) {
    Vec2f a = pp(p, x0, y0), b = pp(p, x1, y1);
    float t = thickM * p->v->cam->scale;
    if (t < 1.0f) t = 1.0f;
    draw_line(a.x, a.y, b.x, b.y, t, c);
}

static void draw_one_pad(const PdView *v, Vec2d rel, int pad) {
    const Camera *cam = v->cam;
    double ang = terrain_pad_angle(pad), h = terrain_height(BODY_EARTH, ang);
    double r = g_bodies[BODY_EARTH].radius + h;
    Pad p;
    p.v = v;
    p.up = v2d(cos(ang), sin(ang));
    p.rt = v2d(p.up.y, -p.up.x);
    p.o = v2d(rel.x + p.up.x * r, rel.y + p.up.y * r);
    // Cheap cull: pad (about 40 m) on screen?
    {
        Vec2f c = pd_proj(v, p.o);
        float ext = 45.0f * cam->scale;
        if (ext < 3.0f) return;
        if (c.x + ext < 0.0f || c.x - ext > v->sw || c.y + ext < 0.0f || c.y - ext > v->sh + ext) return;
    }
    // Concrete apron flush with the ground, darker toward its base.
    box(&p, -16.0, -1.6, 16.0, 0.0, RGB(168, 167, 162), RGB(112, 111, 108));
    box(&p, -16.0, -0.12, 16.0, 0.0, RGB(190, 189, 184), RGB(168, 167, 162));
    // Flame grate under the rocket and two deflector edges.
    box(&p, -2.6, -0.7, 2.6, -0.02, RGB(58, 58, 60), RGB(36, 36, 38));
    box(&p, -3.0, -0.18, -2.6, 0.0, RGB(130, 130, 128), RGB(96, 96, 94));
    box(&p, 2.6, -0.18, 3.0, 0.0, RGB(130, 130, 128), RGB(96, 96, 94));
    if (cam->scale > 4.0f) {
        for (int i = -4; i <= 4; i++)
            beam(&p, i * 0.55, -0.68, i * 0.55, -0.05, 0.08f, RGB(78, 78, 80));
    }
    // Service tower: two legs, X bracing per 3 m section, platforms, arm.
    {
        const double x0 = 8.0, x1 = 10.4, top = 33.0;
        uint32_t legC = RGB(92, 96, 102), brC = RGB(118, 122, 128), hiC = RGB(150, 154, 160);
        box(&p, x0 - 0.6, 0.0, x1 + 0.6, 0.5, RGB(120, 120, 118), RGB(90, 90, 88));  // footing
        beam(&p, x0, 0.4, x0, top, 0.35f, legC);
        beam(&p, x1, 0.4, x1, top, 0.35f, legC);
        beam(&p, x0 + 0.06, 0.4, x0 + 0.06, top, 0.1f, hiC);
        if (cam->scale > 0.9f) {
            for (double y = 0.5; y + 3.0 <= top + 0.01; y += 3.0) {
                beam(&p, x0, y, x1, y + 3.0, 0.12f, brC);
                beam(&p, x1, y, x0, y + 3.0, 0.12f, brC);
                beam(&p, x0, y, x1, y, 0.14f, legC);
            }
        } else {
            box(&p, x0, 0.4, x1, top, RGBA(110, 114, 120, 200), RGBA(90, 94, 100, 200));
        }
        box(&p, x0 - 0.5, top, x1 + 0.5, top + 0.5, RGB(120, 124, 130), RGB(82, 86, 92));
        // Swing arm reaching toward the rocket, and a lightning mast.
        beam(&p, x0, 24.0, 2.2, 24.0, 0.3f, legC);
        beam(&p, x0, 22.6, 4.6, 24.0, 0.12f, brC);
        box(&p, 1.9, 23.6, 2.5, 24.5, RGB(150, 154, 160), RGB(110, 114, 120));
        beam(&p, (x0 + x1) * 0.5, top + 0.5, (x0 + x1) * 0.5, top + 7.0, 0.12f, brC);
        if (cam->scale > 2.0f) {
            // warning light on the mast top
            Vec2f l = pp(&p, (x0 + x1) * 0.5, top + 7.1);
            float s = 0.22f * cam->scale;
            draw_rect(l.x - s, l.y - s, 2.0f * s, 2.0f * s, RGB(230, 60, 40));
        }
    }
    // Low propellant tanks and a service hut on the other side.
    box(&p, -26.0, 0.0, -20.0, 3.2, RGB(214, 216, 220), RGB(150, 152, 156));
    box(&p, -26.0, 3.2, -20.0, 3.6, RGB(170, 172, 176), RGB(150, 152, 156));
    box(&p, -33.0, 0.0, -28.0, 2.6, RGB(150, 146, 138), RGB(112, 108, 102));
}

void pd_draw_pad(const PdView *v, Vec2d rel) {
    for (int pad = 0; pad < terrain_pads(); pad++) draw_one_pad(v, rel, pad);
}
