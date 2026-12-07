// autopilot_ctl.c - the autopilot's hands: steering, staging, warp choice, burn throttle.
// Everything here only reads the craft; ap_apply (autopilot.c) writes the controls.
#include <math.h>
#include "autopilot_int.h"
#include "bodies.h"
#include "physics.h"
#include "resources.h"
#include "simint.h"

#define AP_TAU 0.25       // s: turn-rate error is removed over this time
#define AP_WMAX 0.6       // rad/s: fastest turn asked for
#define AP_KP 1.2         // 1/s: turn rate per rad of heading error
#define AP_BRAKE 0.6      // share of the turn authority planned for stopping (no overshoot)

void ap_rel(const World *w, const Craft *c, Vec2d *r, Vec2d *v) {
    *r = v2d_sub(c->pos, body_pos(c->soi, w->time));
    *v = v2d_sub(c->vel, body_vel(c->soi, w->time));
}

int ap_orbit(const World *w, const Craft *c, Orbit *o) {
    Vec2d r, v;
    ap_rel(w, c, &r, &v);
    return orbit_from_state(o, c->soi, g_bodies[c->soi].gm, r, v, w->time) == 0;
}

Vec2d ap_nose(double rot) { return v2d(-sin(rot), cos(rot)); }

double ap_heading_of(Vec2d d) { return atan2(-d.x, d.y); }

double ap_off(const Craft *c, Vec2d d) {
    return fabs(wrap_angle(ap_heading_of(d) - c->rot));
}

const char *ap_turned_why(const Craft *c, int landing) {
    int i;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        PartKind k = g_parts[p->def].kind;
        if (!p->inv || !part_alive(p)) continue;
        if (k == PK_ENGINE || k == PK_SRB) return "ENGINES FACE THE WRONG WAY";
    }
    if (landing)
        for (i = 0; i < c->nparts; i++)
            if (c->parts[i].inv && part_alive(&c->parts[i]) && g_parts[c->parts[i].def].kind == PK_HEATSHIELD)
                return "SHIELD FACES THE WRONG WAY";
    return NULL;
}

// Gimbal torque per unit turn input at full throttle share `thr` (as physics_engines).
static double ap_gimbal_cap(const Craft *c, double thr) {
    double cap = 0.0;
    int i;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        double f;
        if (!part_alive(p) || !(p->state & PS_ACTIVE) || (p->state & PS_FLAMEOUT)) continue;
        if (d->kind == PK_SRB) f = (double)d->thrust;
        else if (d->kind == PK_ENGINE) f = (double)d->thrust * thr;
        else continue;
        cap += f * (double)d->gimbal * fabs((double)(p->y - c->com.y));
    }
    return cap;
}

// Time (s) a half turn takes, start and stop at rest (wheels + RCS, engine off).
double ap_flip_time(const Craft *c) {
    double wheel = res_powered(c) ? physics_wheel_torque(c) : 0.0, A, w;
    A = c->inertia > 0.0f ? (wheel + res_rcs_torque_cap(c, 0.0)) / (double)c->inertia : 0.0;
    if (A <= 1e-6) return 60.0;
    w = fmin(AP_WMAX, sqrt(AP_BRAKE * A * SKY_PI));   // top speed of the turn (as ap_steer_w plans it)
    w = SKY_PI / w + w / (AP_BRAKE * A);
    return w > 60.0 ? 60.0 : w;
}

void ap_steer_w(const Craft *c, double target, double wFF, double throttle, ApControl *k) {
    double wheel = res_powered(c) ? physics_wheel_torque(c) : 0.0, A, e, ae, wd, s, rin;
    k->heading = target;
    k->sas = 1;
    k->sasMode = SAS_HOLD;
    k->rotInput = 0.0f;
    if (c->inertia <= 0.0f) return;
    A = (wheel + ap_gimbal_cap(c, throttle) + res_rcs_torque_cap(c, 0.0)) / (double)c->inertia;   // rad/s^2 per unit input
    if (A <= 1e-9) return;
    e = wrap_angle(target - c->rot);
    ae = fabs(e);
    wd = AP_KP * ae;
    s = sqrt(AP_BRAKE * A * ae);
    if (s < wd) wd = s;
    if (wd > AP_WMAX) wd = AP_WMAX;
    if (e < 0.0) wd = -wd;
    wd += wFF;   // turn along with a spinning target
    if (wFF == 0.0 && ae < 0.002 && fabs(c->angv) < 0.002) return;   // on target: SAS damps what is left
    rin = (wd - c->angv) / (A * AP_TAU);
    if (rin > 1.0) rin = 1.0;
    if (rin < -1.0) rin = -1.0;
    k->rotInput = (float)rin;
}

void ap_steer(const Craft *c, double target, double throttle, ApControl *k) {
    ap_steer_w(c, target, 0.0, throttle, k);
}

double ap_accel(const Craft *c) {
    double f = 0.0;
    int i;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def];
        if (!part_alive(p) || !(p->state & PS_ACTIVE) || (p->state & PS_FLAMEOUT)) continue;
        if (d->kind == PK_ENGINE || d->kind == PK_SRB) f += (double)d->thrust;
    }
    return c->mass > 0.0f ? f / (double)c->mass : 0.0;
}

int ap_engine_ready(const Craft *c) {
    int i;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        PartKind k = g_parts[p->def].kind;
        if (!part_alive(p) || !(p->state & PS_ACTIVE)) continue;
        if (k == PK_SRB && p->fuel > 0.0f) return 1;
        if (k == PK_ENGINE) {
            float fu, cap;
            craft_fuel_group(c, i, &fu, &cap);
            if (fu > 0.0f) return 1;
        }
    }
    return 0;
}

static int ap_stage_has(const Craft *c, int s, int what) {
    int i;
    for (i = 0; i < c->nparts; i++) {
        PartKind k = g_parts[c->parts[i].def].kind;
        if (!part_alive(&c->parts[i]) || c->parts[i].stage != s) continue;
        if (what == 0 && (k == PK_ENGINE || k == PK_SRB)) return 1;
        if (what == 1 && k == PK_CHUTE) return 1;
    }
    return 0;
}

int ap_stage_useful(const Craft *c) {
    int s = c->nextStage;
    if (s > craft_max_stage(c)) return 0;
    if (ap_stage_has(c, s, 0)) return 1;
    return !ap_stage_has(c, s, 1) && ap_stage_has(c, s + 1, 0);
}

int ap_warp_for(double dt, double tLeft, int rails) {
    int L;
    for (L = world_warp_count - 1; L > 0; L--) {
        if (!rails && L > WORLD_PHYS_WARP_MAX) continue;
        if ((double)world_warp_levels[L] * dt * 3.0 < tLeft) return L;
    }
    return 0;
}

double ap_throttle_for(const Craft *c, double rem, double dtSim) {
    double a = ap_accel(c), t;
    if (rem <= 0.0) return 0.0;
    if (a <= 0.0) return 1.0;   // nothing lit yet: ask for thrust (staging follows)
    t = rem / (a * 0.6);        // full until ~0.6 s of burn is left, then ease off
    if (dtSim > 0.0 && t * a * dtSim > rem) t = rem / (a * dtSim);
    if (t > 1.0) t = 1.0;
    if (t < 0.002) t = 0.002;
    return t;
}

double ap_energy(const World *w, const Craft *c) {
    Vec2d r, v;
    ap_rel(w, c, &r, &v);
    return 0.5 * v2d_dot(v, v) - g_bodies[c->soi].gm / v2d_len(r);
}

Vec2d ap_circ_dv(const World *w, const Craft *c) {
    Vec2d r, v, e, t;
    double R, vc;
    ap_rel(w, c, &r, &v);
    R = v2d_len(r);
    e = v2d_scale(r, 1.0 / R);
    t = v2d(-e.y, e.x);
    if (v2d_cross(r, v) < 0.0) t = v2d_scale(t, -1.0);
    vc = sqrt(g_bodies[c->soi].gm / R);
    return v2d_sub(v2d_scale(t, vc), v);
}
