// abort.c - ABORT: find the pod's own part of the craft, cut it loose, kick it clear, arm its chutes.
#include <math.h>
#include "abort.h"
#include "bodies.h"
#include "staging.h"
#include "collide_craft.h"
#include "simint.h"

#define DROP_V 3.0   // m/s: how fast a spent escape booster is pushed off the pod

// The pod to save: one with crew in it, else the first.
static int the_pod(const Craft *c) {
    int i, first = -1;
    for (i = 0; i < c->nparts; i++) {
        if (!part_alive(&c->parts[i]) || g_parts[c->parts[i].def].kind != PK_POD) continue;
        if (c->parts[i].seated) return i;
        if (first < 0) first = i;
    }
    return first;
}

// in[i] = 1 when part i hangs under `root` in the part tree. Returns how many do.
static int subtree(const Craft *c, int root, uint8_t *in) {
    int i, n = 0;
    for (i = 0; i < c->nparts; i++) {
        int p = i, k;
        for (k = 0; k < CRAFT_MAX_PARTS && p >= 0 && p != root; k++) p = c->parts[p].parent;
        in[i] = p == root && part_alive(&c->parts[i]);
        n += in[i];
    }
    return n;
}

// The separator that frees the smallest piece with the pod in it (in[] = that piece), or -1.
static int find_sep(const Craft *c, uint8_t *in) {
    int pod = the_pod(c), i, j, best = -1, bestN = CRAFT_MAX_PARTS + 1;
    uint8_t t[CRAFT_MAX_PARTS];
    if (pod < 0) return -1;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        PartKind k = g_parts[p->def].kind;
        int n, top;
        if (!part_alive(p) || (p->state & PS_ACTIVE)) continue;
        if (k == PK_SIDESEP && p->parent >= 0) {
            n = subtree(c, i, t);
        } else if (k == PK_DECOUPLER && (top = sim_top_neighbour(c, i)) >= 0 && part_alive(&c->parts[top])) {
            if (c->parts[top].parent == i) {
                n = subtree(c, top, t);
            } else {   // the pod's side is everything that does not hang under the decoupler
                n = subtree(c, i, t);
                for (j = 0; j < c->nparts; j++) t[j] = !t[j] && part_alive(&c->parts[j]);
                n = c->nparts - n;
            }
        } else {
            continue;
        }
        if (!t[pod] || n >= bestN) continue;
        best = i;
        bestN = n;
        for (j = 0; j < c->nparts; j++) in[j] = t[j];
    }
    return best;
}

const char *abort_why(const Craft *c) {
    uint8_t in[CRAFT_MAX_PARTS];
    if (!c || c->kind != CRAFT_ROCKET || the_pod(c) < 0) return "ABORT NEEDS A POD";
    if (find_sep(c, in) < 0) return "ABORT NEEDS A DECOUPLER UNDER THE POD";
    return NULL;
}

int abort_fire(World *w, int ci) {
    uint8_t in[CRAFT_MAX_PARTS];
    int map[CRAFT_MAX_PARTS], i, s, pod, n, pc;
    double dv, side, rot, nose;
    Vec2d up;
    Craft *c;
    Part *p;
    if (ci < 0 || ci >= WORLD_MAX_CRAFTS || !w->crafts[ci].alive || w->crafts[ci].remote) return -1;
    c = &w->crafts[ci];
    if (abort_why(c)) return -1;
    s = find_sep(c, in);
    pod = the_pod(c);
    nose = c->parts[pod].inv ? -1.0 : 1.0;   // a pod in the turned half of a docked craft has its nose at -y
    n = c->nparts;
    p = &c->parts[s];
    if (g_parts[p->def].kind == PK_DECOUPLER) {
        int t = sim_top_neighbour(c, s);
        p->aux = part_shroud_h(c, s);
        if (c->parts[t].parent == s) c->parts[t].parent = -1;
        else p->parent = -1;
    } else {
        p->parent = -1;
    }
    p->state |= PS_ACTIVE;
    world_push_event(w, EV_SEPARATE, craft_local_to_world(c, v2f(p->x, p->y)), c->vel, g_parts[p->def].w, ci, p->def);
    for (i = 0; i < n; i++)   // boosters on the pod's side pull it away; PS_ARMED: drops off when spent
        if (in[i] && g_parts[c->parts[i].def].kind == PK_SRB && !(c->parts[i].state & PS_ACTIVE))
            c->parts[i].state |= PS_ACTIVE | PS_ARMED;
    c->throttle = 0.0f;       // both pieces
    c->parked = 0;
    c->restFrames = 0;
    rot = c->rot;
    world_split(w, ci, map);
    pc = pod < n ? map[pod] : -1;
    if (pc < 0) return -1;
    c = &w->crafts[pc];
    up = v2d_norm(v2d_sub(c->pos, body_pos(c->soi, w->time)));
    side = cos(rot) * up.x + sin(rot) * up.y >= -0.02 ? ABORT_SIDE : -ABORT_SIDE;   // to the higher side
    dv = c->mass > 0.0f ? ABORT_IMPULSE / (double)c->mass : 0.0;
    if (dv > ABORT_KICK) dv = ABORT_KICK;
    c->vel = v2d_add(c->vel, v2d_rot(v2d(dv * sin(side), nose * dv * cos(side)), rot));
    c->grounded = 0;
    for (;;) {   // stages whose parts left with the rest of the rocket are skipped
        int mx = craft_max_stage(c), has = 0;
        if (c->nextStage > mx) break;
        for (i = 0; i < c->nparts && !has; i++) has = part_alive(&c->parts[i]) && c->parts[i].stage == c->nextStage;
        if (has) break;
        c->nextStage++;
    }
    staging_arm_chutes(w, pc);
    if (ci == w->active && pc != ci) world_set_active(w, pc);
    return pc;
}

// Part i is a spent escape booster: returns the part that lets go for it (its side separator, else
// itself) and in[] = that part and all that hangs on it. -1 when it is not one, or must stay.
static int spent(const Craft *c, int i, uint8_t *in) {
    const Part *p = &c->parts[i];
    int j, r = i, up = p->parent, chuteOff = 0, chuteOn = 0;
    if (!part_alive(p) || g_parts[p->def].kind != PK_SRB || up < 0) return -1;
    if ((p->state & (PS_ARMED | PS_FLAMEOUT)) != (PS_ARMED | PS_FLAMEOUT)) return -1;
    if (g_parts[c->parts[up].def].kind == PK_SIDESEP && c->parts[up].parent >= 0) r = up;
    subtree(c, r, in);
    for (j = 0; j < c->nparts; j++) {
        PartKind k = g_parts[c->parts[j].def].kind;
        if (!part_alive(&c->parts[j])) continue;
        if (in[j] && k == PK_POD) return -1;
        if (k == PK_CHUTE) { if (in[j]) chuteOff = 1; else chuteOn = 1; }
    }
    return !chuteOff || chuteOn ? r : -1;
}

void abort_drop_spent(World *w, int ci) {
    uint8_t in[CRAFT_MAX_PARTS];
    int map[CRAFT_MAX_PARTS], i, r = -1, a, b, par;
    Craft *c = &w->crafts[ci];
    Part *p;
    Vec2d axis;
    double ma, mb, rot;
    if (!c->alive || c->remote) return;
    for (i = 0; i < c->nparts && (r = spent(c, i, in)) < 0; i++) {}
    if (r < 0) return;   // one a step: the next one goes on the next
    c->parts[i].state &= (uint8_t)~PS_ARMED;
    p = &c->parts[r];
    par = p->parent;
    // away from the pod; one on the nose or the tail also goes to a side, out of the pod's way
    if (p->attach == ATT_TOP || p->attach == ATT_BOTTOM) axis = v2d(0.6, (p->attach == ATT_TOP ? 0.8 : -0.8) * (p->inv ? -1.0 : 1.0));   // turned part: 'top' lies at -y
    else axis = v2d(p->x >= c->parts[par].x ? 1.0 : -1.0, 0.0);
    if (r != i) p->state |= PS_ACTIVE;   // the side separator has fired
    p->parent = -1;
    world_push_event(w, EV_SEPARATE, craft_local_to_world(c, v2f(p->x, p->y)), c->vel, g_parts[p->def].h, ci, p->def);
    rot = c->rot;
    world_split(w, ci, map);
    a = map[r];
    b = map[par];
    if (a < 0 || b < 0 || a == b) return;
    collide_craft_mark_pair(&w->crafts[a], &w->crafts[b]);   // they start touching
    ma = (double)w->crafts[a].mass;
    mb = (double)w->crafts[b].mass;
    if (ma + mb > 0.0) {
        axis = v2d_rot(axis, rot);
        w->crafts[a].vel = v2d_add(w->crafts[a].vel, v2d_scale(axis, DROP_V * mb / (ma + mb)));
        w->crafts[b].vel = v2d_sub(w->crafts[b].vel, v2d_scale(axis, DROP_V * ma / (ma + mb)));
    }
    if (ci == w->active && b != ci) world_set_active(w, b);
}
