// eva.c - astronauts: getting out, jetpack, walking, boarding, planting flags.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "eva.h"
#include "bodies.h"
#include "terrain.h"
#include "collide.h"
#include "simint.h"
#include "goals.h"
#include "dock.h"
#include "collide_craft.h"
#include "world_int.h"

#define UPRIGHT_RATE 3.0 // rad/s per rad of tilt
#define EVA_WALK_PRESS 0.1 // m/s: feet pressed into the ground while walking, so he keeps touching it

double eva_jetpack(Craft *c, double dt, Vec2d *force) {
    double f;
    if (c->throttle <= 0.0f || c->evaFuel <= 0.0f) return 0.0;
    f = (double)(EVA_THRUST * c->throttle);
    *force = v2d_add(*force, v2d(-sin(c->rot) * f, cos(c->rot) * f));
    c->evaFuel -= (float)(dt * (double)c->throttle);
    if (c->evaFuel < 0.0f) c->evaFuel = 0.0f;
    return f;
}

void eva_ground(Craft *c, Vec2d r, Vec2d *v, double rot, double *angv, double dt) {
    Vec2d up = v2d_norm(r), t;
    double target, tilt;
    if (!c->grounded) return;
    target = atan2(-up.x, up.y);
    tilt = wrap_angle(target - rot);
    *angv = tilt * UPRIGHT_RATE;
    t = v2d(up.y, -up.x); // "right" along the surface when standing
    if (c->evaWalkDir != 0) {
        *v = v2d_add(v2d_sub(*v, v2d_scale(t, v2d_dot(*v, t))),
                     v2d_scale(t, c->evaWalkDir * EVA_WALK_V));
        if (c->throttle <= 0.0f && dt > 0.0 && g_bodies[c->soi].hasSurface && !c->evaStand) {   // (a roof is no terrain)
            // Feet follow the ground: on a small moon a step up a slope would leave him at 0.4 m/s upward,
            // and with no gravity to bring him back he floated away (and cannot walk in the air).
            double len = v2d_len(r), vr;
            if (len > 0.0) {
                Vec2d rn = v2d_rot(r, -(double)c->evaWalkDir * EVA_WALK_V * dt / len);   // t points clockwise
                vr = ((v2d_len(rn) - collide_altitude(c->soi, rn)) - (len - collide_altitude(c->soi, r))) / dt;
                vr = vr > 2.0 * EVA_WALK_V ? 2.0 * EVA_WALK_V : vr < -2.0 * EVA_WALK_V ? -2.0 * EVA_WALK_V : vr;
                vr -= EVA_WALK_PRESS;
                *v = v2d_add(v2d_sub(*v, v2d_scale(up, v2d_dot(*v, up))), v2d_scale(up, vr));
            }
        }
    } else if (c->throttle <= 0.0f) {
        // feet planted: stop within a step (low-g friction alone skated 1.7 m on the Moon)
        double vt = v2d_dot(*v, t), dv = EVA_BRAKE_A * dt;
        double nv = fabs(vt) <= dv ? 0.0 : vt - (vt > 0.0 ? dv : -dv);
        *v = v2d_add(*v, v2d_scale(t, nv - vt));
    }
}

int world_pod_count(const Craft *c) {
    int i, n = 0;
    for (i = 0; i < c->nparts; i++)
        if (part_alive(&c->parts[i]) && g_parts[c->parts[i].def].crew > 0) n++;
    return n;
}

int world_pod_nth(const Craft *c, int n) {
    int i;
    for (i = 0; i < c->nparts; i++)
        if (part_alive(&c->parts[i]) && g_parts[c->parts[i].def].crew > 0 && n-- == 0) return i;
    return -1;
}

// The pod's hatch is on its right side, at the pod's height. The astronaut stands clear of the widest
// thing at or below that height (a wider tank / shield / fin under a small pod), at most
// EVA_HATCH_REACH out from the pod, so that he falls to the ground instead of landing on the hull.
// A pod in the turned half of a docked craft (Part.inv) has its hatch on the mirrored side and its
// head height below it: everything is measured as in the unturned craft (sg = -1 mirrors x and y).
Vec2f eva_hatch_local(const Craft *c, int part) {
    const Part *pod = &c->parts[part];
    float sg = pod->inv ? -1.0f : 1.0f;
    float edge = sg * pod->x + part_w(pod) * 0.5f, out = edge, top = sg * pod->y + g_parts[P_ASTRONAUT].h * 0.5f;
    int j;
    for (j = 0; j < c->nparts; j++) {
        const Part *q = &c->parts[j];
        float right;
        if (j == part || !part_alive(q) || g_parts[q->def].kind == PK_LEGS || g_parts[q->def].climbable) continue;
        if (sg * q->y - part_h(q) * 0.5f >= top) continue;   // wholly above his head: not in his way
        right = sg * q->x + part_w(q) * 0.5f;
        if (right > out) out = right;
    }
    if (out > edge + EVA_HATCH_REACH) out = edge + EVA_HATCH_REACH;
    return v2f(sg * (out + EVA_HATCH_GAP + g_parts[P_ASTRONAUT].w * 0.5f), pod->y);
}

int world_eva(World *w) { return world_eva_pod(w, -1); }

int world_eva_pod(World *w, int part) {
    Craft *c, a;
    const Part *pod = NULL;
    Vec2d p, bp;
    int idx;
    if (w->active < 0 || w->active >= WORLD_MAX_CRAFTS) return -1;
    c = &w->crafts[w->active];
    if (!c->alive || c->kind != CRAFT_ROCKET || c->crew <= 0) return -1;
    if (world_room(w, -1) < 1) return -1;   // a full world: never drop an unmanned ship to make room for him (free debris is taken)
    if (part >= 0 && (part >= c->nparts || !part_alive(&c->parts[part]) ||
                      g_parts[c->parts[part].def].crew == 0))
        part = -1;   // stale selection (pod gone): fall back to the first crewed pod
    if (part < 0) part = world_pod_nth(c, 0);
    if (crew_exit_pod(c, part) >= 0) part = crew_exit_pod(c, part);   // a pod with someone in it
    if (part < 0) return -1;
    pod = &c->parts[part];
    memset(&a, 0, sizeof a);
    a.alive = 1;
    a.teleported = c->teleported;   // out of a debug-moved craft: counts for nothing either
    a.kind = CRAFT_ASTRONAUT;
    strcpy(a.name, "ASTRONAUT");
    a.nparts = 1;
    a.parts[0].def = P_ASTRONAUT;
    a.parts[0].parent = -1;
    a.parts[0].attach = ATT_ROOT;
    a.parts[0].stage = -1;
    a.parts[0].temp = pod->temp;
    a.parts[0].exposed = 1.0f;
    craft_recompute(&a);
    p = craft_local_to_world(c, eva_hatch_local(c, part));
    a.pos = p;
    a.vel = craft_point_vel(c, v2f(pod->x, pod->y));
    a.rot = pod->inv ? wrap_angle(c->rot + SKY_PI) : c->rot;   // turned as the pod is
    a.angv = c->angv;
    a.soi = c->soi;
    a.sas = 1;
    a.evaFuel = EVA_FUEL_S;
    a.restFrames = 100000;
    if (c->grounded && g_bodies[c->soi].hasSurface) {
        // On the pad / landed the astronaut stays at the hatch and falls from there. Only a hatch at or
        // below standing height (pod sunk in the ground, afloat) is lifted onto the ground: that is the
        // sea's swim too.
        Vec2d rr, e;
        double ang, gr;
        bp = body_pos(c->soi, w->time);
        rr = v2d_sub(p, bp);
        ang = atan2(rr.y, rr.x);
        e = v2d(cos(ang), sin(ang));
        gr = g_bodies[c->soi].radius + terrain_surface(c->soi, ang) +   // the sea: swims
             (double)g_parts[P_ASTRONAUT].h * 0.5 + 0.02;
        if (v2d_len(rr) < gr) {
            a.pos = v2d_add(bp, v2d_scale(e, gr));
            a.vel = body_vel(c->soi, w->time);
            a.rot = ang - SKY_PI * 0.5;
            a.angv = 0.0;
            a.grounded = 1;
        } else {
            a.evaGraceT = w->time + EVA_GRACE_S;   // the hatch drop itself is not a crash (collide.c)
        }
    }
    idx = world_add_craft(w, &a);
    if (idx < 0) return -1;
    collide_craft_mark_pair(&w->crafts[w->active], &w->crafts[idx]);   // stepping out is not a bump
    world_release_controls(w);
    c = &w->crafts[w->active];
    if (c->parts[part].seated > 0) c->parts[part].seated--;
    c->crew--;
    c->throttle = 0.0f;
    w->active = idx;
    return idx;
}

// Distance from world point q to the (rotated) rectangle of part p of craft c.
static double dist_to_part(const Craft *c, const Part *p, Vec2d q) {
    Vec2d rel = v2d_rot(v2d_sub(q, c->pos), -c->rot);
    double lx = rel.x + (double)(c->com.x - p->x), ly = rel.y + (double)(c->com.y - p->y);
    double ex = fabs(lx) - (double)part_w(p) * 0.5, ey = fabs(ly) - (double)part_h(p) * 0.5;
    if (ex < 0.0) ex = 0.0;
    if (ey < 0.0) ey = 0.0;
    return sqrt(ex * ex + ey * ey);
}

int world_board(World *w) {
    Craft *a;
    int i, j;
    if (w->active < 0 || w->active >= WORLD_MAX_CRAFTS) return 0;
    a = &w->crafts[w->active];
    if (!a->alive || a->kind != CRAFT_ASTRONAUT) return 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        Craft *c = &w->crafts[i];
        if (i == w->active || !c->alive || c->kind != CRAFT_ROCKET || c->crew >= craft_seats(c))
            continue;
        for (j = 0; j < c->nparts; j++) {
            const Part *p = &c->parts[j];
            // Only a hatch counts: a pod part (it has seats). The craft needs a free seat.
            if (!part_alive(p) || g_parts[p->def].crew == 0) continue;
            if (dist_to_part(c, p, a->pos) <= EVA_BOARD_DIST) {
                if (c->remote) { w->net.notice = NETN_BOARD; break; }   // another player's hatch stays shut
                crew_seat_add(c, j);
                c->crew++;
                world_release_controls(w);
                a->alive = 0;
                c->parked = 0;
                c->restFrames = 100000;
                w->active = i;
                return 1;
            }
        }
    }
    return 0;
}

int world_plant_flag(World *w) {
    Craft *a;
    Flag *f;
    Vec2d r;
    if (w->active < 0 || w->active >= WORLD_MAX_CRAFTS) return 0;
    a = &w->crafts[w->active];
    if (!a->alive || a->kind != CRAFT_ASTRONAUT || !a->grounded || a->floating || a->evaStand) return 0;   // not while swimming, nor from a roof
    if (w->nflags >= WORLD_MAX_FLAGS) return -1;   // limit reached (0 = not on the ground)
    r = v2d_sub(a->pos, body_pos(a->soi, w->time));
    f = &w->flags[w->nflags++];
    f->body = a->soi;
    f->ang = atan2(r.y, r.x);
    snprintf(f->label, sizeof f->label, "FLAG %d", w->nflags % 100);
    f->noGoal = a->teleported != 0;
    world_push_event(w, EV_FLAG, a->pos, a->vel, 1.0f, w->active, P_ASTRONAUT);
    goals_mark(w, f->body, GOAL_FLAG, w->active);
    return 1;
}

// ---- ladder climbing -------------------------------------------------------------------
// An astronaut that grabs a climbable part rides it kinematically: position, velocity and
// attitude are set from the host craft every tick (so it follows a moving / rotating host
// with no drift), and physics_step skips it. The state (evaHost / evaPart / evaS) is transient.

#define EVA_GRAB_DIST 0.5   // m from the astronaut to the ladder rectangle
#define EVA_CLIMB_V 1.0     // m/s along the ladder axis
#define EVA_CLIMB_DEAD 0.3f // |evaClimb| needed to grab / climb
#define EVA_HOLD_DIST 0.4 // m: a held ladder this far from where it should be is another one
#define EVA_REGRAB_S 0.6    // s after letting go before the same input grabs again
#define EVA_STEP_OFF_ALT 2.5 // m above terrain: bottom end steps off the landed craft

int eva_climbing(const Craft *c) { return c->kind == CRAFT_ASTRONAUT && c->evaHost != 0; }

// Local (host frame) coordinates of world point q on craft c.
static Vec2d local_of(const Craft *c, Vec2d q) {
    Vec2d rel = v2d_rot(v2d_sub(q, c->pos), -c->rot);
    return v2d((double)c->com.x + rel.x, (double)c->com.y + rel.y);
}

static Craft *find_host(World *w, const Craft *a, int *hi) {
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        Craft *c = &w->crafts[i];
        if (c->alive && !c->remote && c->kind != CRAFT_ASTRONAUT && c->uid == a->evaHost) {
            *hi = i;
            return c;
        }
    }
    return NULL;
}

static int ladder_ok(const Craft *h, int part) {
    return part >= 0 && part < h->nparts && part_alive(&h->parts[part]) &&
           g_parts[h->parts[part].def].climbable;
}

// Nearest climbable part within reach of the astronaut; fills *host / *part. 0 = none.
static int grab_search(World *w, int ai, int *host, int *part) {
    const Craft *a = &w->crafts[ai];
    double best = EVA_GRAB_DIST + 1e-9;
    int i, j, found = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        if (i == ai || !c->alive || c->remote || c->kind == CRAFT_ASTRONAUT || c->nparts <= 0)
            continue;
        for (j = 0; j < c->nparts; j++) {
            double d;
            if (!ladder_ok(c, j)) continue;
            d = dist_to_part(c, &c->parts[j], a->pos);
            if (d < best) {
                best = d;
                *host = i;
                *part = j;
                found = 1;
            }
        }
    }
    return found;
}

// The held ladder's place in the part list of h: breaking parts renumber the list, so check it is
// still where the astronaut is and look for it if not. -1 = the ladder is gone.
static int held_ladder(const Craft *h, const Craft *a, double dt) {
    Vec2d want = v2d_add(a->pos, v2d_scale(a->vel, dt));
    int j, k, n = h->nparts;
    for (k = -1; k < n; k++) {
        j = k < 0 ? a->evaPart : k;
        if (!ladder_ok(h, j)) continue;
        if (v2d_len(v2d_sub(craft_local_to_world(h, v2f(h->parts[j].x, h->parts[j].y + a->evaS)), want)) < EVA_HOLD_DIST)
            return j;
    }
    return -1;
}

static void climb_one(World *w, int ai, double dt) {
    Craft *a = &w->crafts[ai], *h;
    const Part *p;
    double half, s;
    Vec2f lp;
    int hi = -1, letGo, fresh = 0;
    float in = a->evaClimb;
    if (!isfinite(in) || fabsf(in) < EVA_CLIMB_DEAD) in = 0.0f;
    if (a->onRails || a->parked) {   // warp: let go
        a->evaHost = 0;
        return;
    }
    // Letting go still places the astronaut this tick: physics_step skipped it, and the body
    // moved on by dt, so a stale position would be one tick behind the host.
    letGo = a->throttle > 0.0f;       // jetpack lets go
    if (letGo && a->evaHost) in = 0.0f;
    else if (letGo) return;
    if (!a->evaHost) {
        int hostIdx, part;
        if (a->evaLock > 0.0f) {
            a->evaLock -= (float)dt;
            return;
        }
        if (in == 0.0f || !grab_search(w, ai, &hostIdx, &part)) return;
        h = &w->crafts[hostIdx];
        p = &h->parts[part];
        s = local_of(h, a->pos).y - (double)p->y;
        a->evaHost = h->uid;
        a->evaPart = part;
        a->evaS = (float)s;
        fresh = 1;
    }
    h = find_host(w, a, &hi);
    if (h && !fresh) a->evaPart = held_ladder(h, a, dt);
    if (!h || !ladder_ok(h, a->evaPart)) {   // host gone / ladder shot off: coast on
        a->pos = v2d_add(a->pos, v2d_scale(a->vel, dt));
        a->evaHost = 0;
        return;
    }
    p = &h->parts[a->evaPart];
    half = (double)g_parts[p->def].h * 0.5;
    s = (double)a->evaS + (double)in * EVA_CLIMB_V * dt;
    if (s > half) s = half;                  // top end: stop
    if (s < -half) {                         // bottom end
        s = -half;
        if (in < 0.0f && h->grounded) {      // landed: step off onto the ground
            Vec2d r = v2d_sub(a->pos, body_pos(a->soi, w->time));
            if (g_bodies[a->soi].hasSurface && collide_altitude(a->soi, r) < EVA_STEP_OFF_ALT)
                letGo = 1;
        }
    }
    a->evaS = (float)s;
    lp = v2f(p->x, p->y + (float)s);
    a->pos = craft_local_to_world(h, lp);
    a->vel = craft_point_vel(h, lp);
    a->rot = h->rot;
    a->angv = h->angv;
    a->soi = h->soi;
    a->grounded = 0;
    a->restFrames = 0;
    {   // physics_step skips a climbing astronaut: keep the HUD altitude current
        const Body *b = &g_bodies[a->soi];
        Vec2d r = v2d_sub(a->pos, body_pos(a->soi, w->time));
        a->altitude = (float)(b->hasSurface ? collide_altitude(a->soi, r) : v2d_len(r) - b->radius);
    }
    if (letGo) {
        a->evaHost = 0;
        a->evaLock = EVA_REGRAB_S;
    }
}

// ---- standing on a roof ----------------------------------------------------------------
// The sim's ground contact is terrain only, so an astronaut standing on a landed ship (collide_craft pushes him
// up off the hull) was never "grounded": no walking, braking or standing upright, and planting a flag was refused.
// He counts as grounded while his feet are on the top face of a part of a landed rocket and he is not moving
// relative to it. The flag (Craft.evaStand) is read by the next physics step.
#define EVA_ROOF_BELOW 0.15   // m: feet may sink this far under the top face
#define EVA_ROOF_ABOVE 0.3    // m: or hover this far over it
#define EVA_ROOF_SIDE 0.1     // m: past the part's edge
#define EVA_ROOF_REL_V 1.5    // m/s: relative speed to the roof
#define EVA_ROOF_UPRIGHT 0.7  // cos: the ship stands up, within 45 deg of the planet's up

static int on_roof(const World *w, const Craft *a) {
    Vec2d up, hup;
    double feetOff = (double)g_parts[P_ASTRONAUT].h * 0.5;
    int i, j;
    if (a->evaHost != 0 || a->throttle > 0.0f || !g_bodies[a->soi].hasSurface) return 0;
    up = v2d_norm(v2d_sub(a->pos, body_pos(a->soi, w->time)));
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *h = &w->crafts[i];
        Vec2d q;
        if (!h->alive || h->remote || h->kind != CRAFT_ROCKET || !h->grounded || h->soi != a->soi || h->nparts <= 0) continue;
        hup = v2d_rot(v2d(0.0, 1.0), h->rot);
        if (v2d_dot(hup, up) < EVA_ROOF_UPRIGHT) continue;
        q = local_of(h, a->pos);
        for (j = 0; j < h->nparts; j++) {
            float cx, cy, pw, ph;
            double top, feet;
            if (!part_alive(&h->parts[j])) continue;
            part_rect(&h->parts[j], &cx, &cy, &pw, &ph);
            top = (double)cy + (double)ph * 0.5;
            feet = q.y - feetOff;
            if (fabs(q.x - (double)cx) > (double)pw * 0.5 + EVA_ROOF_SIDE) continue;
            if (feet < top - EVA_ROOF_BELOW || feet > top + EVA_ROOF_ABOVE) continue;
            if (v2d_len(v2d_sub(a->vel, craft_point_vel(h, v2f((float)q.x, (float)q.y)))) > EVA_ROOF_REL_V) continue;
            return 1;
        }
    }
    return 0;
}

void eva_climb_update(World *w, double dt) {
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        Craft *c = &w->crafts[i];
        if (!c->alive || c->remote || c->kind != CRAFT_ASTRONAUT) continue;
        climb_one(w, i, dt);
        c->evaStand = on_roof(w, c);
    }
}

void eva_fix_loaded(Craft *c, double time) {
    if (c->kind != CRAFT_ASTRONAUT) return;
    c->evaWalkDir = c->evaWalkDir < -1 ? -1 : c->evaWalkDir > 1 ? 1 : c->evaWalkDir;   // saved as a raw int: a bad one walked at any speed
    c->evaStand = 0;
    if (!c->grounded && g_bodies[c->soi].hasSurface) {   // low and slow: the fall from a hatch was still going on
        Vec2d r = v2d_sub(c->pos, body_pos(c->soi, time));
        if (collide_altitude(c->soi, r) <= EVA_GRACE_ALT && v2d_len(v2d_sub(c->vel, body_vel(c->soi, time))) < EVA_GRACE_SPEED)
            c->evaGraceT = time + EVA_GRACE_S;
    }
}
