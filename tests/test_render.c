// test_render.c - pure parts of the renderer: visible-arc geometry, sample
// counts, star field, particle pool (alloc / recycle / update / events / smoke).
#include <math.h>
#include <string.h>
#include "t.h"
#include "render/planetdraw_geom.c"
#include "render/fx_sim.c"
#include "test_flight_util.h"
#include "sim/blueprint.h"
#include "sim/terrain.h"

TEST(render_arc_far_body_none) {
    double mid, half;
    // 10 000 km away, 100 km reach: nothing visible.
    CHECK(pd_visible_arc(v2d(1.0e7, 0.0), 300000.0, 1.0e5, &mid, &half) == 0);
}

TEST(render_arc_close_small_arc) {
    double mid, half, R = 318550.0;
    // Camera 100 m above the surface, straight "above" angle 0.7 rad, reach 50 m:
    // nothing in reach (surface is 100 m below).
    Vec2d rel = v2d(-cos(0.7) * (R + 100.0), -sin(0.7) * (R + 100.0));
    CHECK(pd_visible_arc(rel, R, 50.0, &mid, &half) == 0);
    // Reach 200 m: an arc centred under the camera, half width ~ sqrt(200^2-100^2)/R.
    CHECK(pd_visible_arc(rel, R, 200.0, &mid, &half) == 1);
    CHECK_NEAR(mid, 0.7, 1e-9);
    CHECK_NEAR(half, sqrt(200.0 * 200.0 - 100.0 * 100.0) / R, 1e-7);
}

TEST(render_arc_whole_and_inside) {
    double mid, half;
    CHECK(pd_visible_arc(v2d(0.0, 2.0e6), 1.0e5, 3.0e6, &mid, &half) == 2);   // whole disc in reach
    CHECK(pd_visible_arc(v2d(0.0, 0.0), 1.0e5, 10.0, &mid, &half) == 2);      // at the centre
}

TEST(render_band_depths_ordered) {
    float sc[4] = { 64.0f, 1.0f, 0.01f, 0.0001f };
    for (int i = 0; i < 4; i++) {
        double d1, d2;
        pd_band_depths(sc[i], &d1, &d2);
        CHECK_MSG(d1 > 0.0 && d2 > d1, "scale %g: d1 %g d2 %g", (double)sc[i], d1, d2);
    }
}

TEST(render_stars_unit_disc_spread) {
    int quad[4] = { 0, 0, 0, 0 }, ok = 1;
    for (int i = 0; i < PD_STARS; i++) {
        float x, y, b, w;
        pd_star(i, &x, &y, &b, &w);
        if (x * x + y * y > 1.0001f || b < 0.2f || b > 1.0f || w < -1.0f || w > 1.0f) ok = 0;
        quad[(x >= 0.0f) + 2 * (y >= 0.0f)]++;
    }
    CHECK(ok);
    for (int q = 0; q < 4; q++) CHECK_MSG(quad[q] > PD_STARS / 8, "quadrant %d has %d stars", q, quad[q]);
}

TEST(render_fx_pool_alloc_update_free) {
    fx_clear();
    Particle *p = fx_alloc(FXT_PUFF, BODY_EARTH, v2d(1.0, 2.0), v2f(10.0f, 0.0f), 1.0f, 1.0f, 2.0f, 0, 1.0f);
    CHECK(fx_count() == 1);
    fx_update(0.5f);
    CHECK_NEAR(p->x, 6.0, 1e-4);
    CHECK(fx_count() == 1);
    fx_update(0.6f);
    CHECK(fx_count() == 0);
    CHECK(p->type == 255);
}

TEST(render_fx_pool_full_recycles_oldest_smoke) {
    int i, sparks = 0;
    fx_clear();
    for (i = 0; i < FX_MAX; i++) {
        int type = (i % 2) ? FXT_SMOKE : FXT_SPARK;
        Particle *p = fx_alloc(type, BODY_EARTH, v2d(0.0, 0.0), v2f(0.0f, 0.0f), 10.0f, 1.0f, 1.0f, 0, 1.0f);
        p->age = (float)i * 0.001f + (type == FXT_SPARK ? 2.0f : 0.0f);   // sparks oldest
    }
    CHECK(fx_count() == FX_MAX);
    Particle *q = fx_alloc(FXT_FLASH, BODY_EARTH, v2d(0.0, 0.0), v2f(0.0f, 0.0f), 1.0f, 1.0f, 1.0f, 0, 1.0f);
    CHECK(fx_count() == FX_MAX);
    CHECK(q == &g_fx[FX_MAX - 1]);    // the oldest smoke (odd index, largest age)
    for (i = 0; i < FX_MAX; i++) sparks += g_fx[i].type == FXT_SPARK;
    CHECK(sparks == FX_MAX / 2);       // no spark was taken
}

TEST(render_fx_explosion_event_spawns_and_dies) {
    static World w;
    memset(&w, 0, sizeof w);
    bodies_init();
    fx_clear();
    w.time = 100.0;
    Vec2d at = v2d_add(body_pos(BODY_MOON, w.time), v2d(0.0, g_bodies[BODY_MOON].radius + 5.0));
    w.events[0].type = EV_EXPLODE;
    w.events[0].pos = at;
    w.events[0].t = w.time;
    w.events[0].vel = body_vel(BODY_MOON, w.time);
    w.events[0].size = 3.0f;
    w.events[0].craft = -1;
    w.nevents = 1;
    fx_on_events(&w);
    CHECK(fx_count() >= 8);
    int moon = 1, fire = 0;
    for (int i = 0; i < FX_MAX; i++) {
        if (g_fx[i].type == 255) continue;
        if (g_fx[i].body != BODY_MOON) moon = 0;
        fire += g_fx[i].type == FXT_FIREBALL;
    }
    CHECK(moon);       // nearest surface picked without a craft
    CHECK(fire == 1);
    for (int s = 0; s < 400; s++) fx_update(1.0f / 30.0f);
    CHECK(fx_count() == 0);
}

// A 250 m/s ground impact: fireball and smoke stay at the crash site (the crash view holds
// there), not flung tens of metres into the ground with the craft's speed.
TEST(render_fx_impact_explosion_stays_above_ground) {
    static World w;
    const int bodies[] = { BODY_EARTH, BODY_MOON, BODY_MARS };
    bodies_init();
    for (int k = 0; k < 3; k++) {
        int b = bodies[k];
        double ang = 1.2, g = g_bodies[b].radius + terrain_height(b, ang), worst = 1e9;
        Vec2d up = v2d(cos(ang), sin(ang));
        memset(&w, 0, sizeof w);
        fx_clear();
        w.time = 50.0;
        w.events[0].type = EV_EXPLODE;
        w.events[0].pos = v2d_add(body_pos(b, w.time), v2d_scale(up, g - 2.0));   // part sunk 2 m in
        w.events[0].t = w.time;
        w.events[0].vel = v2d_add(body_vel(b, w.time), v2d_scale(up, -250.0));
        w.events[0].size = 2.0f;
        w.events[0].craft = -1;
        w.nevents = 1;
        fx_on_events(&w);
        for (int s = 0; s < 30; s++) {
            fx_update(1.0f / 30.0f);
            for (int i = 0; i < FX_MAX; i++) {
                double h;
                if (g_fx[i].type != FXT_FIREBALL && g_fx[i].type != FXT_BILLOW) continue;
                h = sqrt(g_fx[i].x * g_fx[i].x + g_fx[i].y * g_fx[i].y) - g;
                if (h < worst) worst = h;
            }
        }
        CHECK(worst > -4.0);   // billows spread a little either way; the bug sank them 25-60 m
    }
}

TEST(render_fx_smoke_only_in_air) {
    static World w;
    static Craft c;
    memset(&w, 0, sizeof w);
    memset(&c, 0, sizeof c);
    bodies_init();
    c.alive = 1;
    c.kind = CRAFT_ROCKET;
    c.nparts = 1;
    c.parts[0].def = P_ENG_HERON;
    c.parts[0].parent = -1;
    c.parts[0].state = PS_ACTIVE;
    c.parts[0].fuel = 1.0f;
    c.throttle = 1.0f;
    c.thrustNow = 1.0e5f;
    c.soi = BODY_EARTH;
    w.time = 10.0;
    double R = g_bodies[BODY_EARTH].radius;
    c.pos = v2d_add(body_pos(BODY_EARTH, w.time), v2d(0.0, R + 2000.0));
    c.vel = body_vel(BODY_EARTH, w.time);
    w.crafts[0] = c;
    fx_clear();
    for (int s = 0; s < 60; s++) fx_emit(&w, 1.0f / 60.0f);
    int low = fx_count();
    CHECK_MSG(low >= 10, "smoke at 2 km: %d", low);
    fx_clear();
    w.crafts[0].pos = v2d_add(body_pos(BODY_EARTH, w.time), v2d(0.0, R + 80000.0));
    for (int s = 0; s < 60; s++) fx_emit(&w, 1.0f / 60.0f);
    CHECK_MSG(fx_count() == 0, "smoke in vacuum: %d", fx_count());
    // Engine off -> no smoke.
    fx_clear();
    w.crafts[0].pos = v2d_add(body_pos(BODY_EARTH, w.time), v2d(0.0, R + 2000.0));
    w.crafts[0].throttle = 0.0f;
    w.crafts[0].thrustNow = 0.0f;
    for (int s = 0; s < 60; s++) fx_emit(&w, 1.0f / 60.0f);
    CHECK(fx_count() == 0);
}

// Dust: an engine near the ground blows it sideways both ways (no air needed), none higher up,
// none with the engine off, and what is in the air is gone at once when the engine stops.
static void dust_craft(World *w, int b, double h) {
    double R = g_bodies[b].radius, ang = 1.2, g = R + terrain_surface(b, ang);
    Craft *c = &w->crafts[0];
    memset(w, 0, sizeof *w);
    w->time = 10.0;
    c->alive = 1;
    c->kind = CRAFT_ROCKET;
    c->nparts = 1;
    c->parts[0].def = P_ENG_HERON;
    c->parts[0].parent = -1;
    c->parts[0].state = PS_ACTIVE;
    c->parts[0].fuel = 1.0f;
    c->throttle = 1.0f;
    c->thrustNow = 1.0e5f;
    c->soi = (uint8_t)b;
    c->rot = ang - SKY_PI / 2.0;
    c->pos = v2d_add(body_pos(b, w->time), v2d_scale(v2d(cos(ang), sin(ang)), g + h));
    c->vel = body_vel(b, w->time);
}

static int dust_count(void) {
    int n = 0;
    for (int i = 0; i < FX_MAX; i++) n += g_fx[i].type == FXT_DUST;
    return n;
}

TEST(render_fx_landing_dust_sideways) {
    static World w;
    const int bodies[] = { BODY_MOON, BODY_EARTH, BODY_MARS, BODY_PHOBOS };
    bodies_init();
    for (int k = 0; k < 4; k++) {
        int b = bodies[k], left = 0, right = 0, n = 0;
        double worst = 1e9, side = 0.0, rise = 0.0;
        fx_clear();
        dust_craft(&w, b, 4.0);
        for (int s = 0; s < 60; s++) { fx_emit(&w, 1.0f / 60.0f); fx_update(1.0f / 60.0f); }
        for (int i = 0; i < FX_MAX; i++) {
            const Particle *p = &g_fx[i];
            if (p->type != FXT_DUST) continue;
            double ang = atan2(p->y, p->x), r = sqrt(p->x * p->x + p->y * p->y);
            double h = r - g_bodies[b].radius - terrain_surface(b, ang);
            double vt = -(double)p->vx * sin(1.2) + (double)p->vy * cos(1.2), vr = (double)p->vx * cos(1.2) + (double)p->vy * sin(1.2);
            n++;
            if (vt > 0.0) right++; else left++;
            side += fabs(vt);
            rise += fabs(vr);
            if (h < worst) worst = h;
        }
        CHECK_MSG(n >= 10, "%s: %d dust", g_bodies[b].name, n);
        CHECK_MSG(left >= 3 && right >= 3, "%s: %d left %d right", g_bodies[b].name, left, right);
        CHECK_MSG(side > 1.5 * rise, "%s: sideways %.1f, up/down %.1f", g_bodies[b].name, side, rise);
        CHECK_MSG(worst > -3.0, "%s: %.1f m under the ground", g_bodies[b].name, -worst);
        // Engine off: gone within 0.2 s.
        w.crafts[0].throttle = 0.0f;
        w.crafts[0].thrustNow = 0.0f;
        for (int s = 0; s < 12; s++) { fx_emit(&w, 1.0f / 60.0f); fx_update(1.0f / 60.0f); }
        CHECK_MSG(dust_count() == 0, "%s: %d dust left 0.2 s after engine stop", g_bodies[b].name, dust_count());
        // Far above the ground, or pointing away from it: none.
        fx_clear();
        dust_craft(&w, b, 34.0);
        for (int s = 0; s < 60; s++) fx_emit(&w, 1.0f / 60.0f);
        CHECK_MSG(dust_count() == 0, "%s: %d dust at 34 m", g_bodies[b].name, dust_count());
        fx_clear();
        dust_craft(&w, b, 4.0);
        w.crafts[0].rot += SKY_PI;
        for (int s = 0; s < 60; s++) fx_emit(&w, 1.0f / 60.0f);
        CHECK_MSG(dust_count() == 0, "%s: %d dust with the engine pointing up", g_bodies[b].name, dust_count());
    }
}

TEST(render_fx_smoke_trail_continuous_at_speed) {
    static World w;
    static Craft c;
    memset(&w, 0, sizeof w);
    memset(&c, 0, sizeof c);
    bodies_init();
    c.alive = 1;
    c.kind = CRAFT_ROCKET;
    c.nparts = 1;
    c.parts[0].def = P_ENG_HERON;
    c.parts[0].parent = -1;
    c.parts[0].state = PS_ACTIVE;
    c.parts[0].fuel = 1.0f;
    c.throttle = 1.0f;
    c.thrustNow = 1.0e5f;
    c.soi = BODY_EARTH;
    w.time = 10.0;
    double R = g_bodies[BODY_EARTH].radius;
    Vec2d vrel = v2d(0.0, 330.0);      // climbing straight up at 330 m/s
    c.pos = v2d_add(body_pos(BODY_EARTH, w.time), v2d(0.0, R + 8000.0));
    c.vel = v2d_add(body_vel(BODY_EARTH, w.time), vrel);
    w.crafts[0] = c;
    fx_clear();
    float lo = 1e30f, hi = -1e30f, minSize = 1e30f;
    int n = 0;
    for (int s = 0; s < 30; s++) {
        w.time += 1.0 / 30.0;
        w.crafts[0].pos = v2d_add(body_pos(BODY_EARTH, w.time), v2d(0.0, R + 8000.0 + 330.0 * (s + 1) / 30.0));
        fx_emit(&w, 1.0f / 30.0f);
    }
    for (int i = 0; i < FX_MAX; i++) {
        if (g_fx[i].type != FXT_SMOKE) continue;
        n++;
        if ((float)g_fx[i].y < lo) lo = (float)g_fx[i].y;
        if ((float)g_fx[i].y > hi) hi = (float)g_fx[i].y;
        if (g_fx[i].size0 < minSize) minSize = g_fx[i].size0;
    }
    // Mean spacing along the 1 s of path must be smaller than a puff: no dotted trail.
    CHECK_MSG(n >= 10, "puffs %d", n);
    CHECK_MSG(n > 1 && (hi - lo) / (float)(n - 1) < minSize, "spacing %g m, puff %g m", (double)((hi - lo) / (float)(n - 1)), (double)minSize);
}

TEST(render_lit_monotonic_floor_continuous) {
    for (int zi = 0; zi <= 4; zi++) {
        float z = (float)zi / 4.0f, prev = -1.0f, fl = 0.28f + 0.24f * z;
        for (int i = 0; i <= 200; i++) {
            double d = -1.0 + 2.0 * (double)i / 200.0;
            float l = pd_lit(d, z);
            CHECK_MSG(l >= prev - 1e-6f, "z %g d %g not monotonic", (double)z, d);
            CHECK_MSG(l >= fl - 1e-5f && l <= 1.0001f, "z %g d %g lit %g", (double)z, d, (double)l);
            if (i > 0) CHECK_MSG(l - prev < 0.03f, "z %g d %g jump %g", (double)z, d, (double)(l - prev));
            prev = l;
        }
        CHECK(fabsf(pd_lit(-1.0, z) - fl) < 1e-5f);
        CHECK(fabsf(pd_lit(1.0, z) - 1.0f) < 1e-5f);
    }
    // continuous across zoom at any sun angle
    for (int i = 0; i <= 20; i++) {
        double d = -1.0 + 0.1 * (double)i;
        for (int zi = 0; zi < 100; zi++)
            CHECK(fabsf(pd_lit(d, (float)(zi + 1) / 100.0f) - pd_lit(d, (float)zi / 100.0f)) < 0.005f);
    }
}

TEST(render_launch_pad_start_readable) {
    // Pad at angle pi/2, Earth at phase0 on its orbit: Sun direction from Earth at t = 0.
    Vec2d e = body_pos(BODY_EARTH, 0.0), sd = v2d_norm(v2d_sub(v2d(0.0, 0.0), e));
    double d = sd.x * cos(1.5707963267948966) + sd.y * sin(1.5707963267948966);
    CHECK_MSG(pd_lit(d, 1.0f) > 0.6f, "pad lit %g at start", (double)pd_lit(d, 1.0f));
    CHECK(pd_sky_night(d, 0.0f) < 0.4f);
    CHECK(pd_sky_night(-1.0, 1.0f) == 0.0f);   // space: no night tint
    CHECK(pd_sky_night(-1.0, 0.0f) > 0.99f);
}

// A lone pod into the open sea at 40 m/s breaks up (total loss): the flight frame order
// (world_step, fx_on_events, events cleared, fx_update) must leave a fireball on the water
// where it hit - the crash view holds there. The bug showed nothing on screen.
TEST(render_fx_sea_crash_fireball_at_impact) {
    static World w;
    Craft bp;
    double R, sl, ang = -1.0, a;
    int ci, i, seen = 0, gone = 0;
    Vec2d hit = v2d(0.0, 0.0);
    memset(&w, 0, sizeof w);
    bodies_init();
    fx_clear();
    R = g_bodies[BODY_EARTH].radius;
    sl = terrain_sea_level(BODY_EARTH);
    for (a = 0.2; a < 6.2 && ang < 0.0; a += 0.0007) {   // open sea, 60 m deep for 300 m around
        int ok = 1, k;
        for (k = -6; k <= 6 && ok; k++) ok = terrain_height(BODY_EARTH, a + (double)k * 50.0 / R) < sl - 60.0;
        if (ok && fabs(remainder(a - TERRAIN_PAD_ANGLE, SKY_TAU)) * R > 3000.0) ang = a;
    }
    CHECK(ang > 0.0);
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_POD1);
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EARTH, ang, 3.0 + sl, 0, -40.0, 0.0);
    for (i = 0; i < 120; i++) {
        if (w.crafts[ci].alive) hit = tf_rel_pos(&w, ci);
        else gone = 1;
        world_step(&w, TF_DT);
        fx_on_events(&w);
        w.nevents = 0;
        fx_update((float)TF_DT);
        for (int k = 0; k < FX_MAX; k++) {
            double d;
            if (g_fx[k].type != FXT_FIREBALL) continue;
            d = v2d_len(v2d_sub(v2d(g_fx[k].x, g_fx[k].y), hit));
            CHECK_MSG(g_fx[k].body == BODY_EARTH && d < 15.0, "fireball body %d, %.1f m from the impact",
                      g_fx[k].body, d);
            seen = 1;
        }
    }
    CHECK(gone || !w.crafts[ci].alive);
    CHECK_MSG(seen, "no fireball after a 40 m/s sea crash");
}
