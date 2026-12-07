// test_net_sync_util.c - see test_net_sync_util.h (no TESTs here).
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "test_net_sync_util.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/remote.h"
#include "sim/simint.h"
#include "sim/terrain.h"

typedef struct NtPkt { double at; int from, to; int n; unsigned char b[1400]; } NtPkt;   // to / from: 0.. consoles, RELAY
#define RELAY 9

unsigned nt_rand(NtSim *n) {
    n->rng = n->rng * 1664525u + 1013904223u;
    return n->rng >> 8;
}

uint32_t nt_now(const NtSim *n) { return n->t0 + (uint32_t)n->ms; }

static void push(NtSim *n, int from, int to, const void *data, size_t len) {
    int c = from == RELAY ? to : from;
    NtPkt *p;
    n->bytes[c][from == RELAY] += (long)len + 28;       // with IP + UDP headers
    n->dgrams[c][from == RELAY]++;
    if (n->cut[c] || (from != RELAY && n->cutUp[c]) || (int)(nt_rand(n) % 100u) < n->loss) return;
    if (n->nq == n->capq) {
        n->capq = n->capq ? n->capq * 2 : 64;
        n->q = (NtPkt *)realloc(n->q, sizeof *n->q * (size_t)n->capq);
    }
    p = &n->q[n->nq++];
    p->at = n->ms + n->latMin + (n->jitter ? (double)(nt_rand(n) % (unsigned)(n->jitter * 16)) / 16.0 : 0.0);
    p->from = from;
    p->to = to;
    p->n = (int)len;
    memcpy(p->b, data, len);
    if (from == RELAY && to == 1 && !n->oldOn) memcpy(n->old, data, (size_t)(n->oldLen = (int)len));
    if (from == RELAY && len && (int)(nt_rand(n) % 100u) < n->spoil) {
        unsigned k = 1u + nt_rand(n) % 4u;
        while (k--) p->b[nt_rand(n) % (unsigned)len] = (unsigned char)nt_rand(n);
        n->spoiled++;
    }
}

typedef struct { NtSim *n; int k; } Up;
static void up_send(void *u, const void *d, size_t len) { push(((Up *)u)->n, ((Up *)u)->k, RELAY, d, len); }
static void down_send(void *u, uint64_t addr, const void *d, size_t len) {
    NtSim *n = (NtSim *)u;
    int c = ((int)addr - 1) & 15;
    if ((((int)addr - 1) >> 4) != n->bump[c]) return;       // that address is gone: nobody listens there any more
    push(n, RELAY, c, d, len);
}

NtSim *nt_new(int latMin, int jitter, int loss, unsigned seed) { return nt_newk(2, latMin, jitter, loss, seed); }

NtSim *nt_newk(int consoles, int latMin, int jitter, int loss, unsigned seed) {
    static const char *const name[NT_MAX] = { "ANN", "BOB", "CY", "DEE" };
    NtSim *n = (NtSim *)calloc(1, sizeof *n);
    int k;
    n->nk = consoles;
    n->latMin = latMin;
    n->jitter = jitter;
    n->loss = loss;
    if (getenv("NTSEED")) seed += 1000u * (unsigned)atoi(getenv("NTSEED"));
    n->rng = seed * 2654435761u + 12345u;
    n->t0 = 5000;
    n->relay = relay_new("", 77u + seed, down_send, NULL, n);
    for (k = 0; k < n->nk; k++) {
        n->w[k] = (World *)calloc(1, sizeof(World));
        world_init(n->w[k]);
        n->w[k]->active = -1;
        n->s[k] = netsync_new(name[k], "", 1000u + (unsigned)k);
        netsync_attach(n->s[k], n->w[k]);
        netsync_scene(n->s[k], NET_SCENE_FLY);
    }
    return n;
}

void nt_free(NtSim *n) {
    int k;
    for (k = 0; k < n->nk; k++) { netsync_free(n->s[k]); free(n->w[k]); }
    relay_free(n->relay);
    free(n->q);
    free(n);
}

void nt_restart(NtSim *n, const void *save, size_t len) {
    relay_free(n->relay);
    n->nq = 0;
    n->relay = relay_new("", 99u, down_send, NULL, n);
    if (len) relay_load(n->relay, save, len);
}

static void deliver(NtSim *n) {
    int i;
    for (;;) {
        int best = -1;
        NtPkt p;
        for (i = 0; i < n->nq; i++)
            if (n->q[i].at <= n->ms && (best < 0 || n->q[i].at < n->q[best].at)) best = i;
        if (best < 0) return;
        p = n->q[best];
        n->q[best] = n->q[--n->nq];
        if (p.to == RELAY) relay_take(n->relay, (uint64_t)(p.from + 1 + 16 * n->bump[p.from]), p.b, (size_t)p.n, nt_now(n));
        else if (!n->frozen[p.to]) {
            netsync_take(n->s[p.to], p.b, (size_t)p.n, nt_now(n));
            if (p.to == 1 && n->oldOn) netsync_take(n->s[1], n->old, (size_t)n->oldLen, nt_now(n));
        }
    }
}

void nt_frame(NtSim *n) {
    int k;
    n->ms += 1000.0 / 60.0;
    deliver(n);
    relay_step(n->relay, nt_now(n));
    for (k = 0; k < n->nk; k++) {
        Up u = { n, k };
        const char *why;
        if (n->frozen[k]) continue;
        netsync_pre(n->s[k], nt_now(n));
        if (n->input) n->input(n, k);
        world_step(n->w[k], netsync_dt(n->s[k], TF_DT));
        netsync_post(n->s[k], nt_now(n), up_send, &u);
        n->w[k]->nevents = 0;
        why = world_check(n->w[k]);
        if (why) { n->badWorld++; n->badWhy = why; }
    }
}

void nt_run(NtSim *n, double sec) {
    int i, f = (int)(sec * 60.0 + 0.5);
    for (i = 0; i < f; i++) nt_frame(n);
}

int nt_until(NtSim *n, double sec, int (*cond)(NtSim *n)) {
    int i, f = (int)(sec * 60.0 + 0.5);
    for (i = 0; i < f; i++) {
        nt_frame(n);
        if (cond(n)) return 1;
    }
    return 0;
}

static int all_ready(NtSim *n) {
    int k, p, in = 0, ok = 1;
    for (k = 0; k < n->nk; k++) {
        NetStatus st;
        if (n->frozen[k]) continue;
        in++;
        netsync_status(n->s[k], &st);
        ok &= netsync_ready(n->s[k]);
        for (p = 1; p <= n->nk; p++) ok &= n->frozen[p - 1] || st.who[p].connected;
    }
    return ok && in > 0;
}

int nt_join(NtSim *n) {                // the first is player 1, however long that takes him on a bad line
    int k;
    for (k = 1; k < n->nk; k++) n->frozen[k] = 1;
    nt_run(n, 4.0);
    for (k = 1; k < n->nk; k++) {
        nt_until(n, 30.0, all_ready);
        n->frozen[k] = 0;
    }
    return nt_until(n, 30.0, all_ready);
}

int nt_orbit(NtSim *n, int k, const Craft *bp, int body, double ang, double alt) {
    Craft c;
    int i;
    blueprint_spawn(bp, &c, n->w[k]->time, 0, 0);
    i = netsync_ready(n->s[k]) ? world_add_craft_mine(n->w[k], &c) : -1;   // past the pad check: it is moved away at once
    if (i >= 0) netsync_fly(n->s[k], i);
    if (i >= 0) tf_place(n->w[k], i, body, ang, alt, 0, 0.0, sqrt(g_bodies[body].gm / (g_bodies[body].radius + alt)));
    return i;
}

int nt_ground(NtSim *n, int k, const Craft *bp, double ang) {
    Craft c;
    int i;
    double lift;
    blueprint_spawn(bp, &c, n->w[k]->time, 0, 0);
    lift = v2d_len(v2d_sub(c.pos, body_pos(BODY_EARTH, n->w[k]->time))) - g_bodies[BODY_EARTH].radius -
           terrain_height(BODY_EARTH, TERRAIN_PAD_ANGLE);
    i = netsync_ready(n->s[k]) ? world_add_craft_mine(n->w[k], &c) : -1;   // past the pad check: it is moved away at once
    if (i >= 0) netsync_fly(n->s[k], i);
    if (i >= 0 && ang != TERRAIN_PAD_ANGLE) tf_place(n->w[k], i, BODY_EARTH, ang, lift + 0.3, 1, 0.0, 0.0);
    return i;
}

static int counted(const Craft *c, int remote) {
    return c->alive && (remote == 2 || (c->remote != 0) == remote);
}

int nt_parts(const World *w, int remote) {
    int i, n = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (counted(&w->crafts[i], remote)) n += w->crafts[i].nparts;
    return n;
}

int nt_count(const World *w, int remote) {
    int i, n = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) n += counted(&w->crafts[i], remote);
    return n;
}

int nt_debris_parts(const World *w) {
    int i, n = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w->crafts[i].alive && w->crafts[i].kind == CRAFT_DEBRIS) n += w->crafts[i].nparts;
    return n;
}

static int s_know;
static int known(NtSim *n) {
    int k, p;
    if (nt_agree(n) || relay_crafts(n->relay) != s_know) return 0;
    for (k = 0; k < n->nk; k++) {
        NetStatus st;
        netsync_status(n->s[k], &st);
        if (nt_count(n->w[k], 2) != s_know) return 0;
        for (p = 1; p <= n->nk; p++) if (p != k + 1 && st.who[p].scene != NET_SCENE_FLY) return 0;
    }
    return 1;
}

int nt_know(NtSim *n, int crafts) {
    s_know = crafts;
    return nt_until(n, 40.0, known);
}

const char *nt_agree(NtSim *n) {
    int i, k, m, live = 0, first = -1;
    for (k = 0; k < n->nk; k++) {
        if (n->frozen[k]) continue;
        live++;
        if (first < 0) first = k;
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
            const Craft *c = &n->w[k]->crafts[i], *o;
            int j, owners = !c->remote;
            if (!c->alive) continue;
            for (m = 0; m < n->nk; m++) {
                if (m == k || n->frozen[m]) continue;
                j = world_find_uid(n->w[m], c->uid);
                if (j < 0) return "a craft only one console has";
                o = &n->w[m]->crafts[j];
                owners += !o->remote;
                if (c->nparts != o->nparts) return "different part counts";
                if (!o->remote && c->remote != n->w[m]->net.player && c->remote) return "wrong owner";
            }
            if (owners > 1) return "a craft both own";
            if (!owners) return "a craft nobody owns";
        }
    }
    if (!live) return "nobody is left";
    if (relay_crafts(n->relay) != nt_count(n->w[first], 2)) return "the relay has another number of crafts";
    return NULL;
}

int nt_rel(const World *w, int uid, Vec2d *r, double *rot) {
    int i = world_find_uid(w, uid);
    if (i < 0) return 0;
    *r = v2d_sub(w->crafts[i].pos, body_pos(w->crafts[i].soi, w->time));
    if (rot) *rot = w->crafts[i].rot;
    return 1;
}

void nt_note(NtPath *h, const World *w, int uid) {
    NtPoint *p = &h->p[h->n % NT_HIST];
    int i = world_find_uid(w, uid);
    if (i < 0) return;
    p->t = w->time;
    p->soi = w->crafts[i].soi;
    nt_rel(w, uid, &p->r, &p->rot);
    h->n++;
}

int nt_at(const NtPath *h, double t, Vec2d *r, double *rot) {
    int i, lo = h->n > NT_HIST ? h->n - NT_HIST : 0;
    for (i = h->n - 1; i > lo; i--) {
        const NtPoint *a = &h->p[(i - 1) % NT_HIST], *b = &h->p[i % NT_HIST];
        double f;
        if (a->t > t || b->t < t || b->t <= a->t) continue;
        f = (t - a->t) / (b->t - a->t);
        *r = v2d_add(v2d_scale(a->r, 1.0 - f), v2d_scale(b->r, f));
        if (rot) *rot = a->rot + wrap_angle(b->rot - a->rot) * f;
        return 1;
    }
    return 0;
}
