// debris.c - see debris.h. Pieces are laid out where craftdraw_dep.c draws the panel segments /
// mast / dish / arm of the open part, so the break reads as the art coming apart.
#include <math.h>
#include <string.h>
#include "debris.h"
#include "atmo.h"
#include "bodies.h"
#include "terrain.h"

#define SHARD_FAR 30000.0    // m from the active craft: farther pieces are dropped
#define SHARD_E 0.3          // bounce
#define SHARD_REST_V 0.3     // m/s
#define SHARD_DRAG 0.025     // a = -k * rho * |v| * v
#define SCATTER_MIN 0.5f
#define SCATTER_MAX 1.9f

static unsigned s_seed = 2463534242u;
static float frand(void) {
    s_seed = s_seed * 1664525u + 1013904223u;
    return (float)(s_seed >> 8) * (1.0f / 16777216.0f);
}

static float smoothf(float e0, float e1, float v) {
    float t = clampf((v - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

int debris_part_shatters(const Part *p) {
    const PartDef *d = &g_parts[p->def];
    if (d->kind == PK_ANTENNA) return 1;
    return d->kind == PK_SOLAR && d->deployLen > 0.0f && d->deployLen * smoothf(0.0f, 1.0f, p->anim) >= 0.04f;
}

int debris_count(const World *w) {
    int i, n = 0;
    for (i = 0; i < SHARD_MAX; i++) n += w->shards[i].alive;
    return n;
}

void debris_clear(World *w) { memset(w->shards, 0, sizeof w->shards); }

Vec2d debris_world_pos(const Shard *s, double t) { return v2d_add(body_pos(s->body, t), s->rel); }

int debris_spawn(World *w, int body, Vec2d rel, Vec2d vel, int type, int def, int flip, int rows,
                 float wd, float ht, float rot, float angv) {
    int i, pick = 0;
    float oldest = 1e30f;
    Shard *s;
    for (i = 0; i < SHARD_MAX; i++) {
        if (!w->shards[i].alive) { pick = i; break; }
        if (w->shards[i].life < oldest) { oldest = w->shards[i].life; pick = i; }
    }
    s = &w->shards[pick];
    memset(s, 0, sizeof *s);
    s->alive = 1;
    s->type = (uint8_t)type;
    s->def = (uint8_t)def;
    s->flip = (uint8_t)flip;
    s->rows = (uint8_t)rows;
    s->body = (int8_t)body;
    s->w = wd;
    s->h = ht;
    s->rot = rot;
    s->angv = angv;
    s->life = SHARD_LIFE;
    s->rel = rel;
    s->vel = vel;
    return pick;
}

// One piece of craft c: local centre (lx, ly), size, extra rotation in the craft frame.
static void emit(World *w, const Craft *c, int type, int def, int flip, int rows, float lx, float ly,
                 float wd, float ht, float lrot, Vec2d from) {
    Vec2d wp = craft_local_to_world(c, v2f(lx, ly)), v = craft_point_vel(c, v2f(lx, ly)), out;
    Vec2d bp = body_pos(c->soi, w->time), bv = body_vel(c->soi, w->time);
    double sp = (double)(SCATTER_MIN + (SCATTER_MAX - SCATTER_MIN) * frand());
    float spin = (0.6f + 1.9f * frand()) * (frand() < 0.5f ? -1.0f : 1.0f);
    out = v2d_sub(wp, from);
    if (v2d_len2(out) < 1e-6) {
        double a = (double)frand() * SKY_TAU;
        out = v2d(cos(a), sin(a));
    }
    out = v2d_norm(out);
    out = v2d_rot(out, (double)(frand() - 0.5f) * 0.9);
    v = v2d_add(v2d_add(v, v2d_scale(out, sp)), c->shatterKick);
    debris_spawn(w, c->soi, v2d_sub(wp, bp), v2d_sub(v, bv), type, def, flip, rows, wd, ht,
                 (float)wrap_angle(c->rot + (double)lrot), spin);
}

static int solar_pieces(World *w, const Craft *c, const Part *p, Vec2d from) {
    const PartDef *d = &g_parts[p->def];
    float dir = p->flip ? -1.0f : 1.0f, L = d->deployLen * smoothf(0.0f, 1.0f, p->anim), pw, ph, x0;
    float sg = p->inv ? -1.0f : 1.0f;   // turned half of a docked craft: the array as built at (-x, -y), turned 180 degrees
    int n = (int)(d->deployLen + 0.5f), i;
    if (n < 1) n = 1;
    pw = L / (float)n;
    ph = d->h * 0.85f;
    x0 = sg * p->x + dir * d->w * 0.5f;
    for (i = 0; i < n; i++)
        emit(w, c, SH_PANEL, p->def, p->flip, 0, sg * (x0 + dir * pw * ((float)i + 0.5f)), p->y, pw, ph,
             p->inv ? 3.14159265f : 0.0f, from);
    return n;
}

// The pieces an antenna is drawn from, in the craft frame (also its collision boxes). Returns 1..3.
static int antenna_geom_up(const Part *p, PieceGeom out[3]) {
    const PartDef *d = &g_parts[p->def];
    float dir = p->flip ? -1.0f : 1.0f, top = p->y + d->h * 0.5f, bot = p->y - d->h * 0.5f;
    float e = smoothf(0.0f, 1.0f, p->anim), e1 = smoothf(0.0f, 0.6f, p->anim);
    float e2 = smoothf(0.45f, 1.0f, p->anim);
    PieceGeom g0 = { SH_BODY, 0, p->x, p->y, d->w, d->h, 0.0f };
    if (p->anim <= 0.001f) {   // folded: the whole body snaps off at its foot
        out[0] = g0;
        return 1;
    }
    if (p->def == P_ANT_WHIP) {
        float mh = d->deployLen * e + 0.05f;
        PieceGeom m = { SH_WHIP_MAST, 0, p->x + dir * 0.015f, top - 0.12f + mh * 0.5f, 0.12f, mh, 0.0f };
        out[0] = m;
        out[1] = g0;
        return 2;
    }
    if (p->def == P_ANT_DISH) {
        float a = 1.5708f - 0.85f * e1, L = 0.24f + (d->deployLen - 0.24f) * e1, hy = bot + 0.2f;
        float tx = p->x + dir * cosf(a) * L, ty = hy + sinf(a) * L;
        float hw = 1.2f * (0.22f + 0.78f * e2), hh = 0.55f * (0.7f + 0.3f * e2), al = L + 0.05f;
        PieceGeom dish = { SH_DISH, 0, tx, ty - 0.03f + hh * 0.5f, hw, hh, 0.0f };
        PieceGeom arm = { SH_DISH_ARM, 0, p->x + dir * cosf(a) * al * 0.5f, hy + sinf(a) * al * 0.5f, al, 0.14f, dir * a };
        PieceGeom base = { SH_BODY, 1, p->x, bot + d->h * 0.25f, d->w, d->h * 0.5f, 0.0f };
        out[0] = dish;
        out[1] = arm;
        out[2] = base;
        return 3;
    }
    {   // tower
        float mh = 0.45f + (d->deployLen - 0.45f) * e1, my = bot + 0.26f;
        float hw = 2.2f * (0.16f + 0.84f * e2), hh = 0.9f * (0.75f + 0.25f * e2);
        PieceGeom mast = { SH_TOWER_MAST, 0, p->x, my + mh * 0.5f, 0.3f, mh, 0.0f };
        PieceGeom dish = { SH_TOWER_DISH, 0, p->x, my + mh - 0.05f + hh * 0.5f, hw, hh, 0.0f };
        PieceGeom base = { SH_BODY, 2, p->x, bot + d->h * 0.125f, d->w, d->h * 0.25f, 0.0f };
        out[0] = mast;
        out[1] = dish;
        out[2] = base;
        return 3;
    }
}

int debris_antenna_geom(const Part *p, PieceGeom out[3]) {
    Part q;
    int n, i;
    if (!p->inv) return antenna_geom_up(p, out);
    q = *p;   // turned half of a docked craft: the antenna as built at (-x, -y), every piece turned 180 degrees about the origin
    q.x = -p->x;
    q.y = -p->y;
    q.inv = 0;
    n = antenna_geom_up(&q, out);
    for (i = 0; i < n; i++) {
        out[i].x = -out[i].x;
        out[i].y = -out[i].y;
        out[i].rot += 3.14159265f;
    }
    return n;
}

static int antenna_pieces(World *w, const Craft *c, const Part *p, Vec2d from) {
    PieceGeom g[3];
    int i, n = debris_antenna_geom(p, g);
    for (i = 0; i < n; i++)
        emit(w, c, g[i].type, p->def, p->flip, g[i].rows, g[i].x, g[i].y, g[i].w, g[i].h, g[i].rot, from);
    return n;
}

// Turn the first EV_EXPLODE / EV_BURNUP of this craft and part into EV_SHATTER.
static void convert_event(World *w, int ci, int def) {
    int i;
    for (i = 0; i < w->nevents; i++) {
        WorldEvent *e = &w->events[i];
        if ((e->type == EV_EXPLODE || e->type == EV_BURNUP) && e->craft == ci && e->part == def) {
            e->type = EV_SHATTER;
            return;
        }
    }
}

int debris_shatter(World *w, int ci) {
    Craft *c = &w->crafts[ci];
    int i, n = 0;
    if (c->kind == CRAFT_ASTRONAUT) return 0;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        Vec2d from;
        if (!(p->state & PS_DESTROYED) || !debris_part_shatters(p)) continue;
        from = craft_local_to_world(c, v2f(p->x, p->y));   // pieces leave away from the part's centre
        n += d->kind == PK_SOLAR ? solar_pieces(w, c, p, from) : antenna_pieces(w, c, p, from);
        convert_event(w, ci, p->def);
    }
    if (n > 0) c->shatterKick = v2d(0.0, 0.0);
    return n;
}

static void step_one(Shard *s, double dt) {
    const Body *b = &g_bodies[s->body];
    double R = v2d_len(s->rel), R3, rho, sp, ang, hgt, slope = 0.0, G, pen, rs, vn, sea;
    Vec2d e, t, n, a;
    if (R < 1.0) { s->alive = 0; return; }
    R3 = R * R * R;
    a = v2d_scale(s->rel, -b->gm / R3);
    rho = atmo_density(s->body, R - b->radius);
    sp = v2d_len(s->vel);
    if (rho > 0.0) a = v2d_sub(a, v2d_scale(s->vel, SHARD_DRAG * rho * sp));
    s->vel = v2d_add(s->vel, v2d_scale(a, dt));
    s->rel = v2d_add(s->rel, v2d_scale(s->vel, dt));
    s->rot = (float)wrap_angle((double)s->rot + (double)s->angv * dt);
    R = v2d_len(s->rel);
    if (!b->hasSurface) {
        if (R < b->radius) s->alive = 0;
        return;
    }
    e = v2d_scale(s->rel, 1.0 / R);
    t = v2d_perp(e);
    ang = atan2(s->rel.y, s->rel.x);
    hgt = terrain_height_slope(s->body, ang, &slope);
    sea = terrain_surface(s->body, ang);
    if (sea > hgt) { hgt = sea; slope = 0.0; }
    G = b->radius + hgt;
    rs = 0.5 * (double)(s->w < s->h ? s->w : s->h);
    if (rs < 0.04) rs = 0.04;
    pen = G + rs - R;
    if (pen <= 0.0) return;
    n = v2d_norm(v2d_sub(e, v2d_scale(t, slope / G)));
    s->rel = v2d_add(s->rel, v2d_scale(e, pen));
    vn = v2d_dot(s->vel, n);
    if (vn < 0.0) {
        double rest = -vn < 1.0 ? 0.0 : SHARD_E;
        Vec2d vt = v2d_sub(s->vel, v2d_scale(n, vn));
        s->vel = v2d_add(v2d_scale(vt, 0.75), v2d_scale(n, -vn * rest));
        s->angv *= 0.6f;
        s->angv += (float)(v2d_dot(vt, v2d_perp(n)) * 0.2 / (rs > 0.1 ? rs : 0.1));
    }
    if (v2d_len(s->vel) < SHARD_REST_V) {   // lie down along the ground and stay
        double up = atan2(e.y, e.x) - SKY_PI * 0.5, goal = up + (s->h > s->w ? SKY_PI * 0.5 : 0.0), d;
        d = wrap_angle(goal - (double)s->rot);
        d -= SKY_PI * floor(d / SKY_PI + 0.5);   // either end of the axis
        s->rot = (float)wrap_angle((double)s->rot + d);
        s->vel = v2d(0.0, 0.0);
        s->angv = 0.0f;
        s->rest = 1;
    }
}

void debris_step(World *w, double dt) {
    const Craft *a = (w->active >= 0 && w->active < WORLD_MAX_CRAFTS && w->crafts[w->active].alive)
                         ? &w->crafts[w->active] : NULL;
    int i;
    for (i = 0; i < SHARD_MAX; i++) {
        Shard *s = &w->shards[i];
        if (!s->alive) continue;
        s->life -= (float)dt;
        if (s->life <= 0.0f) { s->alive = 0; continue; }
        if (!s->rest) step_one(s, dt);
        if (s->alive && a && v2d_len(v2d_sub(debris_world_pos(s, w->time), a->pos)) > SHARD_FAR) s->alive = 0;
    }
}
