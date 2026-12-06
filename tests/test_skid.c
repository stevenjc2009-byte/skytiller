// test_skid.c - sliding along the ground at speed (parts over their crash strength) and long rows
// hitting the sea: what breaks, how far it slides, and that nothing sinks or is thrown up.
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_collide_util.h"
#include "sim/collide.h"
#include "sim/terrain.h"
#include "sim/wheel.h"

static World s_w;

static int parts_left(void) {
    int i, k = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) if (s_w.crafts[i].alive) k += alive_parts(&s_w.crafts[i]);
    return k;
}

static int rod(int def, int tanks, int body, double ang, double alt, double vr, double vt) {
    Craft bp;
    int t, i, ci;
    blueprint_clear(&bp);
    t = blueprint_place_root(&bp, P_POD1);
    for (i = 0; i < tanks; i++) t = blueprint_attach(&bp, def, t, ATT_BOTTOM, 0.0f, 0);
    ci = tf_spawn(&s_w, &bp);
    tf_place(&s_w, ci, body, ang, alt, 1, vr, vt);
    s_w.crafts[ci].rot += 0.5 * SKY_PI;
    s_w.crafts[ci].sas = 0;
    return ci;
}

// Deepest point (m) of anything that is left under the ground.
static double deepest(void) {
    double worst = -1e9;
    int i, j, k;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &s_w.crafts[i];
        Vec2d r;
        if (!c->alive) continue;
        r = tf_rel_pos(&s_w, i);
        for (j = 0; j < c->nparts; j++)
            for (k = 0; k < 4; k++) {
                float x, y, w, h;
                Vec2d q;
                double pen;
                if (!part_alive(&c->parts[j])) continue;
                part_rect(&c->parts[j], &x, &y, &w, &h);
                q = v2d((double)(x + ((k & 1) ? 0.5f : -0.5f) * w - c->com.x),
                        (double)(y + ((k & 2) ? 0.5f : -0.5f) * h - c->com.y));
                q = v2d_add(r, v2d_rot(q, c->rot));
                pen = -collide_altitude(c->soi, q);
                if (pen > worst) worst = pen;
            }
    }
    return worst;
}

// What is left of the craft flown: its speed along the ground (+ = the way it went).
static double slide_speed(int ci) {
    return v2d_dot(tf_rel_vel(&s_w, ci), v2d_perp(v2d_norm(tf_rel_pos(&s_w, ci))));
}

typedef struct { int broke; double deep, up, v, back, stopT; } Slide;

static Slide slide(int n0, double sec) {
    Slide s = { 0, -1e9, -1e9, 0.0, 1e9, -1.0 };
    int i;
    for (i = 0; i < (int)(sec * 60.0); i++) {
        int a = s_w.active;
        double d, u, vt;
        tf_run(&s_w, DT);
        if (a < 0 || !s_w.crafts[a].alive) break;
        d = deepest();
        u = v2d_dot(tf_rel_vel(&s_w, a), v2d_norm(tf_rel_pos(&s_w, a)));
        vt = slide_speed(a);
        if (i > 20 && d > s.deep) s.deep = d;     // after the first strike
        if (u > s.up) s.up = u;
        if (vt < s.back) s.back = vt;
        s.v = vt;
        if (s.stopT < 0.0 && vt < 1.0) s.stopT = i / 60.0;
    }
    s.broke = n0 - parts_left();
    return s;
}

// Pod + 6 tanks on its belly by the pad.
TEST(skid_breaks_more_the_faster_it_is) {
    static const double V[] = { 20.0, 60.0, 100.0, 150.0, 250.0 };
    int k, last = 0;
    for (k = 0; k < 5; k++) {
        int n;
        Slide s;
        rod(P_TANK_1x2, 6, BODY_EARTH, TERRAIN_PAD_ANGLE, 0.7, -1.0, V[k]);
        n = parts_left();
        s = slide(n, 1.0);
        printf("  belly skid %.0f m/s: %d of %d broke in 1 s, deepest %.2f m, up %.1f m/s, then %.1f m/s\n",
               V[k], s.broke, n, s.deep, s.up, s.v);
        if (k == 0) CHECK_MSG(s.broke == 0, "20 m/s broke %d", s.broke);
        else CHECK_MSG(s.broke >= last, "%.0f m/s broke %d, slower %d", V[k], s.broke, last);
        // fewer parts break since ASK-A18 (was 3-5 at 60 m/s, 6 or more at 150)
        if (k == 1) CHECK_MSG(s.broke >= 1 && s.broke <= 2, "60 m/s broke %d", s.broke);
        if (k == 3) CHECK_MSG(s.broke >= 3 && s.broke <= 5, "150 m/s broke %d", s.broke);
        if (k == 4) CHECK_MSG(s.broke == n, "250 m/s broke %d", s.broke);
        last = s.broke;
    }
}

TEST(skid_stays_on_the_ground_and_stops) {
    static const double V[] = { 40.0, 60.0, 80.0, -60.0 };
    int k;
    for (k = 0; k < 4; k++) {
        double v1, sg = V[k] < 0.0 ? -1.0 : 1.0;
        int n;
        Slide s;
        rod(P_TANK_1x2, 6, BODY_EARTH, TERRAIN_PAD_ANGLE, 0.7, -1.0, V[k]);
        n = parts_left();
        s = slide(n, 2.0);
        v1 = s.v * sg;
        printf("  skid from %.0f m/s: after 2 s %.1f m/s, %d broke, deepest %.2f m, up %.1f m/s\n", V[k], s.v, s.broke,
               s.deep, s.up);
        CHECK_MSG(s.deep < 0.30, "%.0f m/s: %.2f m into the ground", V[k], s.deep);
        CHECK_MSG(v1 < fabs(V[k]) - 8.0, "%.0f m/s: still %.1f", V[k], s.v);   // 2 s of 0.8 g is 16
        CHECK_MSG(v1 > fabs(V[k]) - 40.0, "%.0f m/s: stopped dead, %.1f", V[k], s.v);
    }
}

// The ground is not a spring: nothing is thrown up out of a skid, and friction never turns it round.
TEST(skid_is_not_thrown_up) {
    int k;
    for (k = 0; k < 6; k++) {
        double sg = k & 1 ? -1.0 : 1.0, V = 50.0 + 10.0 * k;
        int n;
        Slide s;
        rod(P_TANK_1x1, 5, BODY_EARTH, TERRAIN_PAD_ANGLE, 0.7, -2.0, sg * V);
        n = parts_left();
        s = slide(n, 1.0);
        printf("  %.0f m/s: up %.1f m/s, %.1f -> %.1f\n", sg * V, s.up, sg * V, s.v);
        CHECK_MSG(s.up < 5.0, "%.0f m/s: thrown up at %.1f m/s", sg * V, s.up);
        CHECK_MSG(s.v * sg > -0.5, "%.0f m/s: now %.1f", sg * V, s.v);
    }
}

// A row that came down hard is lifted out of the ground at once, not left in it or thrown out of it.
TEST(skid_is_lifted_out_of_the_ground) {
    int k, i;
    for (k = 0; k < 8; k++) {
        double deep, up = -1e9, vt = k & 1 ? -60.0 : 60.0;
        rod(P_TANK_1x2, 20, BODY_EARTH, TERRAIN_PAD_ANGLE, 0.7 + 0.02 * k, -40.0, vt);
        tf_run(&s_w, 0.1);
        deep = deepest();
        for (i = 0; i < 20; i++) {
            double u = v2d_dot(tf_rel_vel(&s_w, 0), v2d_norm(tf_rel_pos(&s_w, 0)));
            if (u > up) up = u;
            tf_run(&s_w, DT);
        }
        printf("  40 m/s down, %.0f along: %d of 21 left, %.3f m deep after 0.1 s, up %.1f m/s\n", vt, parts_left(),
               deep, up);
        CHECK(parts_left() >= 3);
        CHECK_MSG(deep < 0.05, "%.0f m/s: %.3f m deep", vt, deep);
        CHECK_MSG(up < 6.0, "%.0f m/s: up at %.1f m/s", vt, up);
    }
}

// Wheels roll: a touchdown on them costs no speed along the ground, even one so hard that some break
// and the rest are stopped.
TEST(skid_wheels_still_roll) {
    double tol = (double)g_parts[P_WHEEL].crashTol, vr[2];
    int k, i;
    vr[0] = 2.0;
    vr[1] = tol + 2.0;
    for (k = 0; k < 2; k++) {
        World *w = &s_w;
        Craft bp, *c;
        int t, ci, n;
        double lost;
        Slide s;
        blueprint_clear(&bp);
        t = blueprint_place_root(&bp, P_POD1);
        blueprint_attach(&bp, P_WHEEL, t, ATT_SIDE_R, 0.0f, 0);
        for (i = 0; i < 6; i++) {
            t = blueprint_attach(&bp, P_TANK_1x2, t, ATT_BOTTOM, 0.0f, 0);
            blueprint_attach(&bp, P_WHEEL, t, ATT_SIDE_R, 0.0f, 0);
        }
        ci = tf_spawn(w, &bp);
        tf_place(w, ci, BODY_EARTH, TERRAIN_PAD_ANGLE, 1.6, 1, -vr[k], 60.0);
        c = &w->crafts[ci];
        c->sas = 0;
        c->rot += c->parts[1].flip ? 0.5 * SKY_PI : -0.5 * SKY_PI;
        n = parts_left();
        s = slide(n, k ? 0.1 : 1.0);
        lost = 60.0 - s.v;
        printf("  60 m/s on 7 wheels, down at %.0f m/s: %.1f m/s, %d of %d broke\n", vr[k], s.v, s.broke, n);
        if (!k) CHECK_MSG(s.broke == 0 && lost < 3.0, "rolled to %.1f m/s, %d broke", s.v, s.broke);
        else CHECK_MSG(s.broke >= 1 && s.broke <= 4 && lost < 6.0, "lost %.1f m/s, %d broke", lost, s.broke);
    }
}

// Landing legs sliding a little on touchdown hold, as they did.
TEST(skid_legs_slide_a_little) {
    static const double V[] = { 3.0, 8.0, 15.0 };
    int k;
    for (k = 0; k < 3; k++) {
        Craft bp, *c;
        int t, ci, n, i, l, r;
        float x0, y0, x1, y1;
        blueprint_clear(&bp);
        blueprint_place_root(&bp, P_POD3);
        t = blueprint_attach(&bp, P_TANK_2x1, 0, ATT_BOTTOM, 0.0f, 0);
        l = blueprint_attach(&bp, P_LEGS, t, ATT_SIDE_L, 0.0f, 0);
        r = blueprint_attach(&bp, P_LEGS, t, ATT_SIDE_R, 0.0f, 0);
        CHECK(l > 0 && r > 0);
        ci = tf_spawn(&s_w, &bp);
        c = &s_w.crafts[ci];
        for (i = 0; i < c->nparts; i++)
            if (g_parts[c->parts[i].def].kind == PK_LEGS) {
                c->parts[i].state |= PS_ACTIVE;
                c->parts[i].anim = 1.0f;
            }
        craft_bounds(c, &x0, &y0, &x1, &y1);
        tf_place(&s_w, ci, BODY_EARTH, TERRAIN_PAD_ANGLE, (double)(c->com.y - y0) + 0.3, 1, -2.0, V[k]);
        n = parts_left();
        tf_run(&s_w, 0.3);
        printf("  legs down at 2 m/s, sliding %.0f m/s: %d of %d broke\n", V[k], n - parts_left(), n);
        CHECK(s_w.crafts[ci].grounded);
        CHECK_MSG(parts_left() == n, "%.0f m/s broke %d", V[k], n - parts_left());
    }
}

// ---- the sea ----
static double sea_site(void) {   // deep water a good way to both sides
    double a, b;
    for (a = 0.0; a < SKY_TAU; a += 0.01) {
        int ok = 1;
        for (b = -0.0005; b <= 0.0005 && ok; b += 0.0001) ok = terrain_height(BODY_EARTH, a + b) < terrain_sea_level(BODY_EARTH) - 60.0;
        if (ok) return a;
    }
    return 0.0;
}

static int splash(int tanks, double vr, double vt) {
    double ang = sea_site(), up = terrain_sea_level(BODY_EARTH) - terrain_height(BODY_EARTH, ang);
    int n;
    rod(P_TANK_1x2, tanks, BODY_EARTH, ang, up + 0.9, -vr, vt);
    n = parts_left();
    tf_run(&s_w, 2.0);
    return n - parts_left();
}

// The sea never breaks more of a row lying flat than hard ground does; a really hard hit leaves nothing.
TEST(skid_flat_splash_breaks_a_few) {
    static const double V[] = { 12.0, 17.0, 22.0, 30.0, 45.0, 70.0 };
    int k, last = 0, n = 13;
    for (k = 0; k < 6; k++) {
        int wet = splash(12, V[k], 0.0), dry;
        rod(P_TANK_1x2, 12, BODY_EARTH, TERRAIN_PAD_ANGLE, 0.9, -V[k], 0.0);
        tf_run(&s_w, 2.0);
        dry = n - parts_left();
        printf("  %d parts flat at %.0f m/s: sea broke %d, ground %d\n", n, V[k], wet, dry);
        CHECK_MSG(wet <= dry, "%.0f m/s: sea %d, ground %d", V[k], wet, dry);
        CHECK_MSG(wet >= last, "%.0f m/s: sea %d, slower %d", V[k], wet, last);
        if (k == 0) CHECK(wet == 0);
        if (k == 1) CHECK_MSG(wet >= 1 && wet <= 5, "17 m/s broke %d", wet);
        if (k == 5) CHECK_MSG(wet == n, "70 m/s left %d", n - wet);
        last = wet;
    }
}
