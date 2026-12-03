// collide_water.c - the sea (Earth only): buoyancy, water drag and splash impacts.
// Every part is a round-ish body of volume 0.785 * w * h * min(w, h) (astronaut 0.24), cut into 3 x 3 cells;
// each cell below sea level is pushed up by the water it displaces (applied at the cell,
// so a craft rights itself) and dragged by the water it moves through. Hitting the sea
// faster than WATER_TOL_MUL x the part's crash tolerance still breaks it, the hardest hit parts first and as
// many as a crash on the ground would break (collide_crash_left).
#include <math.h>
#include "collide.h"
#include "bodies.h"
#include "terrain.h"
#include "simint.h"

#define WATER_RHO 1000.0   // kg/m^3
#define WATER_CD 1.0       // quadratic drag coefficient of a cell
#define WATER_LIN 2.5      // 1/s linear drag per submerged volume: settles the bobbing
#define WATER_RATE 60.0    // 1/s: water drag never stops the craft faster (stable sub-steps)
#define WATER_TOL_MUL 2.5  // the sea forgives this much more impact speed than the ground
#define SPLASH_TANG 0.25   // skimming along the surface counts this much as impact
#define VOL_FILL 0.785     // pi / 4: round section
#define VOL_FILL_EVA 0.24  // a person is thinner than their box: floats about 3/4 under, head and shoulders out

typedef struct {
    Vec2d fd;        // drag force sum (limited at the end)
    double td;       // drag torque sum
    float hit[CRAFT_MAX_PARTS];   // (hit / tolerance)^2 of the parts hit too hard, else 0
    int nhard;
    double vmax2;    // hardest of them, (m/s)^2
} WaterDrag;

// One part: buoyancy straight into out, drag into wd. Returns 1 if the part touches water.
static int water_part(Craft *c, int pi, Vec2d r, Vec2d v, double cs, double sn, double angv,
                      double Rs, double grav, int checkImpacts, WaterDrag *wd, ContactOut *out) {
    Part *p = &c->parts[pi];
    float cx, cy, pw, ph;
    double mn, vcell, acell, lx, ly, ext, worst = 0.0, depth0;
    Vec2d d0, q0, e0;
    int i, j, wet = 0;
    part_rect(p, &cx, &cy, &pw, &ph);
    lx = (double)cx - (double)c->com.x;
    ly = (double)cy - (double)c->com.y;
    d0 = v2d(lx * cs - ly * sn, lx * sn + ly * cs);
    q0 = v2d_add(r, d0);
    e0 = v2d_norm(q0);
    // half height of the part along "up": its two axes projected on the radius
    ext = 0.5 * ((double)pw * fabs(cs * e0.x + sn * e0.y) + (double)ph * fabs(-sn * e0.x + cs * e0.y));
    depth0 = Rs - v2d_len(q0);
    if (depth0 < -ext) return 0;                                    // whole part above the sea
    if (terrain_height(c->soi, atan2(q0.y, q0.x)) >= Rs - g_bodies[c->soi].radius) return 0;   // on land
    mn = pw < ph ? (double)pw : (double)ph;
    vcell = (c->kind == CRAFT_ASTRONAUT ? VOL_FILL_EVA : VOL_FILL) * (double)pw * (double)ph * mn / 9.0;
    acell = 0.5 * ((double)pw + (double)ph) * mn / 3.0;
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++) {
            double ax = lx + (double)(i - 1) * (double)pw / 3.0, ay = ly + (double)(j - 1) * (double)ph / 3.0;
            Vec2d d = v2d(ax * cs - ay * sn, ax * sn + ay * cs), q = v2d_add(r, d), e, vp, f;
            double Rq = v2d_len(q), frac = clampd((Rs - Rq) / (2.0 * ext / 3.0) + 0.5, 0.0, 1.0), sp, k;
            if (frac <= 0.0) continue;
            wet = 1;
            e = v2d_scale(q, 1.0 / Rq);
            f = v2d_scale(e, WATER_RHO * grav * vcell * frac);       // buoyancy
            out->force = v2d_add(out->force, f);
            out->torque += v2d_cross(d, f);
            vp = v2d(v.x - angv * d.y, v.y + angv * d.x);
            sp = v2d_len(vp);
            k = 0.5 * WATER_RHO * WATER_CD * acell * frac * sp + WATER_LIN * WATER_RHO * vcell * frac;
            f = v2d_scale(vp, -k);
            wd->fd = v2d_add(wd->fd, f);
            wd->td += v2d_cross(d, f);
            if (frac < 1.0) {   // a cell crossing the surface: how hard does it hit the water?
                double vin = -v2d_dot(vp, e), vt = v2d_dot(vp, v2d_perp(e)), s2;
                if (vin < 0.0) vin = 0.0;
                s2 = vin * vin + SPLASH_TANG * SPLASH_TANG * vt * vt;
                if (s2 > worst) worst = s2;
            }
        }
    if (wet && checkImpacts) {
        double tol = (double)g_parts[p->def].crashTol * WATER_TOL_MUL;
        if (worst > tol * tol) {
            wd->hit[pi] = (float)(worst / (tol * tol));
            wd->nhard++;
            if (worst > wd->vmax2) wd->vmax2 = worst;
        }
    }
    return wet;
}

// Breaks the parts that hit the water hardest, as many as this crash still may.
static void splash_break(World *w, int ci, Vec2d r, double cs, double sn, WaterDrag *wd) {
    Craft *c = &w->crafts[ci];
    int left = collide_crash_left(w, c, sqrt(wd->vmax2), wd->nhard), i, b;
    for (; left > 0; left--) {
        Part *p;
        float cx, cy, pw, ph;
        double lx, ly;
        for (i = b = 0; i < c->nparts; i++)
            if (wd->hit[i] > wd->hit[b]) b = i;
        p = &c->parts[b];
        wd->hit[b] = 0.0f;
        p->state |= PS_DESTROYED;
        c->needSplit = 1;
        c->crashN++;
        part_rect(p, &cx, &cy, &pw, &ph);
        lx = (double)cx - (double)c->com.x;
        ly = (double)cy - (double)c->com.y;
        world_push_event(w, EV_EXPLODE,
                         v2d_add(body_pos(c->soi, w->time), v2d_add(r, v2d(lx * cs - ly * sn, lx * sn + ly * cs))),
                         c->vel, pw > ph ? pw : ph, ci, p->def);
    }
}

void collide_water(World *w, int ci, Vec2d r, Vec2d v, double rot, double angv, int checkImpacts,
                   ContactOut *out) {
    Craft *c = &w->crafts[ci];
    const Body *b = &g_bodies[c->soi];
    double sea = terrain_sea_level(c->soi), Rs, R, cs, sn, grav, lim, fl, tl;
    WaterDrag wd;
    int i;
    if (sea <= TERRAIN_NO_SEA || c->mass <= 0.0f) return;
    Rs = b->radius + sea;
    R = v2d_len(r);
    if (R - Rs > (double)c->halfExtent + 0.5) return;   // the whole craft is above the sea
    cs = cos(rot);
    sn = sin(rot);
    grav = b->gm / (R * R);
    wd.fd = v2d(0.0, 0.0);
    wd.td = 0.0;
    wd.nhard = 0;
    wd.vmax2 = 0.0;
    for (i = 0; i < c->nparts; i++) {
        wd.hit[i] = 0.0f;
        if (!part_alive(&c->parts[i])) continue;
        out->wet += water_part(c, i, r, v, cs, sn, angv, Rs, grav, checkImpacts, &wd, out);
    }
    if (wd.nhard) splash_break(w, ci, r, cs, sn, &wd);
    // explicit sub-steps: drag may at most stop the craft at WATER_RATE (else it overshoots)
    fl = v2d_len(wd.fd);
    lim = WATER_RATE * (double)c->mass * v2d_len(v);
    if (fl > lim) wd.fd = v2d_scale(wd.fd, lim / fl);
    tl = fabs(wd.td);
    lim = WATER_RATE * (double)c->inertia * fabs(angv);
    if (tl > lim) wd.td *= lim / tl;
    out->force = v2d_add(out->force, wd.fd);
    out->torque += wd.td;
}
