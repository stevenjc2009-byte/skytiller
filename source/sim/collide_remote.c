// collide_remote.c - my craft against another player's copy (docs/MULTIPLAYER.md, Crashes).
//
// Both consoles see the contact, each with its own craft live and the other as a copy, and each
// moves and damages only its own. The first contact of a pair is an IMPACT: the full two-body impulse
// is worked out, my share is applied, the copy gets its share as a guess, and a HIT goes to the owner
// (who uses it only if its own console missed the contact). Contacts right after that are a REST: no bounce, no HIT,
// each side takes its own share of the push, so leaning and standing on each other stays quiet.
#include <math.h>
#include "collide_craft.h"
#include "collide_int.h"
#include "remote.h"
#include "net_hit.h"
#include "simint.h"
#include "staging.h"

#define IMPACT_V 0.15       // m/s: a slower first touch is a REST
#define AGAIN_V 4.0         // m/s: faster than this it is a crash even while they lean on each other
#define HOLD_S 0.5          // s the copy follows my guess after an impact
#define MAX_DV 500.0        // m/s: the most one HIT may change a craft's speed

static double warp_k(const World *w) {
    return w->warpIndex >= 0 && w->warpIndex <= WORLD_PHYS_WARP_MAX ? (double)world_warp_levels[w->warpIndex] : 1.0;
}

int net_touched(const World *w, const Craft *c, int uid, double window) {
    int i;
    for (i = 0; i < 2; i++)
        if (c->netTouch[i] == uid && fabs(w->time - c->netTouchT[i]) < window * warp_k(w)) return 1;
    return 0;
}

void net_touch(const World *w, Craft *c, int uid) {
    int i = c->netTouch[0] == uid ? 0 : c->netTouch[1] == uid ? 1 : c->netTouchT[0] <= c->netTouchT[1] ? 0 : 1;
    if (c->netTouch[i] != uid) { c->netHitV[i] = 0.0f; c->netHitT[i] = 0.0; }
    c->netTouch[i] = uid;
    c->netTouchT[i] = w->time;
}

// Closing speed of the crash of this pair around time t; 0 = there was none.
static double crash_v(const World *w, const Craft *c, int uid, double t) {
    int i;
    for (i = 0; i < 2; i++)
        if (c->netTouch[i] == uid && fabs(t - c->netHitT[i]) < NET_SAME_S * warp_k(w)) return (double)c->netHitV[i];
    return 0.0;
}

static void note_crash(Craft *c, int uid, double t, double v) {
    int i = c->netTouch[0] == uid ? 0 : 1;           // after net_touch: it is one of the two
    c->netHitT[i] = t;
    c->netHitV[i] = (float)v;
}

// A new crash, or the end of one that was already dealt with? A copy may go on through my craft for a
// moment, until its owner knows: that must not break everything behind the first part.
static int new_crash(const World *w, const Craft *m, int uid, double vin) {
    double v = crash_v(w, m, uid, w->time);
    if (vin <= IMPACT_V) return 0;
    if (v > 0.0) return vin > 2.0 * v + 1.0;
    return vin > AGAIN_V || !net_touched(w, m, uid, NET_TOUCH_S);
}

static void note_hit(World *w, const Craft *m, const Craft *r, int pm, int pr, double vin, double vt, Vec2d rel, Vec2d J) {
    NetHit *o;
    double j = v2d_len(J);
    Vec2d q = v2d_rot(rel, -r->rot);
    if (w->net.nhits >= WORLD_NET_HITS || j <= 0.0) return;
    o = &w->net.hits[w->net.nhits++];
    o->from = m->uid;
    o->to = r->uid;
    o->partFrom = pm;
    o->partTo = pr;
    o->vin = (float)vin;
    o->vt = (float)vt;
    o->px = (float)q.x;
    o->py = (float)q.y;
    o->nx = (float)(J.x / j);
    o->ny = (float)(J.y / j);
    o->impulse = (float)j;
    o->t = w->time;
}

static void kick(Craft *c, Vec2d arm, Vec2d J, double im, double ii) {
    c->vel = v2d_add(c->vel, v2d_scale(J, im));
    c->angv += v2d_cross(arm, J) * ii;
}

int collide_remote_contact(World *w, int ia, int ib, const CcHit *h, double dt, double f, int soft, int port) {
    Craft *A = &w->crafts[ia], *B = &w->crafts[ib];
    int aMine = !A->remote;
    Craft *M = aMine ? A : B, *R = aMine ? B : A;
    double k = dt * (1.0 - f), rotA = A->rot - A->angv * k;
    Vec2d posA = v2d_sub(A->pos, v2d_scale(A->vel, k)), posB = v2d_sub(B->pos, v2d_scale(B->vel, k));
    Vec2d n = v2d_rot(v2d((double)h->nx, (double)h->ny), rotA), tg;   // n: from M to R below
    Vec2d pc = v2d_add(posA, v2d_rot(v2d((double)h->px, (double)h->py), rotA));
    Vec2d posM = aMine ? posA : posB, armM, armR, vr, J = { 0.0, 0.0 };
    int pm = aMine ? h->ia : h->ib, pr = aMine ? h->ib : h->ia, impact, wall;
    double iM, jM, iR, jR, vn, vt, vin, den, j = 0.0, jt = 0.0, e, c1, c2, share, rotM = M->rot - M->angv * k;
    if (M->kind == CRAFT_ROCKET && R->kind == CRAFT_ASTRONAUT) return 0;   // its own console keeps it out of my ship
    if (!aMine) n = v2d_scale(n, -1.0);
    tg = v2d_perp(n);
    armM = v2d_sub(pc, posM);
    armR = v2d_sub(pc, aMine ? posB : posA);
    vr = v2d_sub(v2d(R->vel.x - R->angv * armR.y, R->vel.y + R->angv * armR.x),
                 v2d(M->vel.x - M->angv * armM.y, M->vel.y + M->angv * armM.x));
    vn = v2d_dot(vr, n);
    vt = v2d_dot(vr, tg);
    vin = vn < 0.0 ? -vn : 0.0;
    impact = !soft && !port && new_crash(w, M, R->uid, vin);
    if (M->parked && vin < NC_REST_V) return 0;               // a parked craft of mine is not woken by leaning
    wall = soft || ((R->parked || R->grounded) && vin < NC_REST_V);
    if (M->parked) { M->parked = 0; M->restFrames = 0; }
    iM = 1.0 / (double)M->mass;
    jM = 1.0 / (double)M->inertia;
    iR = wall ? 0.0 : 1.0 / (double)R->mass;
    jR = wall ? 0.0 : 1.0 / (double)R->inertia;
    if (impact) {
        double s = collide_craft_share(M->parts[pm].def, R->parts[pr].def);
        collide_craft_smash(w, aMine ? ia : ib, pm, pc, vin * s, fabs(vt) * s, v2d_scale(n, -1.0));
    }
    c1 = v2d_cross(armM, n);
    c2 = v2d_cross(armR, n);
    den = iM + iR + c1 * c1 * jM + c2 * c2 * jR;
    if (vn < 0.0 && den > 0.0) {
        e = impact && vin >= NC_E_MIN_V ? NC_E : 0.0;
        j = -(1.0 + e) * vn / den;
        c1 = v2d_cross(armM, tg);
        c2 = v2d_cross(armR, tg);
        den = iM + iR + c1 * c1 * jM + c2 * c2 * jR;
        jt = port ? 0.0 : clampd(-vt / den, -NC_MU * j, NC_MU * j);
        J = v2d_add(v2d_scale(n, j), v2d_scale(tg, jt));      // on R; M takes the opposite
        kick(M, armM, v2d_scale(J, -1.0), iM, jM);
        if (impact) {
            R->netV0 = v2d_sub(R->vel, body_vel(R->soi, w->time));
            kick(R, armR, J, iR, jR);
            R->netV1 = v2d_sub(R->vel, body_vel(R->soi, w->time));
            if (iR > 0.0) { R->parked = 0; R->onRails = 0; R->grounded = 0; R->netHold = w->time + HOLD_S * warp_k(w); }
            note_hit(w, M, R, pm, pr, vin, fabs(vt), armR, J);
        }
    }
    net_touch(w, M, R->uid);
    if (impact) note_crash(M, R->uid, w->time, vin);
    share = wall ? 1.0 : (M->grounded && !R->grounded) ? 0.0 : iM / (iM + iR);
    if (!port && (double)h->depth > NC_SLOP)
        posM = v2d_sub(posM, v2d_scale(n, ((double)h->depth - NC_SLOP) * NC_PUSH * share));
    M->pos = v2d_add(posM, v2d_scale(M->vel, k));
    M->rot = rotM + M->angv * k;
    return 1;
}

int net_hit_apply(World *w, const NetHit *o) {
    int ci = world_find_uid(w, o->to), k, best = -1;
    Craft *c;
    Vec2d arm, pc, n, J;
    double j, lim, bd = 1e30, own, t = o->t;
    if (ci < 0 || w->crafts[ci].remote) return 0;
    c = &w->crafts[ci];
    if (!(fabs(t - w->time) < 10.0 * warp_k(w))) t = w->time;
    own = crash_v(w, c, o->from, t);
    if (own > 0.0 && own >= 0.5 * (double)o->vin) return 0;   // my console saw this crash itself
    net_touch(w, c, o->from);
    note_crash(c, o->from, t, (double)o->vin);
    if (c->kind == CRAFT_ASTRONAUT || c->mass <= 0.0f || c->inertia <= 0.0f) return 0;
    n = v2d((double)o->nx, (double)o->ny);
    if (v2d_len(n) < 0.5 || v2d_len(n) > 1.5) return 0;
    n = v2d_norm(n);
    arm = v2d((double)o->px, (double)o->py);
    lim = (double)c->halfExtent + 12.0;
    if (v2d_len(arm) > lim) arm = v2d_scale(v2d_norm(arm), lim);
    arm = v2d_rot(arm, c->rot);
    pc = v2d_add(c->pos, arm);
    j = clampd((double)o->impulse, 0.0, MAX_DV * (double)c->mass);
    if (own > 0.0) j *= 1.0 - own / (double)o->vin;
    J = v2d_scale(n, j);
    if (c->parked || c->onRails) { c->parked = 0; c->onRails = 0; c->restFrames = 0; }
    kick(c, arm, J, 1.0 / (double)c->mass, 1.0 / (double)c->inertia);
    if (c->angv > 50.0 || c->angv < -50.0) c->angv = clampd(c->angv, -50.0, 50.0);
    if (o->partTo >= 0 && o->partTo < c->nparts && part_alive(&c->parts[o->partTo])) best = o->partTo;
    else
        for (k = 0; k < c->nparts; k++) {                     // its part list changed meanwhile: the nearest part
            Vec2d q = v2d_rot(arm, -c->rot);
            double dx = (double)(c->parts[k].x - c->com.x) - q.x, dy = (double)(c->parts[k].y - c->com.y) - q.y;
            if (part_alive(&c->parts[k]) && dx * dx + dy * dy < bd) { bd = dx * dx + dy * dy; best = k; }
        }
    if (best >= 0) {
        int fi = world_find_uid(w, o->from);   // the part that hit it, if it is still there
        double s = fi >= 0 && o->partFrom >= 0 && o->partFrom < w->crafts[fi].nparts
                       ? collide_craft_share(c->parts[best].def, w->crafts[fi].parts[o->partFrom].def) : 1.0;
        collide_craft_smash(w, ci, best, pc, (double)o->vin * s, (double)o->vt * s, n);
    }
    if (c->needSplit) world_split(w, ci, NULL);
    return 1;
}
