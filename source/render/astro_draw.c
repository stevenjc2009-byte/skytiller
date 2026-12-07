// astro_draw.c - the astronaut's legs and far arm (astro_geom.c) behind the top of his sprite.
// About ten draw objects while he walks or floats; the plain one-object sprite when he stands still.
#include <math.h>
#include "astro_draw.h"
#include "astro_geom.h"
#include "../sim/bodies.h"

int cd_draw_astronaut(const CdCtx *x, const Part *p, uint32_t tint) {
    const Craft *c = x->c;
    AstroPose po;
    float pw = part_w(p), ph = part_h(p), kx = pw / ASTRO_SPR_W, ky = ph / ASTRO_SPR_H, phase = 0.0f, fall = 0.0f;
    float sgn = p->flip ? -1.0f : 1.0f;
    int spr = cd_part_sprite(p->def), mode, i;
    if ((x->flags & CD_LOCAL) || spr < 0 || ph * x->scale < ASTRO_MIN_PX) return 0;
    if (c->evaHost) return 0;   // on a ladder: the plain sprite
    mode = astro_mode(astro_on_ground(c->grounded, c->floating, c->altitude, ph * 0.5f), x->speed);
    if (mode == AS_STAND) return 0;
    if (c->soi >= 0 && c->soi < BODY_COUNT) {
        Vec2d r = v2d_sub(c->pos, body_pos(c->soi, x->t));
        double d = v2d_len(r);
        if (mode == AS_WALK) phase = astro_phase(atan2(r.y, r.x), d);
        else if (d > 1.0) {   // falling = going down towards the ground; round the planet (radial speed 0) he floats
            double vr = v2d_dot(x->airVel, v2d_scale(r, 1.0 / d));
            fall = astro_fall(vr);
        }
    }
    tint = cd_paint_tint(x, p, tint);   // the same colour as the plain sprite
    astro_pose(&po, mode, phase, fall);
    for (i = 0; i < po.n; i++) {
        const AstroShape *s = &po.s[i];
        uint8_t rgb[3];
        uint32_t col;
        Vec2f a, b;
        astro_rgb(s->col, rgb);
        col = cd_mul(RGB(rgb[0], rgb[1], rgb[2]), tint);
        a = cd_pt(x, p->x + sgn * (s->a - ASTRO_SPR_W * 0.5f) * kx, p->y + (ASTRO_SPR_H * 0.5f - s->b) * ky);
        if (s->circle) { draw_circle(a.x, a.y, s->t * kx * x->scale, col); continue; }
        b = cd_pt(x, p->x + sgn * (s->c - ASTRO_SPR_W * 0.5f) * kx, p->y + (ASTRO_SPR_H * 0.5f - s->d) * ky);
        draw_line(a.x, a.y, b.x, b.y, fmaxf(s->t * kx * x->scale, ASTRO_MIN_LINE_PX), col);
    }
    // the sprite's top rows over them: helmet, pack, torso and the arm painted on it
    cd_box_rows(x, spr, 0.0f, ASTRO_CUT / ASTRO_SPR_H, p->x, p->y + ph * 0.5f - po.bob * ky, pw, ph * ASTRO_CUT / ASTRO_SPR_H,
                0.5f, 0.0f, p->flip, tint, 0.0f);
    return 1;
}
