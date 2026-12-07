// test_audit_aulegs.c - landing legs have a FIXED length (2026-12-07: "when the lander lands the legs
// automatically extend. Don't do that. They should stay at a fixed extension, and then it lands and then
// balances"). Before this, legs.c legs_adapt() trimmed every deployed leg (+20% / -30%, Part.aux) while the craft
// touched the ground. Now: part_leg_trim() is 0 whatever Part.aux holds, a deployed leg never changes, old saves
// with a trim in aux load with the standard legs, and the landers settle on their fixed feet (slope sweep).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/terrain.h"
#include "sim/starters.h"
#include "sim/legs.h"
#include "sim/resources.h"
#include "sim/autopilot_int.h"
#include "game/worldsave_int.h"

static World s_w;

static double slope_at(int body, double ang) {
    double s;
    terrain_height_slope(body, ang, &s);
    return atan(s / (g_bodies[body].radius + terrain_height(body, ang)));
}

// Dry ground within 6 m of which the slope stays lo..hi degrees; -1 when there is none.
static double find_slope(int body, double lo, double hi) {
    double R = g_bodies[body].radius, step = R < 3000.0 ? 0.1 / R : 2.0 / R, a;
    for (a = 0.3; a < 6.2; a += step) {
        int k, ok = 1;
        for (k = -6; k <= 6 && ok; k += 2) {
            double b = a + k * 1.0 / R, d = fabs(slope_at(body, b)) * 180.0 / SKY_PI;
            ok = d >= lo && d <= hi && !terrain_sea_at(body, b);
        }
        if (ok) return a;
    }
    return -1.0;
}

static void legs_out(Craft *c) {
    int j;
    for (j = 0; j < c->nparts; j++)
        if (g_parts[c->parts[j].def].kind == PK_LEGS) {
            c->parts[j].state |= PS_ACTIVE;
            c->parts[j].anim = 1.0f;
        }
    craft_recompute(c);
}

// Pod + tank + a mirrored pair of legs `leg` on its sides (the same test lander as test_legs.c).
static int lander(int leg) {
    Craft bp;
    int p, t, ci, big = leg == P_LEGS_XL, small = leg == P_LEGS_S || leg == P_LEGS;
    blueprint_clear(&bp);
    p = blueprint_place_root(&bp, big ? P_POD_CITADEL : small ? P_POD1 : P_POD3);
    t = blueprint_attach(&bp, big ? P_TANK_3x4 : small ? P_TANK_2x2 : P_TANK_2x4, p, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, leg, t, ATT_SIDE_R, blueprint_leg_off(leg, &bp.parts[t], -9.0f), 1);
    blueprint_autostage(&bp);
    ci = tf_spawn(&s_w, &bp);
    legs_out(&s_w.crafts[ci]);
    return ci;
}

static double feet_low(int ci) {   // lowest foot below the com
    const Craft *c = &s_w.crafts[ci];
    double m = 0.0;
    int j;
    for (j = 0; j < c->nparts; j++)
        if (g_parts[c->parts[j].def].kind == PK_LEGS) {
            double y = (double)(part_leg_foot(&c->parts[j]).y - c->com.y);
            if (y < m) m = y;
        }
    return m;
}

// ---- the legs never change length ------------------------------------------------------------------

// Every step of a whole landing on a 12 degree slope (SAS holding, 2 m drop, then 10 s of standing): each
// deployed leg's foot, stretch and aux are exactly what they were when it was set down.
TEST(aulegs_leg_length_constant_across_a_landing) {
    static const int legs[] = {P_LEGS_S, P_LEGS, P_LEGS_TRUSS, P_LEGS_SHELL, P_LEGS_L, P_LEGS_XL};
    int l, k, j, frames = 0, changed = 0, touched = 0;
    double a = find_slope(BODY_MOON, 11.0, 13.0);
    CHECK(a > 0.0);
    for (l = 0; l < 6; l++) {
        int ci = lander(legs[l]);
        Craft *c = &s_w.crafts[ci];
        Vec2f foot0[CRAFT_MAX_PARTS];
        float st0[CRAFT_MAX_PARTS];
        tf_place(&s_w, ci, BODY_MOON, a, 2.0 - feet_low(ci), 1, -0.5, 0.0);
        c->sas = 1;
        c->sasMode = SAS_HOLD;
        for (j = 0; j < c->nparts; j++) {
            foot0[j] = part_leg_foot(&c->parts[j]);
            st0[j] = part_leg_stretch(&c->parts[j]);
        }
        for (k = 0; k < 60 * 12; k++) {
            tf_run(&s_w, TF_DT);
            if (c->grounded) touched = 1;
            for (j = 0; j < c->nparts; j++) {
                const Part *p = &c->parts[j];
                if (g_parts[p->def].kind != PK_LEGS) continue;
                frames++;
                if (part_leg_foot(p).x != foot0[j].x || part_leg_foot(p).y != foot0[j].y ||
                    part_leg_stretch(p) != st0[j] || p->aux != 0.0f || part_leg_trim(p) != 0.0f) {
                    if (changed++ < 3)
                        printf("  %s leg %d changed at frame %d: aux %.3f stretch %.3f -> %.3f\n", g_parts[legs[l]].name, j, k,
                               (double)p->aux, (double)st0[j], (double)part_leg_stretch(p));
                }
            }
        }
    }
    CHECK(touched);
    CHECK(frames > 6 * 2 * 700);
    CHECK_MSG(changed == 0, "%d leg-frames of %d had another length than at the start", changed, frames);
}

// part_leg_trim ignores whatever Part.aux holds (old saves have 0.1..0.2 / -0.3..0 trims, older ones metres,
// and a net / QR craft may carry anything): the foot never moves.
TEST(aulegs_trim_ignores_any_aux) {
    static const float aux[] = {0.1f, 0.19f, 0.2f, -0.1f, -0.3f, 0.95f, 2.0f, -5.0f, 1e9f, NAN, INFINITY};
    int ci = lander(P_LEGS_L), j = tf_find(&s_w.crafts[ci], P_LEGS_L), i, bad = 0;
    Part *p = &s_w.crafts[ci].parts[j];
    Vec2f f;
    float st;
    CHECK(j >= 0);
    p->aux = 0.0f;
    f = part_leg_foot(p);
    st = part_leg_stretch(p);
    for (i = 0; i < (int)(sizeof aux / sizeof aux[0]); i++) {
        p->aux = aux[i];
        if (part_leg_trim(p) != 0.0f || part_leg_foot(p).x != f.x || part_leg_foot(p).y != f.y || part_leg_stretch(p) != st) {
            bad++;
            printf("  aux %g: trim %g, foot %.4f,%.4f (was %.4f,%.4f), stretch %.4f (was %.4f)\n", (double)aux[i],
                   (double)part_leg_trim(p), (double)part_leg_foot(p).x, (double)part_leg_foot(p).y, (double)f.x, (double)f.y,
                   (double)part_leg_stretch(p), (double)st);
        }
    }
    CHECK_MSG(bad == 0, "%d aux values changed the leg", bad);
}

static uint32_t fnv(const unsigned char *p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

// A world file as the current game writes it (header + payload). Caller frees.
static unsigned char *encode_now(World *w, Craft *bp, size_t *n) {
    WsIo s;
    unsigned char *o;
    memset(&s, 0, sizeof s);
    s.cap = SIZE_MAX;
    s.ver = WSFMT_VERSION;
    wsio_payload(&s, bp, w);
    *n = WSH_SIZE + s.n;
    o = (unsigned char *)calloc(1, *n);
    if (!o) return NULL;
    memcpy(o, "SKYW", 4);
    ws_put32(o + 4, (uint32_t)WSFMT_VERSION);
    ws_put32(o + 20, (uint32_t)(*n - WSH_SIZE));
    strcpy((char *)o + WSH_NAME, "AULEGS");
    memset(&s, 0, sizeof s);
    s.p = o + WSH_SIZE;
    s.cap = *n - WSH_SIZE;
    s.ver = WSFMT_VERSION;
    wsio_payload(&s, bp, w);
    ws_put32(o + 24, fnv(o + WSH_SIZE, s.n));
    return o;
}

// A craft saved with a trim in the legs' aux (the old auto-extension: +0.2 .. -0.3) loads with the standard
// legs: same feet, same size, same mass as the same craft saved with aux 0; the aux is kept as it was.
TEST(aulegs_old_save_with_aux_loads_the_same_shape) {
    static World ref, got;
    static Craft bp, gbp;
    static const float trims[] = {0.2f, -0.3f, 0.12f};
    char name[WSFMT_NAME_LEN];
    int t, j, ci, n, checked = 0;
    size_t sz;
    unsigned char *buf;
    Craft *c;
    memset(&bp, 0, sizeof bp);
    ci = lander(P_LEGS_TRUSS);
    c = &s_w.crafts[ci];
    for (t = 0; t < 4; t++) {
        World *w = &s_w;
        for (j = 0; j < c->nparts; j++)
            if (g_parts[c->parts[j].def].kind == PK_LEGS) c->parts[j].aux = t == 0 ? 0.0f : trims[(t - 1)] * (j & 1 ? 1.0f : -1.0f);
        buf = encode_now(w, &bp, &sz);
        CHECK(buf != NULL);
        if (!buf) return;
        memset(&got, 0, sizeof got);
        memset(&gbp, 0, sizeof gbp);
        CHECK(wsfmt_decode(buf, sz, &got, &gbp, name) == WSF_OK);
        free(buf);
        if (t == 0) {
            ref = got;
            continue;
        }
        n = got.crafts[ci].nparts;
        CHECK(n == ref.crafts[ci].nparts);
        for (j = 0; j < n && j < ref.crafts[ci].nparts; j++) {
            const Part *p = &got.crafts[ci].parts[j], *q = &ref.crafts[ci].parts[j];
            if (g_parts[p->def].kind != PK_LEGS) continue;
            CHECK(part_leg_trim(p) == 0.0f);
            CHECK(part_leg_foot(p).x == part_leg_foot(q).x && part_leg_foot(p).y == part_leg_foot(q).y);
            CHECK(part_leg_stretch(p) == part_leg_stretch(q));
            checked++;
        }
        CHECK(got.crafts[ci].halfExtent == ref.crafts[ci].halfExtent);
        CHECK(got.crafts[ci].mass == ref.crafts[ci].mass);
        CHECK(got.crafts[ci].com.x == ref.crafts[ci].com.x && got.crafts[ci].com.y == ref.crafts[ci].com.y);
        CHECK(got.crafts[ci].pos.x == ref.crafts[ci].pos.x && got.crafts[ci].pos.y == ref.crafts[ci].pos.y);
    }
    CHECK(checked >= 6);
}

// ---- landers set down on slopes: settle and stay standing ------------------------------------------

typedef struct {
    int stood, broke;
    double tiltN, hi, lo, speed, wander;
} Settle;

// The starter LANDER as it stands after the booster and the transfer stage are gone (pod, shield, chute, 2 batteries,
// 1x4 tank, Wren engine, two legs, solar tile): starter_build(2) with the stage below the second decoupler cut off.
static int starter_lander(double fuel) {
    static Craft bp;
    int i, seen = 0, cut = -1, ci;
    if (!starter_build(2, &bp)) return -1;
    for (i = 0; i < bp.nparts; i++)
        if (bp.parts[i].def == P_DECOUPLER_1 && ++seen == 2) cut = i;
    if (cut < 0) return -1;
    blueprint_remove(&bp, cut, 0);
    blueprint_autostage(&bp);
    ci = tf_spawn(&s_w, &bp);
    for (i = 0; i < s_w.crafts[ci].nparts; i++) {
        Part *p = &s_w.crafts[ci].parts[i];
        if (g_parts[p->def].kind == PK_TANK) p->fuel *= (float)fuel;
    }
    legs_out(&s_w.crafts[ci]);
    return ci;
}

// Heading of the ground normal under the craft (what the autopilot's LD_REST holds, autopilot_down.c).
static double normal_heading(int body, double ang) {
    Vec2d up = v2d(cos(ang), sin(ang)), n = v2d_sub(up, v2d_scale(v2d_perp(up), tan(slope_at(body, ang))));
    return atan2(-n.x, n.y);
}

static void feet_over(int ci, double *hi, double *lo) {   // highest and lowest foot over the ground (m, along the normal)
    const Craft *c = &s_w.crafts[ci];
    Vec2d r = tf_rel_pos(&s_w, ci);
    int j;
    *hi = -1e9;
    *lo = 1e9;
    for (j = 0; j < c->nparts; j++) {
        Vec2d q;
        Vec2f f;
        double ang, g;
        if (g_parts[c->parts[j].def].kind != PK_LEGS) continue;
        f = part_leg_foot(&c->parts[j]);
        q = v2d_add(r, v2d_rot(v2d((double)(f.x - c->com.x), (double)(f.y - c->com.y)), c->rot));
        ang = atan2(q.y, q.x);
        g = (v2d_len(q) - g_bodies[c->soi].radius - terrain_height(c->soi, ang)) * cos(slope_at(c->soi, ang));
        if (g > *hi) *hi = g;
        if (g < *lo) *lo = g;
    }
}

// arm 0: the autopilot's way down: aligned with the ground, SAS steering, for `hold` s, then SAS off for `rest` s.
// arm 1: the player's way: upright (nose along local up), no SAS at all, `hold + rest` s.
static Settle settle(int ci, int body, double a, double vt, int arm) {
    Craft *c = &s_w.crafts[ci];
    Settle r;
    Vec2d p;
    double g = g_bodies[body].gm / (g_bodies[body].radius * g_bodies[body].radius), vn = 0.2 + 0.6 * g, h0 = 0.0, aN;
    int tiny = g < 0.5, hold = tiny ? 40 : 12, rest = tiny ? 120 : 30, k, parts = c->nparts;
    if (vn > 1.2) vn = 1.2;
    if (vn < 0.2) vn = 0.2;
    tf_place(&s_w, ci, body, a, 0.6 - feet_low(ci), 1, -vn, vt);
    if (arm == 0) c->rot = normal_heading(body, a);
    c->sas = arm == 0;
    c->sasMode = SAS_HOLD;
    c->handTurn = 0;
    for (k = 0; k < 60 * hold; k++) {
        if (arm == 0) tf_steer(c, normal_heading(body, a));
        tf_run(&s_w, TF_DT);
    }
    c->sas = 0;
    c->rotInput = 0.0f;
    p = tf_rel_pos(&s_w, ci);
    h0 = v2d_len(p);
    r.wander = 0.0;
    for (k = 0; k < 60 * rest; k++) {
        tf_run(&s_w, TF_DT);
        if (k > 60 * 4) {
            double d = fabs(v2d_len(tf_rel_pos(&s_w, ci)) - h0);
            if (d > r.wander) r.wander = d;
        }
    }
    p = tf_rel_pos(&s_w, ci);
    aN = atan2(p.y, p.x);
    r.tiltN = wrap_angle(c->rot - normal_heading(body, aN));
    feet_over(ci, &r.hi, &r.lo);
    r.speed = v2d_len(tf_rel_vel(&s_w, ci));
    r.broke = c->nparts != parts;
    r.stood = !r.broke && fabs(r.tiltN) < 0.3 && r.hi < 0.1 && r.lo > -0.1 && r.speed < 0.05;
    return r;
}

// The slope limit of the landing autopilot (SLOPE_MAX in autopilot_landchk.c, a tan): the starter lander's fixed
// legs stand to 14 degrees on every world (tan 0.25), so it refuses ground steeper than 0.20 (11.3 degrees: a
// margin of 3 degrees / 20%). It was 0.35 (19 degrees), which the lander cannot stand on.
#define AP_LIM 0.20

// Stand-up count of the starter lander on ground within `lo`..`hi` degrees: fuel 100% and 5% (it is lighter and
// the legs carry less), sideways drift -0.3, 0, +0.3 m/s at touchdown, the autopilot's way down (arm 0).
static int starter_stands(int body, double lo, double hi, int *tried, Settle *worst) {
    static const double fuel[] = {1.0, 0.05};
    double a = find_slope(body, lo, hi);
    int f, v, ok = 0;
    *tried = 0;
    if (a < 0.0) return -1;
    for (f = 0; f < 2; f++)
        for (v = -1; v <= 1; v++) {
            Settle r = settle(starter_lander(fuel[f]), body, a, 0.3 * v, 0);
            (*tried)++;
            ok += r.stood;
            if (!r.stood && worst) *worst = r;
        }
    return ok;
}

// Slope sweep: windows of ground 0..17 degrees on four worlds. The starter lander stands on all of them up to
// STABLE_DEG, and on some world it falls over or leaves a foot in the air before 18: the number is real. The
// autopilot's limit leaves a margin of at least 15% (in tan) under the last window that stood everywhere.
TEST(aulegs_starter_lander_slope_sweep) {
    static const int bodies[] = {BODY_EARTH, BODY_MOON, BODY_MARS, BODY_MERCURY};
    int b, d, stable = 99, failed = 0;
    for (b = 0; b < 4; b++) {
        int stableHere = -1, broken = 0;
        char line[200] = "";
        for (d = 0; d <= 17; d++) {
            int tried, ok = starter_stands(bodies[b], d - 0.6, d + 0.6, &tried, NULL);
            if (ok < 0) { strcat(line, " -"); continue; }
            sprintf(line + strlen(line), " %c", ok == tried ? '+' : ok == 0 ? 'X' : (char)('0' + ok));
            if (ok == tried && !broken) stableHere = d;
            if (ok != tried) { broken = 1; failed++; }
        }
        printf("  %-8s deg 0..17:%s   (stands up to %d)\n", g_bodies[bodies[b]].name, line, stableHere);
        if (stableHere < stable) stable = stableHere;
    }
    printf("  starter lander stands on every world up to %d deg (tan %.3f); autopilot limit %.2f = %.1f deg\n", stable,
           tan((double)stable * SKY_PI / 180.0), AP_LIM, atan(AP_LIM) * 180.0 / SKY_PI);
    CHECK_MSG(stable >= 13, "the lander stands only up to %d deg", stable);
    CHECK_MSG(failed > 0, "it stood on every slope tried: the sweep does not reach its limit");
    CHECK_MSG(AP_LIM * 1.15 <= tan((double)stable * SKY_PI / 180.0), "limit %.2f leaves under 15%% margin to tan(%d deg) = %.3f",
              AP_LIM, stable, tan((double)stable * SKY_PI / 180.0));
}

// Every leg part, level ground and slopes of 6 and 12 degrees (Phobos: 3 and 6) on Earth, the Moon and Phobos, the autopilot's way
// down and then SAS off: it settles with both feet within 10 cm of the ground, standing at the ground's tilt.
TEST(aulegs_every_leg_stands_on_level_and_sloped_ground) {
    static const int legs[] = {P_LEGS_S, P_LEGS, P_LEGS_TRUSS, P_LEGS_SHELL, P_LEGS_L, P_LEGS_XL};
    static const int bodies[] = {BODY_EARTH, BODY_MOON, BODY_PHOBOS};
    static const double deg[3][3] = {{0.0, 6.0, 12.0}, {0.0, 6.0, 12.0}, {0.0, 3.0, 6.0}};   // no 9 or 12 degree ground on Phobos
    int b, l, s, v, n = 0, stood = 0;
    for (b = 0; b < 3; b++)
        for (s = 0; s < 3; s++) {
            double a = find_slope(bodies[b], deg[b][s] - 1.0, deg[b][s] + 1.0);
            CHECK_MSG(a >= 0.0, "no %s ground at %.0f degrees", g_bodies[bodies[b]].name, deg[b][s]);
            if (a < 0.0) continue;
            for (l = 0; l < 6; l++)
                for (v = -1; v <= 1; v += 2) {
                    Settle r = settle(lander(legs[l]), bodies[b], a, 0.3 * v, 0);
                    n++;
                    stood += r.stood;
                    CHECK_MSG(r.stood, "%s %.1f deg %s drift %+.1f: tilt %.2f feet %.3f .. %.3f speed %.3f broke %d", g_bodies[bodies[b]].name,
                              slope_at(bodies[b], a) * 180.0 / SKY_PI, g_parts[legs[l]].name, 0.3 * v, r.tiltN, r.lo, r.hi, r.speed, r.broke);
                }
        }
    printf("  %d of %d landings stood\n", stood, n);
    CHECK(n == 108);
}

// The autopilot's own refusal, called on the real ap_land_ground: ground it would put the lander on (flattest
// spot in reach) is refused exactly when steeper than AP_LIM, and the scan does meet ground between AP_LIM and the
// old 0.35, which was accepted before.
TEST(aulegs_autopilot_refuses_what_the_lander_cannot_stand_on) {
    const int body = BODY_MOON;
    const double hb = 100.0, reach = 0.2 * hb + 10.0;
    LandAp la;
    int ci = starter_lander(1.0), i, refused = 0, between = 0, mismatch = 0;
    unsigned rng = 4242u;
    for (i = 0; i < 3000; i++) {
        double a, best;
        int ref;
        const char *why;
        Craft *c = &s_w.crafts[ci];
        rng = rng * 1664525u + 1013904223u;
        a = (double)(rng >> 8) / 16777216.0 * 6.283185307;
        memset(&la, 0, sizeof la);
        la.powered = 1;
        tf_place(&s_w, ci, body, a, hb, 1, 0.0, 0.0);
        c->altitude = (float)hb;
        why = ap_land_ground(c, tf_rel_pos(&s_w, ci), tf_rel_vel(&s_w, ci), &la);
        best = ap_site_rough(body, ap_land_pick(body, a, reach, reach, fmax(3.0, reach / 30.0)));
        ref = why != NULL;
        refused += ref;
        if (best > AP_LIM && best <= 0.35) between++;
        if (ref != (best > AP_LIM) || (why && strcmp(why, "GROUND TOO STEEP") != 0)) mismatch++;
    }
    printf("  3000 Moon sites: %d refused, %d between %.2f and 0.35, %d disagree\n", refused, between, AP_LIM, mismatch);
    CHECK(between > 20);
    CHECK_MSG(mismatch == 0, "%d sites answered other than 'steeper than %.2f = GROUND TOO STEEP'", mismatch, AP_LIM);
}

// Saves from games with shorter (trimmed) legs: the craft was parked with its feet where the short legs put them;
// the standard legs reach further, so they would be inside the ground. legs_unbury lifts it out, to the ground.
TEST(aulegs_old_save_buried_feet_are_lifted_out) {
    int ci = lander(P_LEGS_TRUSS), k;
    Craft *c = &s_w.crafts[ci];
    double a = find_slope(BODY_MOON, 0.0, 2.0), hi, lo, h0, bury = 0.25;
    Vec2d r;
    tf_place(&s_w, ci, BODY_MOON, a, 0.3 - feet_low(ci), 1, -0.2, 0.0);
    c->sas = 0;
    for (k = 0; k < 60 * 15; k++) tf_run(&s_w, TF_DT);
    feet_over(ci, &hi, &lo);
    CHECK(fabs(lo) < 0.02 && fabs(hi) < 0.02);
    r = tf_rel_pos(&s_w, ci);
    h0 = v2d_len(r);
    c->pos = v2d_sub(c->pos, v2d_scale(v2d_norm(r), bury));   // an old game's 25 cm shorter leg: the foot is now 25 cm down
    feet_over(ci, &hi, &lo);
    CHECK_MSG(lo < -0.2, "set-up: feet %.3f .. %.3f", lo, hi);
    legs_unbury(c, s_w.time);
    feet_over(ci, &hi, &lo);
    printf("  buried %.2f m: after legs_unbury feet %.3f .. %.3f, lifted %.3f m\n", bury, lo, hi, v2d_len(tf_rel_pos(&s_w, ci)) - h0 + bury);
    CHECK(lo > -0.1 - 1e-6 && lo < 0.01);
    CHECK(v2d_len(tf_rel_pos(&s_w, ci)) - h0 > -0.1);
    // ... and one that stands on its feet is left where it is
    r = c->pos;
    legs_unbury(c, s_w.time);
    CHECK(c->pos.x == r.x && c->pos.y == r.y);
}
