// flight_snd_logic.c - see flight_snd_logic.h.
#include "flight_snd_logic.h"

#include <string.h>

#include "../sim/bodies.h"
#include "../sim/heat.h"

static void add(FlightSnd *o, int id, float gain) {
    if (gain > o->gain[id]) o->gain[id] = gain;
}

static float gain_at(const World *w, const FlightEar *ear, int body, Vec2d pos, double t) {
    Vec2d here = ear->rel;
    if (body != ear->body)
        here = v2d_sub(v2d_add(here, body_pos(ear->body, w->time)), body_pos(body, w->time));
    return snd_dist_gain(v2d_len(v2d_sub(v2d_sub(pos, body_pos(body, t)), here)));
}

static void events(const World *w, const FlightEar *ear, FlightSnd *o) {
    int booms = 0, big = 0;
    float loud = 0.0f;
    for (int i = 0; i < w->nevents && i < WORLD_MAX_EVENTS; i++) {
        const WorldEvent *e = &w->events[i];
        int body = e->craft >= 0 && e->craft < WORLD_MAX_CRAFTS && w->crafts[e->craft].alive ? w->crafts[e->craft].soi : ear->body;
        if (e->type != EV_EXPLODE && e->type != EV_BURNUP && e->type != EV_SHATTER && e->type != EV_SEPARATE &&
            e->type != EV_CHUTE_OPEN && e->type != EV_CHUTE_RIP && e->type != EV_CHUTE_CUT && e->type != EV_DOCKED)
            continue;
        float g = gain_at(w, ear, body, e->pos, e->t);
        switch (e->type) {
        case EV_EXPLODE:
        case EV_BURNUP:   // a part burning up is a blast too (event_is_blast)
            booms++;
            if (e->size >= FSND_BIG) big = 1;
            if (g > loud) loud = g;
            break;
        case EV_SHATTER: add(o, SND_BOOM_SMALL, 0.6f * g); break;
        case EV_SEPARATE: add(o, SND_DECOUPLE, g); break;
        case EV_CHUTE_OPEN: add(o, SND_CHUTE, g); break;
        case EV_CHUTE_RIP: add(o, SND_CHUTE, 0.8f * g); break;
        case EV_CHUTE_CUT: add(o, SND_DECOUPLE, 0.5f * g); break;
        default: add(o, SND_DOCK, g); break;   // EV_DOCKED
        }
    }
    if (booms) add(o, big || booms >= FSND_BIG_N ? SND_BOOM_BIG : SND_BOOM_SMALL, loud);
}

// Thud or splash when the watched craft first touches, as loud as it was falling.
static void touchdown(const World *w, int own, FlightSndMem *m, FlightSnd *o) {
    const Craft *c = own >= 0 ? &w->crafts[own] : NULL;
    if (!c) {
        m->uid = 0;
        return;
    }
    if (m->uid == c->uid && c->grounded && !m->touching)
        add(o, c->floating ? SND_SPLASH : SND_THUD, snd_hit_gain(m->down));
    Vec2d up = v2d_norm(v2d_sub(c->pos, body_pos(c->soi, w->time)));
    m->uid = c->uid;
    m->touching = c->grounded;
    m->down = -(float)v2d_dot(v2d_sub(c->vel, body_vel(c->soi, w->time)), up);
}

void flight_snd_collect(const World *w, const FlightEar *ear, int own, int staged, FlightSndMem *mem, FlightSnd *o) {
    float thrust = 0.0f;
    memset(o, 0, sizeof *o);
    if (w->warpIndex <= WORLD_PHYS_WARP_MAX)   // faster than physics: engines do not burn by the step
        for (int i = 0; i < WORLD_MAX_CRAFTS; i++) {
            const Craft *c = &w->crafts[i];
            if (c->alive && c->thrustNow > 0.0f) thrust += (float)c->thrustNow * gain_at(w, ear, c->soi, c->pos, w->time);
        }
    o->engGain = snd_engine_gain(thrust, ear->air);
    o->engRate = snd_engine_rate(thrust);
    events(w, ear, o);
    if (staged) add(o, SND_STAGE, 1.0f);
    touchdown(w, own, mem, o);
}
