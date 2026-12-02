// craftdraw_dev.c - deployables: parachutes (lid pop, line pay-out, flapping streamer,
// canopy bloom, pendulum sway in the airflow, ground collapse, torn-off ghost),
// landing legs (housing, strut, foot). Fairing shells: craftdraw_shell.c.
#include <string.h>
#include "craftdraw_int.h"
#include "../core/mathx.h"
#include "../platform/log.h"
#include "../platform/timing.h"
#include "../sim/bodies.h"
#include "../sim/world.h"

// draw_sprite rotation (clockwise) that turns the sprite's screen-up toward d.
static float up_to(Vec2f d) { return atan2f(d.x, -d.y); }

static uint32_t a_tint(const CdCtx *x, float a) { return cd_rgba(255, 255, 255, a * x->alpha); }

// ---- parachutes -------------------------------------------------------------
// Render-only state per deployed chute (Craft and the save format do not change),
// keyed by craft uid + the part's local position (part indices shift when parts go).
// Everything runs on world time, so a paused game freezes the cloth and a replay
// draws the same frames. Stages (dep = seconds since the chute was first seen open):
//   0.00-0.90 s  the canister lid pops off and tumbles away (fading)
//   0.03-0.55 s  rigging lines pay out, dragging the packed streamer out
//   0.35-1.40 s  the streamer unfurls (narrow, flapping) - the semi-open chute
//   full deploy  canopy blooms (from >= 0.55 s) with an overshoot, settles, lines go taut
// The canopy direction is a damped pendulum (world angle) pulled toward the side
// opposite the air-relative velocity (+ a small "up" bias so a slow chute stands over
// the craft), with deterministic gusts and a breathing / fluttering edge on top.
// On the ground it deflates and falls over to one side; a torn-off chute (staging.c
// rips it by dynamic pressure, the part is deleted) leaves a crumpling ghost.
#define CH_SLOTS 32
#define CH_GHOSTS 8
#define CH_COLLAPSE_S 1.6f   // s for a landed canopy to deflate and fall over
#define CH_GHOST_S 2.6f      // s a torn-off canopy stays visible
#define CH_PI 3.14159265f
#define CH_OPEN_S 1.5f      // s per sim opening phase (CHUTE_OPEN_TIME in sim/simint.h)

typedef struct {
    int used, uid, full, drogue;
    float lx, ly;            // part local position (key)
    uint32_t frame;          // timing_frame() when last drawn
    double t;                // world time when last updated
    float dep, fullAt;       // s since first seen open; dep when full deploy began (-1 = not yet)
    float th, om;            // canopy direction (world angle, rad) and its rate
    float fold, side;        // 0 flying .. 1 deflated on the ground; side it falls to (+1/-1)
    float ph;                // per-chute phase for gusts / flutter
    Vec2d top, rel, up;      // last canopy rim centre (world), air-relative velocity, local vertical
    float w, h;              // last canopy width / dome height (m)
    int soi;
} ChuteSt;

typedef struct {
    int used, uid, soi, full, drogue;
    uint32_t frame0;
    double t0;
    Vec2d top, rel, up, body0;
    float th, w, h, spin;
} ChuteGhost;

static ChuteSt s_ch[CH_SLOTS];
static ChuteGhost s_gh[CH_GHOSTS];
static uint32_t s_ghFrame = 0xffffffffu;

static float ch_wrap(float a) {
    a = fmodf(a + CH_PI, 2.0f * CH_PI);
    return (a < 0.0f ? a + 2.0f * CH_PI : a) - CH_PI;
}
// sin(2 pi hz t + ph) without float precision loss at large world times.
static float ch_osc(double t, double hz, float ph) {
    double c = t * hz;
    return sinf(2.0f * CH_PI * (float)(c - floor(c)) + ph);
}
static float ch_smooth(float e0, float e1, float v) {
    float u = clampf((v - e0) / (e1 - e0), 0.0f, 1.0f);
    return u * u * (3.0f - 2.0f * u);
}
// World angle -> unit screen direction (y down).
static Vec2f ch_sdir(const Camera *cam, float th) {
    float c = cosf(th), s = sinf(th), cr = cosf(cam->rot), sr = sinf(cam->rot);
    return v2f(c * cr + s * sr, -(-c * sr + s * cr));
}
static Vec2d ch_up(const Craft *c, double t) {
    Vec2d r = v2d_sub(c->pos, body_pos(c->soi, t));
    double n = v2d_len(r);
    return n > 1.0 ? v2d_scale(r, 1.0 / n) : v2d(0.0, 1.0);
}

// Find (or start) the state of chute p on craft c.
static ChuteSt *ch_state(const CdCtx *x, const Part *p, int *fresh) {
    const Craft *c = x->c;
    ChuteSt *spare = &s_ch[0];
    int i;
    for (i = 0; i < CH_SLOTS; i++) {
        ChuteSt *s = &s_ch[i];
        if (s->used && s->uid == c->uid && fabsf(s->lx - p->x) < 0.05f && fabsf(s->ly - p->y) < 0.05f) {
            *fresh = 0;
            return s;
        }
        if (!s->used || (spare->used && s->frame < spare->frame)) spare = s;
    }
    memset(spare, 0, sizeof *spare);
    spare->used = 1;
    spare->uid = c->uid;
    spare->lx = p->x;
    spare->ly = p->y;
    spare->fullAt = -1.0f;
    spare->side = (c->uid & 1) ? -1.0f : 1.0f;
    spare->ph = fmodf((float)c->uid * 1.618f + p->x * 3.1f + p->y * 1.7f, 2.0f * CH_PI);
    *fresh = 1;
    return spare;
}

// Lid of the canister popping off: a small light quad with an orange band, tumbling.
static void ch_lid(const CdCtx *x, const PartDef *d, Vec2f anc, Vec2f dir, float tau) {
    float s = x->scale, dist = (0.09f + 9.0f * tau) * s, side = 1.6f * tau * tau * s;
    float a = 1.0f - ch_smooth(0.45f, 0.9f, tau), spin = 9.0f * tau;
    float hw = 0.5f * d->topW * s, hh = 0.09f * s, cs = cosf(spin), sn = sinf(spin);
    Vec2f rv = v2f(-dir.y, dir.x), c = v2f(anc.x + dir.x * dist + rv.x * side, anc.y + dir.y * dist + rv.y * side);
    Vec2f u = v2f(cs * rv.x - sn * dir.x, cs * rv.y - sn * dir.y), v = v2f(sn * rv.x + cs * dir.x, sn * rv.y + cs * dir.y);
    uint32_t body = cd_rgba(226, 229, 233, a * x->alpha), band = d->drogue ? cd_rgba(52, 58, 70, a * x->alpha)
                                                                              : cd_rgba(236, 116, 40, a * x->alpha);
    if (a <= 0.02f || hw < 0.7f) return;
    Vec2f p0 = v2f(c.x - u.x * hw - v.x * hh, c.y - u.y * hw - v.y * hh), p1 = v2f(c.x + u.x * hw - v.x * hh, c.y + u.y * hw - v.y * hh);
    Vec2f p2 = v2f(c.x + u.x * hw + v.x * hh, c.y + u.y * hw + v.y * hh), p3 = v2f(c.x - u.x * hw + v.x * hh, c.y - u.y * hw + v.y * hh);
    draw_tri(p0.x, p0.y, p1.x, p1.y, p2.x, p2.y, body);
    draw_tri(p0.x, p0.y, p2.x, p2.y, p3.x, p3.y, body);
    draw_line(p0.x + v.x * hh * 0.4f, p0.y + v.y * hh * 0.4f, p1.x + v.x * hh * 0.4f, p1.y + v.y * hh * 0.4f,
              hh * 0.6f < 1.0f ? 1.0f : hh * 0.6f, band);
}

// Rigging lines from the anchor to n points on the rim; sag (px) bends them toward `down`.
static void ch_lines(const CdCtx *x, Vec2f anc, Vec2f rimC, Vec2f rv, float hw, float sag, Vec2f down,
                     float flut, float a) {
    static const float off[6] = { -1.0f, -0.62f, -0.22f, 0.22f, 0.62f, 1.0f };
    uint32_t col = cd_rgba(215, 220, 226, 0.85f * a * x->alpha);
    float th = 0.035f * x->scale;
    int k;
    if (th < 1.0f) th = 1.0f;
    if (th > 2.0f) th = 2.0f;
    for (k = 0; k < 6; k++) {
        float f = off[k] * (1.0f + flut * ch_osc(x->t, 1.16, 1.7f * (float)k));
        Vec2f e = v2f(rimC.x + rv.x * hw * f, rimC.y + rv.y * hw * f);
        if (sag > 0.5f) {
            Vec2f m = v2f((anc.x + e.x) * 0.5f + down.x * sag, (anc.y + e.y) * 0.5f + down.y * sag);
            draw_line(anc.x, anc.y, m.x, m.y, th, col);
            draw_line(m.x, m.y, e.x, e.y, th, col);
        } else {
            draw_line(anc.x, anc.y, e.x, e.y, th, col);
        }
    }
}

// Full canopy (gore dome sprite) with its rim centre at rimC, opening up the screen
// direction dir; w / h in metres (dome width / height).
static void ch_dome(const CdCtx *x, Vec2f rimC, Vec2f dir, float w, float h, float a, int drogue) {
    if (drogue) {   // conical ribbon canopy: 64 x 48, rim row 42
        float dx = w * x->scale / 63.0f, dy = h * x->scale / 41.0f;
        if (dx * 63.0f < 1.0f || a <= 0.02f) return;
        draw_sprite(SHEET_FX, SPR_FX_DROGUE_FULL, rimC.x, rimC.y, 0.5f, 42.0f / 48.0f, up_to(dir), dx, dy,
                    a_tint(x, a), false);
        return;
    }
    float kx = w * x->scale / 80.0f, ky = h * x->scale / 33.0f;
    if (kx * 80.0f < 1.0f || a <= 0.02f) return;
    draw_sprite(SHEET_FX, SPR_FX_CANOPY_FULL, rimC.x, rimC.y, 0.5f, 33.0f / 48.0f, up_to(dir), kx, ky,
                a_tint(x, a), false);
}

// Height (m) of a world point above the craft's lowest corner / foot along up: the
// ground under a landed craft.
static float ch_above_ground(const Craft *c, Vec2d pt, Vec2d up) {
    double lo = 1e30;
    int i, k;
    for (i = 0; i < c->nparts; i++) {
        const Part *q = &c->parts[i];
        float cx, cy, w, h;
        Vec2d v;
        if (q->state & PS_DESTROYED) continue;
        part_rect(q, &cx, &cy, &w, &h);
        for (k = 0; k < 5; k++) {
            Vec2f l = k < 4 ? v2f(cx + ((k & 1) ? 0.5f : -0.5f) * w, cy + ((k & 2) ? 0.5f : -0.5f) * h)
                            : part_leg_foot(q);
            v = craft_local_to_world(c, l);
            if (v.x * up.x + v.y * up.y < lo) lo = v.x * up.x + v.y * up.y;
        }
    }
    return lo > 1e29 ? 0.0f : fmaxf(0.0f, (float)(pt.x * up.x + pt.y * up.y - lo));
}

// Semi-open streamer (sprite has its own short lines; apex at the anchor).
static void ch_streamer(const CdCtx *x, Vec2f anc, Vec2f dir, float w, float len, float a, int drogue) {
    float kx = w * x->scale / 26.0f, ky = len * x->scale / 48.0f;
    if (kx * 26.0f < 0.7f || ky * 48.0f < 1.0f || a <= 0.02f) return;
    draw_sprite(SHEET_FX, drogue ? SPR_FX_DROGUE_SEMI : SPR_FX_CANOPY_SEMI, anc.x, anc.y, 0.5f, 47.2f / 48.0f, up_to(dir), kx, ky,
                a_tint(x, a), false);
}

// Swing / fold update for one chute (world time step from the last draw).
static void ch_update(const CdCtx *x, ChuteSt *e, int fresh, const Part *p, Vec2d up,
                      float *thTarget) {
    const Craft *c = x->c;
    double dtd = x->t - e->t;
    float dt = (float)dtd, spd = x->speed, thT, gust, w0, z, axis, lim, rel;
    int reset = fresh || dtd < 0.0 || dtd > 0.5;   // new, or time jumped (load, revert, other view)
    Vec2d trail = v2d_add(v2d_scale(x->airVel, -1.0), v2d_scale(up, 1.5));
    Vec2d horiz = v2d(-up.y, up.x);
    int full = (p->state & PS_CHUTE_FULL) != 0;
    thT = (float)atan2(trail.y, trail.x);
    gust = 0.05f * ch_osc(x->t, 0.10, e->ph) + 0.03f * ch_osc(x->t, 0.27, 2.1f * e->ph) +
           0.015f * ch_osc(x->t, 0.65, 0.7f * e->ph);
    thT += gust * clampf(spd / 6.0f, 0.3f, 1.0f);
    if (reset) {
        // Already-open chute seen for the first time (load, view change): skip the deploy.
        float a = clampf(p->anim, 0.0f, 1.0f) * CH_OPEN_S;
        {
            e->dep = full ? (a < 0.15f ? a : CH_OPEN_S + a) : a;
            e->fullAt = full ? e->dep - a : -1.0f;
            e->fold = (c->grounded && spd < 3.0f) ? 1.0f : 0.0f;
        }
        dt = 0.0f;
    }
    e->dep += dt;
    if (full && e->fullAt < 0.0f) e->fullAt = e->dep;
    // Ground: deflate and fall to one side (chosen when the fold starts).
    {
        int down = c->grounded && spd < 3.0f;
        if (down && e->fold <= 0.0f) {
            double sd = cos(e->th) * horiz.x + sin(e->th) * horiz.y;
            if (fabs(sd) > 0.05) e->side = sd > 0.0 ? 1.0f : -1.0f;
        }
        e->fold = clampf(e->fold + (down ? dt / CH_COLLAPSE_S : -dt / 0.8f), 0.0f, 1.0f);
    }
    if (e->fold > 0.0f) {
        float droop = 0.18f, f = ch_smooth(0.0f, 1.0f, e->fold);
        Vec2d lie = v2d_add(v2d_scale(horiz, (double)(e->side * cosf(droop))), v2d_scale(up, (double)-sinf(droop)));
        thT += ch_wrap((float)atan2(lie.y, lie.x) - thT) * f;
    }
    *thTarget = thT;
    // Keep the canopy out of the craft: a cone around the part's outward axis (craft frame).
    axis = CH_PI * 0.5f;
    lim = 1.75f;
    if (p->attach == ATT_SIDE_L || p->attach == ATT_SIDE_R) {
        axis += p->flip ? 0.6f : -0.6f;
        lim = 1.55f;
    }
    if (reset) { e->th = thT; e->om = 0.0f; }
    w0 = clampf(1.3f + 0.07f * spd, 1.5f, 5.0f);
    z = 0.22f + 0.5f * e->fold;
    while (dt > 0.0f) {
        float h = dt > 1.0f / 60.0f ? 1.0f / 60.0f : dt, dd = ch_wrap(e->th - thT);
        e->om += (-w0 * w0 * sinf(dd) - 2.0f * z * w0 * e->om) * h;
        e->th += e->om * h;
        dt -= h;
    }
    rel = ch_wrap(e->th - (float)c->rot - axis);
    if (rel > lim || rel < -lim) {
        float r2 = rel > 0.0f ? lim : -lim;
        e->th = ch_wrap((float)c->rot + axis + r2);
        if ((rel > 0.0f) == (e->om > 0.0f)) e->om = 0.0f;
    }
    e->th = ch_wrap(e->th);
    e->t = x->t;
    e->frame = timing_frame();
}

void cd_draw_canopy(const CdCtx *x, const Part *p) {
    const PartDef *d = &g_parts[p->def];
    const Craft *c = x->c;
    // A drogue is a small ribbon cone on long lines; a main is a wide dome.
    float fullW = d->drogue ? 0.5f * sqrtf(d->area) : clampf(0.75f * sqrtf(d->area > 1.0f ? d->area : 1.0f), 4.0f, 18.0f);
    float semiW = (d->drogue ? 0.4f : 0.25f) * fullW, L = (d->drogue ? 2.0f : 0.9f) * fullW, s = x->scale;
    double t = x->t;
    float dep, ab, thT = 0.0f, th, fold, fl, life;
    Vec2f anc = cd_pt(x, p->x, p->y + d->h * 0.5f), dir, down;
    Vec2d up = v2d(0.0, 1.0);
    ChuteSt tmp, *e = &tmp;
    int fresh = 1, full = (p->state & PS_CHUTE_FULL) != 0;
    if (x->flags & CD_LOCAL || c->soi < 0 || c->soi >= BODY_COUNT) {
        // Builder / no body: static, open straight up the craft, no state.
        memset(&tmp, 0, sizeof tmp);
        tmp.dep = 10.0f;
        tmp.fullAt = full ? 0.0f : -1.0f;
        tmp.th = (float)c->rot + CH_PI * 0.5f;
        dir = cd_dir(x, 0.0f, 1.0f);
    } else {
        up = ch_up(c, x->t);
        e = ch_state(x, p, &fresh);
        ch_update(x, e, fresh, p, up, &thT);
        dir = ch_sdir(x->cam, e->th);
    }
    dep = e->dep;
    fold = ch_smooth(0.0f, 1.0f, e->fold);
    fl = 1.0f - fold;
    life = 1.0f - 0.12f * fold;
    ab = (full && e->fullAt >= 0.0f) ? clampf((dep - fmaxf(e->fullAt, 0.55f)) / 1.1f, 0.0f, 1.0f) : 0.0f;
    // Flutter on top of the pendulum: semi streamer flaps, full canopy barely trembles.
    {
        float kf = ch_smooth(0.3f, 0.7f, ab);   // streamer flap blends into the canopy tremble
        th = e->th + fl * ((1.0f - kf) * (0.09f * ch_osc(t, 2.1, e->ph) + 0.04f * ch_osc(t, 5.3, 0.0f)) +
                           kf * 0.018f * ch_osc(t, 2.7, e->ph));
    }
    if (e != &tmp) dir = ch_sdir(x->cam, th);
    down = (e != &tmp) ? ch_sdir(x->cam, (float)atan2(-up.y, -up.x)) : v2f(0.0f, 1.0f);
    // 1) lid
    if (dep < 0.9f) ch_lid(x, d, anc, dir, dep);
    // 2-3) lines paying out with the packed streamer, which unfurls and flaps
    {
        float pay = ch_smooth(0.03f, 0.55f, dep), g = 0.16f + 0.84f * ch_smooth(0.35f, 1.4f, dep);
        float a = (1.0f - ch_smooth(0.0f, 0.3f, ab)) * life;
        float len = 1.85f * semiW * (0.08f + 0.92f * pay) * (1.0f - 0.3f * fold);
        g *= 1.0f + (dep > 0.35f ? 0.15f : 0.05f) * ch_osc(t, 4.1, e->ph) * fl;
        if (a > 0.02f) ch_streamer(x, anc, dir, semiW * g * (1.0f - 0.4f * fold), len, a, d->drogue);
    }
    // 4) full canopy: bloom with overshoot, breathing, lines taut (slack once down)
    if (ab > 0.0f) {
        float fb = 1.0f - expf(-5.5f * ab) * cosf(8.5f * ab), br = ch_osc(t, 0.8, e->ph);
        float w = semiW + (fullW - semiW) * fb, r, l, a = ch_smooth(0.0f, 0.1f, ab) * life;
        r = (d->drogue ? 0.62f : 0.42f) * (1.0f + (d->drogue ? 0.5f : 1.2f) * (1.0f - clampf(fb, 0.0f, 1.0f))) - 0.6f * fmaxf(0.0f, fb - 1.0f);
        l = (1.2f * semiW + (L - 1.2f * semiW) * ch_smooth(0.0f, 0.6f, ab)) * (1.0f - 0.25f * fold);
        w *= (1.0f + 0.03f * br * fl) * (1.0f - 0.55f * fold);
        r *= (1.0f - 0.06f * br * fl) * (1.0f - 0.65f * fold);
        {
            Vec2f rimC = v2f(anc.x + dir.x * l * s, anc.y + dir.y * l * s), dd = dir;
            if (fold > 0.0f && e != &tmp) {
                // Down: the deflated canopy settles onto the ground as a flat heap, mouth up.
                Vec2d aw = craft_local_to_world(c, v2f(p->x, p->y + d->h * 0.5f));
                Vec2d rw = v2d_add(aw, v2d_scale(v2d(cos(e->th), sin(e->th)), (double)l));
                float hg = ch_above_ground(c, rw, up) * fold;
                Vec2f upS = v2f(-down.x, -down.y);
                rimC = v2f(rimC.x + down.x * hg * s, rimC.y + down.y * hg * s);
                dd = v2f(dir.x + (upS.x - dir.x) * fold, dir.y + (upS.y - dir.y) * fold);
                {
                    float n = sqrtf(dd.x * dd.x + dd.y * dd.y);
                    dd = n > 1e-3f ? v2f(dd.x / n, dd.y / n) : upS;
                }
            }
            if (l * s > 3.0f)
                ch_lines(x, anc, rimC, v2f(-dd.y, dd.x), 0.494f * w * s, fold * 0.12f * l * s, down, 0.03f * fl, a);
            ch_dome(x, rimC, dd, w, w * r, a, d->drogue);
        }
        if (e != &tmp) {
            Vec2d aw = craft_local_to_world(c, v2f(p->x, p->y + d->h * 0.5f));
            e->top = v2d_add(aw, v2d_scale(v2d(cos(e->th), sin(e->th)), (double)l));
            e->w = w;
            e->h = w * r;
        }
    } else if (e != &tmp) {
        Vec2d aw = craft_local_to_world(c, v2f(p->x, p->y + d->h * 0.5f));
        e->top = v2d_add(aw, v2d_scale(v2d(cos(e->th), sin(e->th)), (double)(1.2f * semiW)));
        e->w = semiW;
        e->h = 1.85f * semiW;
    }
    if (e != &tmp) {
        e->full = ab > 0.3f;
        e->drogue = d->drogue;
        e->rel = x->airVel;
        e->up = up;
        e->soi = c->soi;
#ifdef AUTOTEST
        if (timing_frame() % 20 == 0) {
            Vec2d av = x->airVel;
            double n = v2d_len(av), dot = n > 0.5 ? (cos(e->th) * av.x + sin(e->th) * av.y) / n : 0.0;
            Vec2d sv = v2d_rot(av, -(double)x->cam->rot);
            Vec2f sa = n > 0.5 ? v2f((float)(sv.x / n), (float)(-sv.y / n)) : v2f(0.0f, 0.0f);
            log_printf("chute: uid=%d full=%d dep=%.2f bloom=%.2f fold=%.2f air=%.1f dot=%.3f err=%.1fdeg "
                       "scr_canopy=(%.2f,%.2f) scr_air=(%.2f,%.2f)",
                       c->uid, full, (double)dep, (double)ab, (double)e->fold, n, dot,
                       (double)(ch_wrap(e->th - thT) * 57.2958f), (double)dir.x, (double)dir.y, (double)sa.x,
                       (double)sa.y);
        }
#endif
    }
}

// Torn-off canopy: drifts back with the air, crumples, tumbles and fades.
static void ch_draw_ghost(const CdCtx *x, const ChuteGhost *g) {
    const Camera *cam = x->cam;
    float tau = (float)(x->t - g->t0), k = 1.2f, s = x->scale;
    float a = (1.0f - ch_smooth(1.4f, CH_GHOST_S, tau)) * x->alpha, cr = ch_smooth(0.0f, 1.2f, tau);
    float th = g->th + g->spin * tau + 0.25f * sinf(9.0f * tau), w = g->w * (1.0f - 0.55f * cr);
    Vec2d pos = v2d_add(g->top, v2d_scale(g->rel, (double)((1.0f - expf(-k * tau)) / k)));
    Vec2f sc, dir, rv;
    pos = v2d_add(pos, v2d_scale(g->up, (double)(-5.0f * tau)));
    pos = v2d_add(pos, v2d_sub(body_pos(g->soi, x->t), g->body0));
    sc = camera_to_screen(cam, pos);
    if (sc.x < -120.0f || sc.x > 520.0f || sc.y < -120.0f || sc.y > 360.0f || a <= 0.02f) return;
    dir = ch_sdir(cam, th);
    rv = v2f(-dir.y, dir.x);
    if (g->full) {
        float hw = 0.494f * w * s, ll = 0.35f * g->w * s;
        uint32_t col = cd_rgba(215, 220, 226, 0.7f * a);
        int i;
        for (i = 0; i < 4; i++) {   // cut lines trailing loose behind the mouth
            float f = -1.0f + 0.667f * (float)i, wv = 0.12f * ll * sinf(6.0f * tau + 1.3f * (float)i);
            Vec2f r0 = v2f(sc.x + rv.x * hw * f, sc.y + rv.y * hw * f);
            Vec2f e = v2f(sc.x - dir.x * ll + rv.x * (hw * f * 0.3f + wv), sc.y - dir.y * ll + rv.y * (hw * f * 0.3f + wv));
            draw_line(r0.x, r0.y, e.x, e.y, 1.0f, col);
        }
        ch_dome(x, sc, dir, w, g->h * (1.0f - 0.6f * cr) + 0.1f * w * sinf(7.0f * tau), a, g->drogue);
    } else {
        ch_streamer(x, v2f(sc.x - dir.x * g->h * 0.6f * s, sc.y - dir.y * g->h * 0.6f * s), dir,
                    w, g->h, a, g->drogue);
    }
}

// A ghost near a chute another craft drew in the last 2 frames: dropped (returns 1).
static int ch_ghost_split(ChuteGhost *g, uint32_t f) {
    int i;
    for (i = 0; i < CH_SLOTS; i++) {
        const ChuteSt *s = &s_ch[i];
        if (s->used && s->uid != g->uid && f - s->frame <= 2u && v2d_len(v2d_sub(s->top, g->top)) < 4.0) {
            g->used = 0;
#ifdef AUTOTEST
            log_printf("chute: ghost dropped (chute moved to another craft)");
#endif
            return 1;
        }
    }
    return 0;
}

void cd_chute_frame(const CdCtx *x) {
    const Craft *c = x->c;
    uint32_t f = timing_frame();
    int i, j;
    if ((x->flags & CD_LOCAL) || c->soi < 0 || c->soi >= BODY_COUNT) return;
    // Ghosts: drawn once per frame (with whichever craft comes first). For their first
    // 2 frames a chute of another craft at the same spot means it only moved there
    // (split), not a rip: the ghost is dropped.
    if (s_ghFrame != f) {
        s_ghFrame = f;
        for (j = 0; j < CH_GHOSTS; j++) {
            ChuteGhost *g = &s_gh[j];
            if (!g->used) continue;
            if (x->t < g->t0 || x->t - g->t0 > (double)CH_GHOST_S || f - g->frame0 > 600u) { g->used = 0; continue; }
            if (f - g->frame0 <= 2u && ch_ghost_split(g, f)) continue;
            ch_draw_ghost(x, g);
        }
    }
    // This craft's chutes not drawn this frame but drawn last frame: torn off / gone.
    for (i = 0; i < CH_SLOTS; i++) {
        ChuteSt *s = &s_ch[i];
        if (!s->used || s->uid != c->uid || s->frame == f) continue;
        if (s->frame + 1u == f && s->fold < 0.5f) {
            ChuteGhost *g = &s_gh[0];
            for (j = 0; j < CH_GHOSTS; j++)
                if (!s_gh[j].used || s_gh[j].t0 < g->t0) g = &s_gh[j];
            g->used = 1;
            g->uid = c->uid;
            g->soi = s->soi;
            g->full = s->full;
            g->drogue = s->drogue;
            g->frame0 = f;
            g->t0 = s->t;
            g->top = s->top;
            g->rel = x->airVel;   // moved with the craft until this step's rip
            g->up = s->up;
            g->body0 = body_pos(s->soi, s->t);
            g->th = s->th;
            g->w = s->w;
            g->h = s->h;
            g->spin = (s->uid & 1) ? 1.3f : -1.3f;
            if (!ch_ghost_split(g, f)) ch_draw_ghost(x, g);   // no blank frame at the rip
        }
#ifdef AUTOTEST
        log_printf("chute: gone uid=%d seen=%u now=%u fold=%.2f full=%d", s->uid, (unsigned)s->frame, (unsigned)f,
                   (double)s->fold, s->full);
#endif
        s->used = 0;
    }
}

// One-piece landing leg (2026-12-02): the part's own sprite, drawn upright when stowed, swung about its
// hinge so its foot-pad contact point lands on part_leg_foot (the point the sim puts on the ground).
void cd_draw_legs(const CdCtx *x, const Part *p, uint32_t tint) {
    const PartDef *d = &g_parts[p->def];
    Vec2f a = cd_pt(x, part_leg_hinge(p).x, part_leg_hinge(p).y), f = part_leg_foot(p);
    Vec2f b = cd_pt(x, f.x, f.y);
    float dx = b.x - a.x, dy = b.y - a.y, k = x->scale / PARTS_PX_PER_M;
    int spr = cd_part_sprite(p->def);
    if (spr >= 0) {
        draw_sprite(SHEET_PARTS, spr, a.x, a.y, 0.5f, 1.0f - LEG_HINGE, atan2f(dx, -dy), k, k, tint, p->flip != 0);
    } else {
        float th = 0.15f * d->w / 0.4f * x->scale;
        draw_line(a.x, a.y, b.x, b.y, th < 1.0f ? 1.0f : th, cd_mul(RGB(150, 154, 160), tint));
    }
}
