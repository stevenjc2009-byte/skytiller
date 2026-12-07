// remote_own.c - who owns which craft in a shared World: adding, taking over, giving away, time
// jumps, and the validity check. See remote.h.
#include <math.h>
#include <string.h>
#include "remote.h"
#include "world_int.h"
#include "dock.h"
#include "debris_class.h"
#include "simint.h"

int world_count_mine(const World *w) {
    int i, n = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        n += c->alive ? !c->remote : i == w->active;
    }
    return n;
}

int world_find_uid(const World *w, int uid) {
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w->crafts[i].alive && w->crafts[i].uid == uid) return i;
    return -1;
}

static void clear_net(Craft *c) {
    c->netAcc = c->netErr = v2d(0.0, 0.0);
    c->netErrRot = c->netT = c->netHold = 0.0;
    c->netTouch[0] = c->netTouch[1] = 0;
    c->netTouchT[0] = c->netTouchT[1] = 0.0;
    c->netHitT[0] = c->netHitT[1] = 0.0;
    c->netHitV[0] = c->netHitV[1] = 0.0f;
    c->netV0 = c->netV1 = v2d(0.0, 0.0);
}

// The farthest debris of mine goes; never a ship or an astronaut, a KEEP-marked craft or one with crew aboard.
static int drop_my_debris(World *w) {
    const Craft *a = (w->active >= 0 && w->active < WORLD_MAX_CRAFTS) ? &w->crafts[w->active] : NULL;
    double best = -1.0;
    int i, pick = -1;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        double d;
        if (!c->alive || c->remote || i == w->active || c->kind != CRAFT_DEBRIS || c->needSplit || craft_kept(c) || c->crew > 0) continue;
        d = a ? v2d_len(v2d_sub(c->pos, a->pos)) : 0.0;
        if (d > best) { best = d; pick = i; }
    }
    if (pick >= 0) w->crafts[pick].alive = 0;
    return pick;
}

void world_trim_mine(World *w) {
    while (w->net.cap > 0 && world_count_mine(w) > w->net.cap && drop_my_debris(w) >= 0) {}
}

int world_add_remote(World *w, const Craft *c, int owner) {
    int i = world_find_uid(w, c->uid);
    if (i >= 0) {
        if (!w->crafts[i].remote) return -1;   // mine: never overwritten by somebody else's bytes
    } else {
        for (i = 0; i < WORLD_MAX_CRAFTS; i++)
            if (!w->crafts[i].alive && i != w->active) break;
        if (i == WORLD_MAX_CRAFTS) i = drop_my_debris(w);
        if (i < 0) { w->net.refused++; return -1; }
    }
    w->crafts[i] = *c;
    w->crafts[i].alive = 1;
    w->crafts[i].needSplit = 0;
    clear_net(&w->crafts[i]);
    w->crafts[i].remote = owner;
    return i;
}

int world_add_craft_mine(World *w, const Craft *c) {
    int keep = w->active, i;
    if (keep >= 0 && keep < WORLD_MAX_CRAFTS && !w->crafts[keep].alive) w->active = -1;   // the wreck's slot is free to use
    if (w->net.cap > 0 && world_count_mine(w) >= w->net.cap && drop_my_debris(w) < 0) {   // never drops a ship
        w->active = keep;
        return -1;
    }
    i = world_add_craft(w, c);
    if (i >= 0) clear_net(&w->crafts[i]);
    w->active = keep;
    return i;
}

void world_take_over(World *w, int ci) {
    Craft *c = &w->crafts[ci];
    if (!c->alive || !c->remote) return;
    c->remote = 0;
    c->rotInput = c->rcsX = c->rcsY = 0.0f;
    c->evaWalkDir = 0;
    c->evaClimb = 0.0f;
    c->evaHost = 0;
    c->restFrames = c->grounded ? 100000 : 0;
    c->dockLock = DOCK_LOCK_S;
    c->throttle = 0.0f;       // nobody is at the stick
    clear_net(c);
}

void world_give_away(World *w, int ci, int player) {
    Craft *c = &w->crafts[ci];
    int i;
    if (!c->alive || c->remote) return;
    if (ci == w->active) world_release_controls(w);
    clear_net(c);
    c->remote = player;
    c->netT = w->time;
    if (ci != w->active) return;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)   // the screen points at its slot: move the craft, leave the slot empty
        if (!w->crafts[i].alive) break;
    if (i == WORLD_MAX_CRAFTS) { w->active = -1; return; }
    w->crafts[i] = *c;
    c->alive = 0;
}

int world_can_jump(const World *w) {
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        if (!c->alive || c->remote || c->parked || c->onRails) continue;
        if (c->grounded && c->restFrames >= 30) continue;
        if (!world_rails_ok(w, c)) return 0;
    }
    return 1;
}

static void shift(World *w, Craft *c, double t0) {   // keeps its place relative to its body
    Vec2d r = v2d_sub(c->pos, body_pos(c->soi, t0)), v = v2d_sub(c->vel, body_vel(c->soi, t0));
    c->pos = v2d_add(body_pos(c->soi, w->time), r);
    c->vel = v2d_add(body_vel(c->soi, w->time), v);
}

int world_jump(World *w, double t, int force) {
    double t0 = w->time;
    Craft *a = (w->active >= 0 && w->active < WORLD_MAX_CRAFTS) ? &w->crafts[w->active] : NULL;
    int i, why;
    if (!isfinite(t) || (!force && !world_can_jump(w))) return 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        Craft *c = &w->crafts[i];
        if (c->alive && !c->remote && !c->parked && !c->grounded && !c->onRails && world_rails_ok(w, c) &&
            !world_put_on_rails(w, c) && !force) return 0;
    }
    if (a && a->alive && a->onRails && t > t0) {   // never carries the flown ship into air or past a SOI edge
        double s = world_next_stop(a, t0, t - t0, &why);
        if (s >= t0 && s < t) t = s;
    }
    w->time = t;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        Craft *c = &w->crafts[i];
        if (!c->alive) continue;
        if (c->parked) world_move_parked(w, i, t > t0 ? t - t0 : 0.0);
        else if (c->grounded) shift(w, c, t0);
        else if (c->onRails && t >= t0) world_move_rails(w, i, t0);
        else if (c->onRails) {   // back along the same path
            Vec2d r, v;
            orbit_state_at(&c->orbit, t, &r, &v);
            c->pos = v2d_add(body_pos(c->soi, t), r);
            c->vel = v2d_add(body_vel(c->soi, t), v);
        } else if (c->remote && t >= t0) remote_coast(w, i, t0);
        else shift(w, c, t0);
    }
    if (a && a->alive && w->warpIndex <= WORLD_PHYS_WARP_MAX) a->onRails = 0;
    return 1;
}

static int fin(double v) { return isfinite(v) && fabs(v) < 1e16; }

static const char *check_craft(const Craft *c) {
    int i;
    if (c->nparts < 1 || c->nparts > CRAFT_MAX_PARTS) return "part count";
    if (c->soi < 0 || c->soi >= BODY_COUNT) return "soi";
    if ((unsigned)c->kind > CRAFT_ASTRONAUT) return "kind";
    if (!fin(c->pos.x) || !fin(c->pos.y) || !fin(c->vel.x) || !fin(c->vel.y) || !fin(c->rot) || !fin(c->angv))
        return "state not finite";
    if (!(c->mass > 0.0f) || !isfinite(c->mass) || !isfinite(c->inertia) || !isfinite(c->halfExtent)) return "mass";
    if (c->crew < 0 || c->crew > 255) return "crew";
    if (c->onRails && c->parked) return "rails and parked";
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (p->def >= P_COUNT) return "part id";
        if (p->parent < -1 || p->parent >= c->nparts || p->parent == i) return "parent";
        if (p->dockWith > c->nparts || (p->dockWith && c->parts[p->dockWith - 1].dockWith != i + 1)) return "dock pair";
        if (!isfinite(p->x) || !isfinite(p->y) || !isfinite(p->fuel) || p->fuel < -1.0f || !isfinite(p->temp)) return "part values";
    }
    return NULL;
}

const char *world_check(const World *w) {
    int i, j;
    if (!isfinite(w->time)) return "time";
    if (w->active < -1 || w->active >= WORLD_MAX_CRAFTS) return "active";
    if (w->active >= 0 && w->crafts[w->active].alive && w->crafts[w->active].remote) return "active is remote";
    if (w->nflags < 0 || w->nflags > WORLD_MAX_FLAGS || w->nevents < 0 || w->nevents > WORLD_MAX_EVENTS) return "counts";
    if (w->warpIndex < 0 || w->warpIndex >= world_warp_count) return "warp";
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const char *s;
        if (!w->crafts[i].alive) continue;
        if ((s = check_craft(&w->crafts[i])) != NULL) return s;
        for (j = i + 1; j < WORLD_MAX_CRAFTS; j++)
            if (w->crafts[j].alive && w->crafts[j].uid == w->crafts[i].uid) return "uid twice";
    }
    return NULL;
}
