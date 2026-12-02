// fx_sim.c - particle pool and emitters (pure logic, no citro2d; host-tested).
// Particles are stored relative to a body centre so smoke stays put over a
// planet moving at km/s around the Sun.
#include <string.h>
#include "fx_int.h"
#include "../core/limits.h"
#include "../core/mathx.h"
#include "../sim/bodies.h"
#include "../sim/atmo.h"
#include "../sim/parts.h"
#include "../sim/heat.h"
#include "../sim/terrain.h"

Particle g_fx[FX_MAX];
int g_fxLive;
static int s_hint;
static uint32_t s_seed = 0x2545F491u;
static float s_acc[WORLD_MAX_CRAFTS];   // smoke emission accumulators per craft

float fx_rand(void) {
    s_seed = s_seed * 1664525u + 1013904223u;
    return (float)(s_seed >> 8) * (1.0f / 16777216.0f);
}
float fx_rands(void) { return fx_rand() * 2.0f - 1.0f; }

void fx_clear(void) {
    for (int i = 0; i < FX_MAX; i++) g_fx[i].type = 255;
    g_fxLive = 0;
    s_hint = 0;
    memset(s_acc, 0, sizeof s_acc);
}

void fx_init(void) { fx_clear(); }

int fx_count(void) { return g_fxLive; }

Particle *fx_alloc(int type, int body, Vec2d rel, Vec2f vel, float life, float size0,
                   float size1, uint32_t col, float alpha) {
    Particle *p = NULL;
    int i;
    if (g_fxLive < FX_MAX) {
        for (i = 0; i < FX_MAX; i++) {
            int k = (s_hint + i) % FX_MAX;
            if (g_fx[k].type == 255) { p = &g_fx[k]; s_hint = (k + 1) % FX_MAX; break; }
        }
    }
    if (!p) {
        // Full: recycle the smoke particle nearest its end, else anything.
        limit_hit(LIM_FX, 1);   // counted and logged (limits_log_poll): effects are being lost
        float best = -1.0f, bestAny = -1.0f;
        Particle *any = &g_fx[0];
        for (i = 0; i < FX_MAX; i++) {
            float u = g_fx[i].age / (g_fx[i].life > 0.0f ? g_fx[i].life : 1.0f);
            if (g_fx[i].type == FXT_SMOKE && u > best) { best = u; p = &g_fx[i]; }
            if (u > bestAny) { bestAny = u; any = &g_fx[i]; }
        }
        if (!p) p = any;
    } else {
        g_fxLive++;
    }
    p->x = rel.x; p->y = rel.y;
    p->vx = vel.x; p->vy = vel.y;
    p->age = 0.0f;
    p->life = life > 0.01f ? life : 0.01f;
    p->size0 = size0; p->size1 = size1;
    p->drag = 0.0f;
    p->rot = fx_rand() * 6.2831853f;
    p->spin = fx_rands() * 0.6f;
    p->col = col;
    p->alpha = alpha;
    p->type = (uint8_t)type;
    p->body = (uint8_t)body;
    return p;
}

void fx_update(float dt) {
    for (int i = 0; i < FX_MAX; i++) {
        Particle *p = &g_fx[i];
        if (p->type == 255) continue;
        p->age += dt;
        if (p->age >= p->life) { p->type = 255; g_fxLive--; continue; }
        if (p->drag > 0.0f) {
            float k = 1.0f - p->drag * dt;
            if (k < 0.0f) k = 0.0f;
            p->vx *= k; p->vy *= k;
        }
        p->x += (double)(p->vx * dt);
        p->y += (double)(p->vy * dt);
        p->rot += p->spin * dt;
    }
}

// ---- spawning --------------------------------------------------------------
static Vec2d to_rel(int body, Vec2d worldPos, double t) { return v2d_sub(worldPos, body_pos(body, t)); }
static Vec2f to_vel(int body, Vec2d worldVel, double t) {
    Vec2d v = v2d_sub(worldVel, body_vel(body, t));
    return v2f((float)v.x, (float)v.y);
}

// `rel` moved along its radius onto the collision ground (terrain_surface: the sea on Earth);
// `up_only` leaves points that are already above the ground where they are.
static Vec2d to_ground(int body, Vec2d rel, int up_only) {
    double R = v2d_len(rel), g;
    if (!g_bodies[body].hasSurface || R <= 0.0) return rel;
    g = g_bodies[body].radius + terrain_surface(body, atan2(rel.y, rel.x));
    return (up_only && R >= g) ? rel : v2d_scale(rel, g / R);
}

void fx_spawn_sparks(int body, Vec2d worldPos, Vec2d worldVel, float speed, int n, double t) {
    Vec2d rel = to_rel(body, worldPos, t);
    Vec2f v = to_vel(body, worldVel, t);
    for (int i = 0; i < n; i++) {
        float a = fx_rand() * 6.2831853f, s = speed * (0.3f + 0.7f * fx_rand());
        Particle *p = fx_alloc(FXT_SPARK, body, rel, v2f(v.x + cosf(a) * s, v.y + sinf(a) * s),
                               0.4f + 0.6f * fx_rand(), 0.25f, 0.12f, FX_RGB(255, 200, 110), 1.0f);
        p->drag = 1.5f;
    }
}

void fx_spawn_puff(int body, Vec2d worldPos, Vec2d worldVel, float size, uint32_t col, int n, double t) {
    Vec2d rel = to_rel(body, worldPos, t);
    Vec2f v = to_vel(body, worldVel, t);
    for (int i = 0; i < n; i++) {
        float a = fx_rand() * 6.2831853f, s = size * (1.0f + 2.0f * fx_rand());
        Vec2d r = v2d(rel.x + (double)(cosf(a) * size * 0.3f), rel.y + (double)(sinf(a) * size * 0.3f));
        Particle *p = fx_alloc(FXT_PUFF, body, r, v2f(v.x + cosf(a) * s, v.y + sinf(a) * s),
                               1.0f + 1.2f * fx_rand(), size * 0.8f, size * (2.2f + fx_rand()), col, 0.55f);
        p->drag = 2.0f;
    }
}

// An impact explosion keeps none of the inward speed: fireball and smoke stay on the
// ground at the crash site instead of flying tens of metres into it.
static Vec2f off_ground(int body, Vec2d rel, Vec2f v, float size) {
    double R = v2d_len(rel), g, vr;
    if (!g_bodies[body].hasSurface || R <= 0.0) return v;
    g = g_bodies[body].radius + terrain_surface(body, atan2(rel.y, rel.x));
    if (R - g > (double)size * 4.0 + 2.0) return v;
    vr = ((double)v.x * rel.x + (double)v.y * rel.y) / R;
    if (vr >= 0.0) return v;
    return v2f(v.x - (float)(vr * rel.x / R), v.y - (float)(vr * rel.y / R));
}

void fx_spawn_explosion(int body, Vec2d worldPos, Vec2d worldVel, float size, double t) {
    Vec2d rel = to_ground(body, to_rel(body, worldPos, t), 1);
    Vec2f v = off_ground(body, rel, to_vel(body, worldVel, t), size);
    Vec2f slow = v2f(v.x * 0.3f, v.y * 0.3f);
    Particle *p;
    int i;
    if (size < 0.5f) size = 0.5f;
    p = fx_alloc(FXT_FLASH, body, rel, slow, 0.22f, size * 3.0f, size * 4.5f, FX_RGB(255, 244, 210), 1.0f);
    p->drag = 3.0f;
    p = fx_alloc(FXT_FIREBALL, body, rel, slow, 0.9f, size * 2.2f, size * 3.4f, FX_RGB(255, 255, 255), 1.0f);
    p->drag = 3.0f;
    p->spin = 0.0f;
    for (i = 0; i < 6; i++) {
        float a = fx_rand() * 6.2831853f, s = size * (0.8f + 1.6f * fx_rand());
        p = fx_alloc(FXT_BILLOW, body, rel, v2f(slow.x + cosf(a) * s, slow.y + sinf(a) * s),
                     3.0f + 2.5f * fx_rand(), size * 1.4f, size * (4.0f + 2.0f * fx_rand()),
                     FX_RGB(74, 68, 62), 0.75f);
        p->drag = 1.2f;
    }
    fx_spawn_sparks(body, v2d_add(body_pos(body, t), rel),
                    v2d_add(body_vel(body, t), v2d((double)slow.x, (double)slow.y)), size * 14.0f, 10, t);
}

// Body an event belongs to: its craft's SOI, else the body whose surface is nearest.
static int event_body(const World *w, const WorldEvent *e) {
    if (e->craft >= 0 && e->craft < WORLD_MAX_CRAFTS && w->crafts[e->craft].alive) {
        int s = w->crafts[e->craft].soi;
        if (s >= 0 && s < BODY_COUNT) return s;
    }
    int best = BODY_EARTH;
    double bd = 1e300;
    for (int b = 1; b < BODY_COUNT; b++) {
        double d = v2d_len(v2d_sub(e->pos, body_pos(b, w->time))) - g_bodies[b].radius;
        if (d < bd) { bd = d; best = b; }
    }
    return best;
}

static uint32_t rgb8(Rgb8 c) { return FX_RGB(c.r, c.g, c.b); }

void fx_on_events(const World *w) {
    for (int i = 0; i < w->nevents && i < WORLD_MAX_EVENTS; i++) {
        const WorldEvent *e = &w->events[i];
        double t = e->t;   // the event's own time: its world pos is where the body was then
        int b = event_body(w, e);
        float sz = e->size > 0.1f ? e->size : 1.5f;
        switch (e->type) {
        case EV_EXPLODE: fx_spawn_explosion(b, e->pos, e->vel, sz, t); break;
        case EV_SEPARATE: fx_spawn_puff(b, e->pos, e->vel, 0.9f, FX_RGB(226, 226, 222), 6, t); break;
        case EV_CHUTE_OPEN: fx_spawn_puff(b, e->pos, e->vel, 0.8f, FX_RGB(236, 228, 210), 3, t); break;
        case EV_CHUTE_CUT: fx_spawn_puff(b, e->pos, e->vel, 0.5f, FX_RGB(236, 228, 210), 2, t); break;
        case EV_CHUTE_RIP: fx_spawn_puff(b, e->pos, e->vel, 0.6f, FX_RGB(236, 228, 210), 2, t); break;
        case EV_BURNUP: {
            Particle *p = fx_alloc(FXT_FLASH, b, to_rel(b, e->pos, t), to_vel(b, e->vel, t), 0.3f,
                                   sz * 2.0f, sz * 3.0f, FX_RGB(255, 190, 120), 0.9f);
            p->drag = 2.0f;
            fx_spawn_sparks(b, e->pos, e->vel, 25.0f, 16, t);
            break;
        }
        case EV_LANDED:
            // The event is at the craft's centre of mass: kick the dust up from the ground below it.
            if (g_bodies[b].hasSurface) {
                Vec2d gr = to_ground(b, to_rel(b, e->pos, t), 0);
                int sea = terrain_sea_at(b, atan2(gr.y, gr.x));   // splashdown: white spray, not dust
                fx_spawn_puff(b, v2d_add(body_pos(b, t), gr), e->vel, 1.4f,
                              sea ? FX_RGB(226, 236, 242) : rgb8(g_bodies[b].surface), 8, t);
            }
            break;
        default: break;
        }
    }
}

// ---- continuous emitters ---------------------------------------------------
static int engine_burning(const Craft *c, const Part *p) {
    const PartDef *d = &g_parts[p->def];
    if ((p->state & (PS_DESTROYED | PS_FLAMEOUT)) || !(p->state & PS_ACTIVE)) return 0;
    if (d->kind == PK_SRB) return p->fuel > 0.0f;   // solid booster: full thrust until empty
    if (d->jetMach > 0.0f) return 0;                // jets: clean exhaust, no smoke trail
    return d->kind == PK_ENGINE && !d->ion && c->throttle > 0.01f && c->thrustNow > 0.0f;
}

static void emit_smoke(const World *w, int ci, const Craft *c, float dt) {
    int b = c->soi, n = 0, eng[8], i;
    Vec2d bp = body_pos(b, w->time);
    double h = v2d_len(v2d_sub(c->pos, bp)) - g_bodies[b].radius;
    float pf = (float)atmo_pressure_frac(b, h);
    if (pf < 0.02f) { s_acc[ci] = 0.0f; return; }
    int nSrb = 0;
    for (i = 0; i < c->nparts && n < 8; i++)
        if (engine_burning(c, &c->parts[i])) {
            eng[n++] = i;
            if (g_parts[c->parts[i].def].kind == PK_SRB) nSrb++;
        }
    if (n == 0) return;
    float thr = c->throttle > 0.2f ? c->throttle : 0.2f;
    if (nSrb > 0) thr = 1.0f;                       // boosters burn flat out
    Vec2d air = v2d_sub(c->vel, body_vel(b, w->time));
    float rate = (8.0f + 14.0f * sqrtf(pf)) * thr * (float)(n < 4 ? n : 4);   // puffs per s
    if (nSrb > 0) rate *= 1.6f;                     // solid fuel: a thick, dense trail
    float need = (float)v2d_len(air) / 8.0f;    // fast: a puff every <= 8 m (max 60/s)
    if (rate < need) rate = need < 60.0f ? need : 60.0f;
    s_acc[ci] += dt * rate;
    double cr = cos(c->rot), sr = sin(c->rot);
    Vec2f ex0 = v2f((float)sr, (float)-cr);          // exhaust direction (local -y)
    while (s_acc[ci] >= 1.0f) {
        s_acc[ci] -= 1.0f;
        const Part *p = &c->parts[eng[(int)(fx_rand() * (float)n) % n]];
        const PartDef *d = &g_parts[p->def];
        float wn = (d->botW > 0.1f ? d->botW : d->w) * 0.85f, tail = wn * (3.0f + 3.0f * thr);
        float sg = p->inv ? -1.0f : 1.0f;   // an engine turned 180 deg (docked) blows the other way
        Vec2f ex = v2f(ex0.x * sg, ex0.y * sg);
        Vec2d noz = craft_local_to_world(c, v2f(p->x, p->y - sg * d->h * 0.5f));
        double back = (double)(fx_rand() * dt);   // spread along this step's path
        Vec2d rel = to_ground(b, v2d(noz.x - bp.x + (double)(ex.x * tail) - air.x * back,
                                     noz.y - bp.y + (double)(ex.y * tail) - air.y * back), 1);
        float s = 18.0f + 20.0f * fx_rand();
        Vec2f v = v2f(ex.x * s + fx_rands() * 4.0f, ex.y * s + fx_rands() * 4.0f);
        // Puffs overlap along the path: at least 1.5x the spacing between them.
        float gap = (float)v2d_len(air) / rate, size0 = wn * 1.6f;
        if (size0 < 1.5f * gap) size0 = 1.5f * gap < 12.0f ? 1.5f * gap : 12.0f;
        uint32_t col = FX_RGB(196 - (uint32_t)(20.0f * fx_rand()), 186 - (uint32_t)(18.0f * fx_rand()), 170);
        float life = 2.5f + 3.0f * pf + fx_rand(), alpha = 0.18f + 0.42f * sqrtf(pf);
        if (d->kind == PK_SRB) {   // paler, bigger, longer-lived billows
            col = FX_RGB(226 - (uint32_t)(14.0f * fx_rand()), 222 - (uint32_t)(14.0f * fx_rand()), 214);
            size0 *= 1.4f;
            life += 2.0f;
            alpha = alpha * 1.35f < 0.85f ? alpha * 1.35f : 0.85f;
        }
        Particle *q = fx_alloc(FXT_SMOKE, b, rel, v, life, size0,
                               size0 * (3.0f + 2.0f * pf) + 6.0f, col, alpha);
        q->drag = 0.9f;
    }
}

static void emit_sparks(const World *w, const Craft *c) {
    Vec2d bp = body_pos(c->soi, w->time), bv = body_vel(c->soi, w->time);
    for (int i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        if ((p->state & PS_DESTROYED) || p->heatFlux < HEAT_PLASMA_FLUX * 0.6f) continue;
        if (d->maxTemp <= 0.0f || p->temp < d->maxTemp * 0.7f) continue;
        if (fx_rand() > 0.5f) continue;
        Vec2d wp = craft_local_to_world(c, v2f(p->x + fx_rands() * d->w * 0.5f, p->y));
        Vec2d air = v2d_sub(c->vel, bv);
        Particle *q = fx_alloc(FXT_SPARK, c->soi, v2d_sub(wp, bp),
                               v2f((float)air.x * 0.9f + fx_rands() * 6.0f, (float)air.y * 0.9f + fx_rands() * 6.0f),
                               0.35f + 0.4f * fx_rand(), 0.3f, 0.15f, FX_RGB(255, 190, 100), 1.0f);
        q->drag = 3.0f;
    }
}

void fx_emit(const World *w, float dt) {
    for (int ci = 0; ci < WORLD_MAX_CRAFTS; ci++) {
        const Craft *c = &w->crafts[ci];
        if (!c->alive || c->soi < 0 || c->soi >= BODY_COUNT || c->nparts <= 0) continue;
        if (c->kind == CRAFT_ROCKET || c->kind == CRAFT_DEBRIS) emit_smoke(w, ci, c, dt);
        emit_sparks(w, c);
    }
}
