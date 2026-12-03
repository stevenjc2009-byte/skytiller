// abort.c - ABORT: find the pod's own part of the craft, cut it loose, kick it clear, arm its chutes.
#include <math.h>
#include "abort.h"
#include "bodies.h"
#include "staging.h"
#include "simint.h"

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
    double dv, side, rot;
    Vec2d up;
    Craft *c;
    Part *p;
    if (ci < 0 || ci >= WORLD_MAX_CRAFTS || !w->crafts[ci].alive || w->crafts[ci].remote) return -1;
    c = &w->crafts[ci];
    if (abort_why(c)) return -1;
    s = find_sep(c, in);
    pod = the_pod(c);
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
    for (i = 0; i < n; i++)   // boosters on the pod's side pull it away
        if (in[i] && g_parts[c->parts[i].def].kind == PK_SRB) c->parts[i].state |= PS_ACTIVE;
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
    c->vel = v2d_add(c->vel, v2d_rot(v2d(dv * sin(side), dv * cos(side)), rot));
    c->grounded = 0;
    staging_arm_chutes(w, pc);
    if (ci == w->active && pc != ci) world_set_active(w, pc);
    return pc;
}
