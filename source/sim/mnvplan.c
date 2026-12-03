// mnvplan.c - see mnvplan.h.
#include <math.h>
#include "bodies.h"
#include "mnvplan.h"

double mnv_orbit_end(const Orbit *o, double t0) {
    double soi = g_bodies[o->body].soi, R = g_bodies[o->body].radius, x;
    double end = isfinite(o->period) ? t0 + 20.0 * o->period : t0 + 1.0e9;
    if (o->body != BODY_SUN && soi < 1e299 && (!isfinite(o->ra) || o->ra > soi)) {
        x = orbit_time_to_radius(o, t0, soi, 1);
        if (x >= 0.0 && x - 1.0 < end) end = x - 1.0;
    }
    if (o->rp < R) {
        x = orbit_time_to_radius(o, t0, R, 0);
        if (x >= 0.0 && x - 1.0 < end) end = x - 1.0;
    }
    return end;
}

int mnv_seat(const MnvPredict *p, double tPrev, MnvFrame fr, int body, MnvSeat *s) {
    if (!p->ok) return 0;
    s->fr = fr;
    s->pass = 0;
    if (p->after.body == body) {
        s->base = p->after;
        s->tIn = tPrev;
        s->lo = tPrev + 1.0;
        s->hi = mnv_orbit_end(&s->base, s->lo);
        if (p->enc && p->tEnd - 1.0 < s->hi) s->hi = p->tEnd - 1.0;
    } else {
        if (p->enc && p->innerOk && p->child == body) {
            s->base = p->inner;
            s->fr.at = v2d_add(fr.at, p->childRel);
            s->pass = 1;
        } else if (p->exits && p->outerOk && p->outer.body == body) {
            s->base = p->outer;
            s->fr.from = body;
            s->fr.at = v2d(0.0, 0.0);
        } else return 0;
        s->tIn = p->tEnd;
        s->lo = p->tEnd + 1.0;
        s->hi = mnv_orbit_end(&s->base, s->lo);
    }
    if (s->hi < s->lo) s->hi = s->lo;
    return 1;
}

double mnv_seat_time(const MnvSeat *s, const MnvSeat *was, double t) {
    if (was && s->pass && was->pass && was->base.body == s->base.body)
        t += orbit_next_periapsis(&s->base, s->lo) - orbit_next_periapsis(&was->base, was->lo);
    if (!isfinite(t)) t = s->lo;
    return t < s->lo ? s->lo : t > s->hi ? s->hi : t;
}
