// staging.c - firing stages, separation impulses, fairing halves, chutes and legs.
#include <math.h>
#include <string.h>
#include "staging.h"
#include "bodies.h"
#include "collide_craft.h"
#include "simint.h"
#include "world_int.h"

typedef struct {
    int a, b;      // part on the pushed (+axis) side, part on the other side
    Vec2f axis;    // local direction pushing a away from b
    float impulse; // N*s
    float spin;    // rad/s added to a's piece (a fairing half tips outward)
    Vec2d at;      // world point the push acts at (decoupler / side separator); lever = 1: it also turns both pieces
    int lever;
} SepRec;

static void jettison_fairing(World *w, int ci, int f) {
    Craft *c = &w->crafts[ci];
    Part *F = &c->parts[f];
    const PartDef *d = &g_parts[F->def];
    float aux = F->aux;
    int side, k, held[2] = {-1, -1};
    world_push_event(w, EV_SEPARATE, craft_local_to_world(c, v2f(F->x, F->y)), c->vel, d->w, ci,
                     F->def);
    for (side = 0; side < 2 && aux > 0.0f; side++) {
        Craft h;
        float dir = side ? -1.0f : 1.0f, hm, sg = F->inv ? -1.0f : 1.0f;   // sg: turned half of a docked craft, payload at -y
        Vec2f lc = v2f(F->x + sg * dir * d->w * 0.25f, F->y + sg * (d->h * 0.5f + aux * 0.5f));
        Vec2d push;
        memset(&h, 0, sizeof h);
        h.alive = 1;
        h.kind = CRAFT_DEBRIS;
        strcpy(h.name, "FAIRING");
        h.nparts = 1;
        h.parts[0].def = F->def;
        h.parts[0].parent = -1;
        h.parts[0].attach = ATT_ROOT;
        h.parts[0].flip = (uint8_t)side;
        h.parts[0].stage = -1;
        h.parts[0].state = PS_HALF;
        h.parts[0].temp = F->temp;
        h.parts[0].aux = aux;
        h.parts[0].exposed = 1.0f;
        craft_recompute(&h);
        hm = h.mass > 1.0f ? h.mass : 1.0f;
        push = v2d_rot(v2d((double)(sg * dir * d->force / hm), 0.0), c->rot);
        h.pos = craft_local_to_world(c, lc);
        h.vel = v2d_add(craft_point_vel(c, lc), push);
        h.rot = c->rot + (F->inv ? SKY_PI : 0.0);   // the half is drawn upright in its own frame, so turn it with the part
        h.angv = c->angv - (double)dir * 0.4;
        h.soi = c->soi;
        h.sas = 0;
        // A half never costs a ship, and the second never evicts the first: it takes a free slot or free debris
        // (world_room) or is lost, and a lost half is reported like any piece the world had no room for.
        if (world_room(w, -1) < 1) {
            world_push_event(w, EV_WORLD_FULL, h.pos, h.vel, 0.0f, ci, 0);
            continue;
        }
        k = world_add_craft(w, &h);
        c = &w->crafts[ci];
        F = &c->parts[f];
        if (k < 0) {
            world_push_event(w, EV_WORLD_FULL, h.pos, h.vel, 0.0f, ci, 0);
            continue;
        }
        collide_craft_mark_pair(c, &w->crafts[k]);   // the halves start around the payload
        w->crafts[k].needSplit = 1;                  // held until both halves are out: the second cannot evict the first
        held[side] = k;
    }
    for (side = 0; side < 2; side++)
        if (held[side] >= 0) w->crafts[held[side]].needSplit = 0;
    F->state |= PS_ACTIVE;
    F->aux = 0.0f;
    c->needSplit = 1;
}

void staging_fire(World *w, int ci) {
    Craft *c;
    SepRec sep[CRAFT_MAX_PARTS];
    int map[CRAFT_MAX_PARTS];
    int fair[CRAFT_MAX_PARTS];
    int i, s, nsep = 0, nfair = 0;
    if (ci < 0 || ci >= WORLD_MAX_CRAFTS || !w->crafts[ci].alive || w->crafts[ci].remote) return;
    c = &w->crafts[ci];
    s = craft_next_live_stage(c);   // stages emptied by an earlier separation are skipped
    if (s < 0) return;
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        if (p->stage != s || !part_alive(p)) continue;
        switch (d->kind) {
        case PK_ENGINE: p->state |= PS_ACTIVE; break;
        case PK_SRB: p->state |= PS_ACTIVE; break;   // lit for good: burns its own fuel to empty
        case PK_CHUTE:
            if (!(p->state & PS_ACTIVE)) p->state |= PS_ARMED;
            break;
        case PK_LEGS: p->state ^= PS_ACTIVE; break;
        case PK_FAIRING:
            if (!(p->state & (PS_ACTIVE | PS_HALF))) fair[nfair++] = i;
            break;
        case PK_SHELL:   // a fairing half lets go of its base and is pushed out sideways
            if (!(p->state & PS_HALF) && p->parent >= 0) {
                float out = p->attach == ATT_SIDE_L ? -1.0f : 1.0f;
                if (p->inv) out = -out;   // turned half of a docked craft: x is mirrored
                p->state |= PS_HALF;
                sep[nsep].a = i;
                sep[nsep].b = p->parent;
                sep[nsep].axis = v2f(out, 0.0f);
                sep[nsep].impulse = part_mass(p) * d->force;
                sep[nsep].spin = -out * 0.4f;
                sep[nsep].lever = 0;
                nsep++;
                p->parent = -1;
                world_push_event(w, EV_SEPARATE, craft_local_to_world(c, v2f(p->x, p->y)),
                                 c->vel, part_w(p) * 2.0f, ci, p->def);
            }
            break;
        case PK_DECOUPLER:
            if (!(p->state & PS_ACTIVE)) {
                int t = sim_top_neighbour(c, i);
                p->aux = part_shroud_h(c, i);   // the engine shroud stays on this (lower) side, empty
                p->state |= PS_ACTIVE;
                if (t >= 0) {
                    if (c->parts[t].parent == i) c->parts[t].parent = -1;
                    else p->parent = -1;
                    sep[nsep].a = t;
                    sep[nsep].b = i;
                    sep[nsep].axis = v2f(0.0f, p->inv ? -1.0f : 1.0f);   // turned half: the 'top' piece lies at -y
                    sep[nsep].impulse = d->force;
                    sep[nsep].spin = 0.0f;
                    sep[nsep].at = craft_local_to_world(c, v2f(p->x, p->y));
                    sep[nsep].lever = 1;
                    nsep++;
                }
                world_push_event(w, EV_SEPARATE, craft_local_to_world(c, v2f(p->x, p->y)),
                                 c->vel, d->w, ci, p->def);
            }
            break;
        case PK_SIDESEP:
            if (!(p->state & PS_ACTIVE)) {
                p->state |= PS_ACTIVE;
                if (p->parent >= 0) {
                    sep[nsep].a = i;
                    sep[nsep].b = p->parent;
                    sep[nsep].axis = v2f((p->flip ? -1.0f : 1.0f) * (p->inv ? -1.0f : 1.0f), 0.0f);
                    sep[nsep].impulse = d->force;
                    sep[nsep].spin = 0.0f;
                    sep[nsep].at = craft_local_to_world(c, v2f(p->x, p->y));
                    sep[nsep].lever = 1;
                    nsep++;
                    p->parent = -1;
                }
                world_push_event(w, EV_SEPARATE, craft_local_to_world(c, v2f(p->x, p->y)),
                                 c->vel, d->h, ci, p->def);
            }
            break;
        default: break;
        }
    }
    c->nextStage = s + 1;
    for (i = 0; i < nfair; i++) jettison_fairing(w, ci, fair[i]);
    c = &w->crafts[ci];
    if (nsep == 0 && nfair == 0) return;
    {
        double rot = c->rot;
        world_split(w, ci, map);
        for (i = 0; i < nsep; i++) {
            int ca = map[sep[i].a], cb = map[sep[i].b];
            Vec2d ax = v2d_rot(v2d(sep[i].axis.x, sep[i].axis.y), rot);
            if (ca < 0 || cb < 0 || ca == cb) continue;
            if (w->crafts[ca].mass > 0.0f)
                w->crafts[ca].vel = v2d_add(w->crafts[ca].vel,
                                            v2d_scale(ax, (double)(sep[i].impulse / w->crafts[ca].mass)));
            w->crafts[ca].angv += (double)sep[i].spin;
            if (w->crafts[cb].mass > 0.0f)
                w->crafts[cb].vel = v2d_sub(w->crafts[cb].vel,
                                            v2d_scale(ax, (double)(sep[i].impulse / w->crafts[cb].mass)));
            if (sep[i].lever) {   // the push acts at the separator, not at either centre of mass: it turns both pieces
                Vec2d J = v2d_scale(ax, (double)sep[i].impulse);
                if (w->crafts[ca].inertia > 0.0f)
                    w->crafts[ca].angv += v2d_cross(v2d_sub(sep[i].at, w->crafts[ca].pos), J) / (double)w->crafts[ca].inertia;
                if (w->crafts[cb].inertia > 0.0f)
                    w->crafts[cb].angv -= v2d_cross(v2d_sub(sep[i].at, w->crafts[cb].pos), J) / (double)w->crafts[cb].inertia;
            }
        }
    }
}

void staging_devices(World *w, int ci, double rho, double speed, double vRadial,
                     double altTerrain, double dt) {
    Craft *c = &w->crafts[ci];
    int i, mainFull = 0;
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        PartKind k = g_parts[p->def].kind;
        if (!part_alive(p)) continue;
        if (k == PK_CHUTE) {
            int dr = g_parts[p->def].drogue;
            double ripV = dr ? DROGUE_RIP_V : CHUTE_RIP_V;
            double maxV = dr ? DROGUE_SEMI_MAXV : CHUTE_SEMI_MAXV;
            double fullAlt = c->soi == BODY_TITAN ? CHUTE_TITAN_FULL_ALT : dr ? DROGUE_FULL_ALT : CHUTE_FULL_ALT;
            if (p->state & PS_ACTIVE) {
                // rips on dynamic pressure: ripV at Earth sea level, faster in thin air
                if (rho * speed * speed > g_bodies[BODY_EARTH].rho0 * ripV * ripV) {
                    p->state |= PS_DESTROYED;
                    c->needSplit = 1;
                    world_push_event(w, EV_CHUTE_RIP, craft_local_to_world(c, v2f(p->x, p->y)),
                                     c->vel, 1.0f, ci, p->def);
                    continue;
                }
                p->anim += (float)dt / CHUTE_OPEN_TIME;
                if (p->anim > 1.0f) p->anim = 1.0f;
                if (!(p->state & PS_CHUTE_FULL) && altTerrain < fullAlt && rho > 0.0) {
                    p->state |= PS_CHUTE_FULL;
                    p->anim = 0.0f;
                }
                if (!dr && (p->state & PS_CHUTE_FULL) && p->anim > 0.6f) mainFull = 1;
            } else if ((p->state & PS_ARMED) && rho > CHUTE_SEMI_RHO && speed < maxV &&
                       vRadial < 0.0) {
                p->state = (uint8_t)((p->state & ~PS_ARMED) | PS_ACTIVE);
                p->anim = 0.0f;
                world_push_event(w, EV_CHUTE_OPEN, craft_local_to_world(c, v2f(p->x, p->y)),
                                 c->vel, 1.0f, ci, p->def);
            }
        } else if (k == PK_LEGS) {
            float target = (p->state & PS_ACTIVE) ? 1.0f : 0.0f;
            float step = (float)dt;
            if (p->anim < target) p->anim = p->anim + step > target ? target : p->anim + step;
            else if (p->anim > target) p->anim = p->anim - step < target ? target : p->anim - step;
        }
    }
    for (i = 0; mainFull && i < c->nparts; i++) {   // a main canopy has opened: the drogues have done their job
        Part *p = &c->parts[i];
        if (!part_alive(p) || !g_parts[p->def].drogue || !(p->state & PS_ACTIVE)) continue;
        p->state |= PS_DESTROYED;
        c->needSplit = 1;
        world_push_event(w, EV_CHUTE_CUT, craft_local_to_world(c, v2f(p->x, p->y)), c->vel, 1.0f, ci, p->def);
    }
}

void staging_arm_chutes(World *w, int ci) {
    Craft *c;
    int i;
    if (ci < 0 || ci >= WORLD_MAX_CRAFTS || !w->crafts[ci].alive || w->crafts[ci].remote) return;
    c = &w->crafts[ci];
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        if (part_alive(p) && g_parts[p->def].kind == PK_CHUTE && !(p->state & PS_ACTIVE))
            p->state |= PS_ARMED;
    }
}

int staging_cut_chutes(World *w, int ci) {
    Craft *c;
    int i, n = 0;
    if (ci < 0 || ci >= WORLD_MAX_CRAFTS || !w->crafts[ci].alive || w->crafts[ci].remote) return 0;
    c = &w->crafts[ci];
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        if (!part_alive(p) || g_parts[p->def].kind != PK_CHUTE || !(p->state & PS_ACTIVE)) continue;
        p->state |= PS_DESTROYED;   // render keeps a falling-away canopy ghost for a deleted chute
        world_push_event(w, EV_CHUTE_CUT, craft_local_to_world(c, v2f(p->x, p->y)), c->vel, 1.0f, ci, p->def);
        n++;
    }
    if (n) c->needSplit = 1;
    return n;
}

void staging_toggle_legs(World *w, int ci) {
    Craft *c;
    int i, anyStowed = 0;
    if (ci < 0 || ci >= WORLD_MAX_CRAFTS || !w->crafts[ci].alive || w->crafts[ci].remote) return;
    c = &w->crafts[ci];
    for (i = 0; i < c->nparts; i++)
        if (part_alive(&c->parts[i]) && g_parts[c->parts[i].def].kind == PK_LEGS &&
            !(c->parts[i].state & PS_ACTIVE))
            anyStowed = 1;
    for (i = 0; i < c->nparts; i++) {
        Part *p = &c->parts[i];
        if (!part_alive(p) || g_parts[p->def].kind != PK_LEGS) continue;
        if (anyStowed) p->state |= PS_ACTIVE;
        else p->state &= (uint8_t)~PS_ACTIVE;
    }
}
