// craft.c - craft mass properties, transforms, part geometry, groups.
#include <math.h>
#include <string.h>
#include "craft.h"
#include "simint.h"
#include "fairing.h"
#include "crossfeed.h"

Vec2d craft_local_to_world(const Craft *c, Vec2f local) {
    Vec2d d = v2d((double)local.x - (double)c->com.x, (double)local.y - (double)c->com.y);
    return v2d_add(c->pos, v2d_rot(d, c->rot));
}

Vec2d craft_point_vel(const Craft *c, Vec2f local) {
    Vec2d d = v2d((double)local.x - (double)c->com.x, (double)local.y - (double)c->com.y);
    d = v2d_rot(d, c->rot);
    return v2d(c->vel.x - c->angv * d.y, c->vel.y + c->angv * d.x);
}

void part_rect(const Part *p, float *cx, float *cy, float *w, float *h) {
    const PartDef *d = &g_parts[p->def];
    *cx = p->x;
    *cy = p->y;
    *w = part_w(p);
    *h = part_h(p);
    if (d->kind == PK_SHELL) return;   // a shell half (on its base or flying off) is its own box
    if (p->state & PS_HALF) {
        *w = d->w * 0.5f;
        *h = p->aux > 0.1f ? p->aux : 0.1f;
    } else if (d->kind == PK_FAIRING && !(p->state & PS_ACTIVE) && p->aux > 0.0f) {
        *h = d->h + p->aux;
        *cy = p->y + (p->inv ? -0.5f : 0.5f) * p->aux;   // an inverted shell hangs below
    }
}

float part_mass(const Part *p) {
    const PartDef *d = &g_parts[p->def];
    float shell = FAIRING_SHELL_KG * d->w * p->aux;
    if (d->kind == PK_SHELL) return part_dry(p);
    if (p->state & PS_HALF) return shell * 0.5f;
    if (d->kind == PK_FAIRING && !(p->state & PS_ACTIVE)) return d->dryMass + shell;
    if (part_content(p->def) == PC_EC) return d->dryMass;   // charge weighs nothing
    return part_dry(p) + p->fuel;
}

PartContent part_content(int def) {
    const PartDef *d;
    if (def < 0 || def >= (int)P_COUNT) return PC_NONE;
    d = &g_parts[def];
    if (d->fuelMax > 0.0f) return PC_FUEL;
    if (d->monoMax > 0.0f) return PC_MONO;
    if (d->oreMax > 0.0f) return PC_ORE;
    if (d->ecMax > 0.0f) return PC_EC;
    if (d->gasMax > 0.0f) return PC_GAS;
    return PC_NONE;
}

float part_capacity(int def) {
    switch (part_content(def)) {
    case PC_FUEL: return g_parts[def].fuelMax;
    case PC_MONO: return g_parts[def].monoMax;
    case PC_ORE: return g_parts[def].oreMax;
    case PC_EC: return g_parts[def].ecMax;
    case PC_GAS: return g_parts[def].gasMax;
    default: return 0.0f;
    }
}

float part_start_fill(int def) {
    return part_content(def) == PC_ORE ? 0.0f : part_capacity(def);
}

// An inverted part (Part.inv) is the same shape turned 180 deg about its centre.
static Vec2f inv_pt(const Part *p, Vec2f v) {
    return p->inv ? v2f(2.0f * p->x - v.x, 2.0f * p->y - v.y) : v;
}

// The round hub on the hinge sits partly inside the hull (LEG_SINK of the leg's width).
static Vec2f leg_hinge_up(const Part *p) {
    const PartDef *d = &g_parts[p->def];
    return v2f(p->x - (p->flip ? -1.0f : 1.0f) * LEG_SINK * d->w, p->y - d->h * (0.5f - LEG_HINGE));
}

Vec2f part_leg_hinge(const Part *p) { return inv_pt(p, leg_hinge_up(p)); }

static Vec2f leg_foot_up(const Part *p);
Vec2f part_leg_foot(const Part *p) { return inv_pt(p, leg_foot_up(p)); }

static Vec2f leg_foot_up(const Part *p) {   // part_leg_foot of the part standing upright
    const PartDef *d = &g_parts[p->def];
    if (d->kind == PK_LEGS) {
        float dir = p->flip ? -1.0f : 1.0f, a = LEG_SWING * leg_ext(p->anim);
        float L = d->h * (1.0f - LEG_HINGE - LEG_TIP) * part_leg_stretch(p);
        Vec2f h = leg_hinge_up(p);
        return v2f(h.x + dir * L * sinf(a), h.y + L * cosf(a));
    }
    return v2f(p->x, p->y - d->h * 0.5f);
}

// Landing legs have a fixed length: Part.aux of a leg (a length trim in saves of 2026-12-03..06, the foot's reach in
// metres before that) is not read any more. Kept as a function so the renderer and the net code stay as they are.
float part_leg_trim(const Part *p) {
    (void)p;
    return 0.0f;
}

float part_leg_stretch(const Part *p) {   // squared: the tip never rises first as the leg starts to swing
    float e = leg_ext(p->anim);
    return 1.0f + LEG_REACH * e * e;
}

void craft_compact(Craft *c) {
    int map[CRAFT_MAX_PARTS];
    int i, n = 0;
    for (i = 0; i < c->nparts; i++) {
        if (part_alive(&c->parts[i])) {
            map[i] = n;
            if (n != i) c->parts[n] = c->parts[i];
            n++;
        } else {
            map[i] = -1;
        }
    }
    for (i = 0; i < n; i++) {
        int p = c->parts[i].parent;
        c->parts[i].parent = (int8_t)(p >= 0 ? map[p] : -1);
        if (c->parts[i].parent < 0) c->parts[i].attach = ATT_ROOT;   // its parent is gone
        p = c->parts[i].dockWith - 1;   // docked partner port (gone: the link goes too)
        c->parts[i].dockWith = (uint8_t)(p >= 0 && p < c->nparts && map[p] >= 0 ? map[p] + 1 : 0);
    }
    c->nparts = n;
}

static int uf_find(int *u, int i) {
    while (u[i] != i) {
        u[i] = u[u[i]];
        i = u[i];
    }
    return i;
}

static int joins_fuel(const Part *p) {
    PartKind k = g_parts[p->def].kind;
    return k != PK_DECOUPLER && k != PK_SIDESEP;
}

void sim_label(const Craft *c, int *label, int mode) {
    int u[CRAFT_MAX_PARTS];
    int i;
    for (i = 0; i < c->nparts; i++) u[i] = i;
    for (i = 0; i < c->nparts; i++) {
        const Part *a = &c->parts[i];
        int p = a->parent;
        if (p < 0 || p >= c->nparts || !part_alive(a) || !part_alive(&c->parts[p])) continue;
        if (mode == 1 && (!joins_fuel(a) || !joins_fuel(&c->parts[p]))) continue;
        {
            int ra = uf_find(u, i), rb = uf_find(u, p);
            if (ra != rb) u[ra] = rb;
        }
    }
    for (i = 0; mode == 0 && i < c->nparts; i++) {   // docked port pairs hold, but pass no fuel
        int q = c->parts[i].dockWith - 1;
        if (q < 0 || q >= c->nparts || !part_alive(&c->parts[i]) || !part_alive(&c->parts[q])) continue;
        {
            int ra = uf_find(u, i), rb = uf_find(u, q);
            if (ra != rb) u[ra] = rb;
        }
    }
    for (i = 0; i < c->nparts; i++)
        label[i] = part_alive(&c->parts[i]) ? uf_find(u, i) : -1;
}

int sim_top_neighbour(const Craft *c, int d) {
    int i;
    const Part *p = &c->parts[d];
    if (p->parent >= 0 && p->attach == ATT_BOTTOM) return p->parent;
    for (i = 0; i < c->nparts; i++)
        if (c->parts[i].parent == d && c->parts[i].attach == ATT_TOP) return i;
    return -1;
}

int part_shroud_engine(const Craft *c, int i) {
    const Part *p = &c->parts[i];
    const PartDef *d = &g_parts[p->def];
    int t;
    if (d->kind != PK_DECOUPLER || !part_alive(p) || (p->state & PS_ACTIVE)) return -1;
    t = sim_top_neighbour(c, i);
    if (t < 0 || !part_alive(&c->parts[t])) return -1;
    if (g_parts[c->parts[t].def].kind != PK_ENGINE || g_parts[c->parts[t].def].w > d->w + 0.01f) return -1;
    return t;
}

float part_shroud_h(const Craft *c, int i) {
    const Part *p = &c->parts[i];
    int t;
    if (g_parts[p->def].kind != PK_DECOUPLER || !part_alive(p)) return 0.0f;
    if (p->state & PS_ACTIVE) return p->aux > 0.0f ? p->aux : 0.0f;   // fired: the empty skirt stays
    t = part_shroud_engine(c, i);
    return t >= 0 ? g_parts[c->parts[t].def].h : 0.0f;
}

void craft_update_shielding(Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++) c->parts[i].state &= (uint8_t)~PS_SHIELDED;
    for (i = 0; i < c->nparts; i++) {
        int t = part_shroud_engine(c, i);
        if (t >= 0) c->parts[t].state |= PS_SHIELDED;
    }
    fairing_shield(c);   // parts inside two intact shell halves (fairing.c)
}

int craft_recompute(Craft *c) {
    int i;
    double m = 0.0, mx = 0.0, my = 0.0, inert = 0.0, ext = 0.0;
    craft_compact(c);
    for (i = 0; i < c->nparts; i++) {
        double pm = part_mass(&c->parts[i]);
        float cx, cy, w, h;
        part_rect(&c->parts[i], &cx, &cy, &w, &h);
        m += pm;
        mx += pm * (double)cx;
        my += pm * (double)cy;
    }
    if (m <= 0.0) {
        c->mass = 0.0f;
        c->inertia = 0.0f;
        c->halfExtent = 0.0f;
        return c->nparts;
    }
    {
        Vec2f nc = v2f((float)(mx / m), (float)(my / m));
        Vec2d np = craft_local_to_world(c, nc); // world point of the new com (old frame)
        c->vel = craft_point_vel(c, nc);        // ...moving with that body point (v + w x d)
        c->pos = np;
        c->com = nc;
    }
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        double pm = part_mass(p);
        float cx, cy, w, h;
        double dx, dy, e;
        part_rect(p, &cx, &cy, &w, &h);
        dx = cx - c->com.x;
        dy = cy - c->com.y;
        inert += pm * ((double)(w * w + h * h) / 12.0 + dx * dx + dy * dy);
        e = sqrt((fabs(dx) + (double)w * 0.5) * (fabs(dx) + (double)w * 0.5) +
                 (fabs(dy) + (double)h * 0.5) * (fabs(dy) + (double)h * 0.5));
        if (g_parts[p->def].kind == PK_LEGS)
            e += (double)(g_parts[p->def].h * (1.0f - LEG_HINGE - LEG_TIP) * (1.0f + LEG_REACH));
        if (e > ext) ext = e;
    }
    c->mass = (float)m;
    c->inertia = (float)(inert > 1.0 ? inert : 1.0);
    c->halfExtent = (float)ext;
    craft_update_shielding(c);
    return c->nparts;
}

int craft_has_command(const Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++)
        if (part_alive(&c->parts[i]) && part_is_cmd(&c->parts[i])) return 1;
    return 0;
}

int craft_seats(const Craft *c) {
    int i, s = 0;
    for (i = 0; i < c->nparts; i++)
        if (part_alive(&c->parts[i])) s += g_parts[c->parts[i].def].crew;
    return s;
}

void craft_fuel_group(const Craft *c, int part, float *fuel, float *cap) {
    int lab[CRAFT_MAX_PARTS], src[CRAFT_MAX_PARTS];
    FeedEdge fe[FEED_MAX_EDGES];
    int i, k, ns, ne;
    *fuel = 0.0f;
    *cap = 0.0f;
    if (part < 0 || part >= c->nparts) return;
    sim_label(c, lab, 1);
    ne = sim_feed_edges(c, lab, fe, FEED_MAX_EDGES);
    ns = ne ? sim_feed_sources(fe, ne, lab[part], src, CRAFT_MAX_PARTS) : 0;
    for (i = 0; i < c->nparts; i++) {
        int in = lab[i] >= 0 && lab[i] == lab[part];
        for (k = 0; k < ns && !in; k++) in = lab[i] >= 0 && lab[i] == src[k];   // donors via fuel lines
        if (!in) continue;
        if (g_parts[c->parts[i].def].kind != PK_TANK) continue;
        *fuel += c->parts[i].fuel;
        *cap += part_cap(&c->parts[i]);
    }
}

void craft_bounds(const Craft *c, float *minx, float *miny, float *maxx, float *maxy) {
    int i;
    if (c->nparts == 0) {
        *minx = *miny = *maxx = *maxy = 0.0f;
        return;
    }
    *minx = *miny = 1e30f;
    *maxx = *maxy = -1e30f;
    for (i = 0; i < c->nparts; i++) {
        float cx, cy, w, h;
        part_rect(&c->parts[i], &cx, &cy, &w, &h);
        if (cx - w * 0.5f < *minx) *minx = cx - w * 0.5f;
        if (cx + w * 0.5f > *maxx) *maxx = cx + w * 0.5f;
        if (cy - h * 0.5f < *miny) *miny = cy - h * 0.5f;
        if (cy + h * 0.5f > *maxy) *maxy = cy + h * 0.5f;
        if (g_parts[c->parts[i].def].kind == PK_LEGS) {
            Vec2f f = part_leg_foot(&c->parts[i]);
            if (f.x < *minx) *minx = f.x;
            if (f.x > *maxx) *maxx = f.x;
            if (f.y < *miny) *miny = f.y;
            if (f.y > *maxy) *maxy = f.y;
        }
    }
}

// A separation takes its stages' parts away: a press must fire the next stage that still has one.
int craft_next_live_stage(const Craft *c) {
    int s, i, mx = craft_max_stage(c);
    for (s = c->nextStage < 0 ? 0 : c->nextStage; s <= mx; s++)
        for (i = 0; i < c->nparts; i++)
            if (c->parts[i].stage == s && part_alive(&c->parts[i])) return s;
    return -1;
}

int craft_max_stage(const Craft *c) {
    int i, m = -1;
    for (i = 0; i < c->nparts; i++)
        if (c->parts[i].stage > m) m = c->parts[i].stage;
    return m;
}
