// nb_fly.c - what the bot's pilot does each frame before the world steps: a gravity-turn ascent (the
// same controller as the game's flight tests), a heading hold, a pitch hold, the docking autopilot.
#include <math.h>
#include <string.h>
#include "netbot.h"
#include "sim/bodies.h"
#include "sim/resources.h"

static Craft *mine(Bot *b) {
    Craft *c;
    if (b->w->active < 0 || b->w->active >= WORLD_MAX_CRAFTS) return NULL;
    c = &b->w->crafts[b->w->active];
    return c->alive && !c->remote ? c : NULL;
}

static int flamed_out(const Craft *c) {
    int i, lit = 0;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (g_parts[p->def].kind == PK_ENGINE && (p->state & PS_ACTIVE)) {
            lit = 1;
            if (!(p->state & PS_FLAMEOUT)) return 0;
        }
    }
    return lit;
}

void nb_ascend_start(Bot *b, double pe) {
    Craft *c = mine(b);
    b->ascent = 1;
    b->ascPe = pe;
    b->holdOn = b->pitchOn = 0;
    if (c && c->throttle <= 0.0f) { c->throttle = 1.0f; world_stage(b->w); }
}

int nb_ascend_done(const Bot *b) { return b->ascent == 0 || b->ascent >= 4; }

// phase 1 climb (gravity turn), 2 coast, 3 circularise, 4 done
static void ascent_step(Bot *b, Craft *c) {
    const Body *e = &g_bodies[BODY_EARTH];
    World *w = b->w;
    Vec2d r, v, up;
    double alt, ang, upAng, pitch, vr, ap, pe, apTarget = b->ascPe + 8000.0;
    if (c->soi != BODY_EARTH) { b->ascent = 4; return; }
    r = v2d_sub(c->pos, body_pos(BODY_EARTH, w->time));
    v = v2d_sub(c->vel, body_vel(BODY_EARTH, w->time));
    alt = v2d_len(r) - e->radius;
    ang = atan2(r.y, r.x);
    upAng = ang - SKY_PI * 0.5;
    vr = v2d_dot(v, v2d_norm(r));
    ap = c->orbit.ra - e->radius;
    pe = c->orbit.rp - e->radius;
    up = v2d_norm(r);
    (void)up;
    if (flamed_out(c) && c->throttle > 0.0f) world_stage(w);
    c = &w->crafts[w->active];
    if (b->ascent == 1) {
        double f = (alt - 500.0) / 36000.0;
        f = f < 0.0 ? 0.0 : (f > 1.0 ? 1.0 : f);
        pitch = 1.50 * pow(f, 0.55);
        nb_steer(c, upAng - pitch);
        c->throttle = 1.0f;
        if (ap > apTarget) { b->ascent = 2; c->throttle = 0.0f; }
    } else if (b->ascent == 2) {
        Vec2d pg = v2d_norm(v);
        nb_steer(c, atan2(-pg.x, pg.y));
        c->throttle = 0.0f;
        if (alt > e->atmoHeight && ap < apTarget - 1500.0) c->throttle = 1.0f;
        if (vr < 80.0 && alt > e->atmoHeight) b->ascent = 3;
    } else if (b->ascent == 3) {
        Vec2d er = v2d_norm(r), tg = v2d(-er.y, er.x), dir;
        double pu = -vr / 120.0;
        if (v2d_dot(v, tg) < 0.0) tg = v2d_scale(tg, -1.0);
        pu = pu < -0.3 ? -0.3 : (pu > 0.7 ? 0.7 : pu);
        dir = v2d_add(v2d_scale(tg, cos(pu)), v2d_scale(er, sin(pu)));
        nb_steer(c, atan2(-dir.x, dir.y));
        c->throttle = 1.0f;
        if (pe > b->ascPe + 1500.0) { c->throttle = 0.0f; b->ascent = 4; c->rotInput = 0.0f; }
    }
}

void nb_fly_step(Bot *b) {
    Craft *c = mine(b);
    if (!c) {
        b->ascent = 0;
        if (b->apOn && netsync_riding(b->ns) >= 0) {   // docked to the other player's craft: the game stops its autopilot too
            nb_say(b, "autopilot off: riding");
            b->apOn = 0;
            netsync_want_warp(b->ns, 0);
        }
        return;
    }
    if (b->apOn) {
        ApControl k;
        ap_update(&b->ap, b->w, NB_DT, &k);
        ap_apply(b->w, &k);
        netsync_want_warp(b->ns, (uint8_t)(k.warp < 0 ? 0 : k.warp));
        if (strcmp(k.status, b->apStatus)) {
            strncpy(b->apStatus, k.status, sizeof b->apStatus - 1);
            nb_say(b, "ap status '%s' warp=%d now=%d", k.status, k.warp, b->w->warpIndex);
        }
        if (k.done || k.failed || !ap_running(&b->ap)) {
            nb_say(b, "autopilot %s '%s'", k.done ? "done" : "ended", k.status);
            b->apOn = 0;
        }
        return;
    }
    if (b->ascent && b->ascent < 4) { ascent_step(b, c); return; }
    if (b->holdOn) nb_steer(c, b->holdAng);
    else if (b->pitchOn) {
        Vec2d r = v2d_sub(c->pos, body_pos(c->soi, b->w->time));
        nb_steer(c, atan2(r.y, r.x) - SKY_PI * 0.5 - b->pitchDeg * SKY_PI / 180.0);
    }
}
