// test_audit_auinv3.c - Part.inv audit, part 3 (agent auinv3): the astronaut's hatch of a pod in the turned
// half of a docked craft, and the autopilot's refusal to fly a craft whose engines (or landing shield) are
// turned. A turned craft R is U turned 180 degrees (rot180 in test_audit_auinv.h); see test_audit_auinv.h.
#include "test_audit_auinv.h"
#include "sim/autopilot.h"
#include "sim/collide_craft.h"
#include "sim/eva.h"

// ---------------------------------------------------------------- EVA hatch
// Four shapes: a wide tank under the pod, a wide tank above it (not in his way), a small tank beside
// the pod's lower half (in his way), a wide tank far out on the left.
static void hatch_craft(Craft *c, int shape) {
    mk(c, P_POD1);
    if (shape == 0) add(c, P_TANK_2x2, 0.0f, -1.2f, 0);
    else if (shape == 1) add(c, P_TANK_2x2, 0.0f, 1.2f, 0);
    else if (shape == 2) add(c, P_TANK_1x2, 1.4f, -0.5f, 0);
    else add(c, P_TANK_2x2, -2.9f, 0.0f, 0);   // far out on the pod's left: turned, it is right where the old hatch was
    craft_recompute(c);
}

TEST(auinv3_eva_hatch_is_mirrored_for_a_turned_pod) {
    int shape;
    for (shape = 0; shape < 4; shape++) {
        static Craft u, r;
        Vec2f hu, hr;
        hatch_craft(&u, shape);
        r = u;
        rot180(&r);
        craft_recompute(&r);
        hu = eva_hatch_local(&u, 0);
        hr = eva_hatch_local(&r, 0);
        CHECK_MSG(near_f(hr.x, -hu.x, 2e-3) && near_f(hr.y, -hu.y, 2e-3),
                  "shape %d: hatch U (%.3f %.3f), turned (%.3f %.3f), want (%.3f %.3f)", shape, hu.x, hu.y, hr.x, hr.y,
                  -hu.x, -hu.y);
    }
}

// Where the astronaut stands, in the craft frame about the com, against its collide boxes.
static int inside_own_boxes(const Craft *c, Vec2d apos, float aw, float ah) {
    CcBox b[CC_MAX_BOX];
    float rad;
    int n = collide_craft_boxes(c, b, &rad), k;
    Vec2d rel = v2d_rot(v2d_sub(apos, c->pos), -c->rot);
    for (k = 0; k < n; k++)
        if (fabs(rel.x - (double)b[k].cx) < (double)(b[k].hw + aw * 0.5f) - 1e-3 &&
            fabs(rel.y - (double)b[k].cy) < (double)(b[k].hh + ah * 0.5f) - 1e-3) return 1;
    return 0;
}

TEST(auinv3_eva_astronaut_leaves_on_the_mirrored_side_turned_as_the_pod) {
    int shape, turned;
    for (shape = 0; shape < 4; shape++) {
        Vec2d offU = v2d(0.0, 0.0);
        for (turned = 0; turned < 2; turned++) {
            static World w;
            static Craft c;
            int ci, ai;
            Vec2d off;
            double dr;
            hatch_craft(&c, shape);
            if (turned) {
                rot180(&c);
                craft_recompute(&c);
            }
            ci = put(&w, &c);
            w.crafts[ci].pos = v2d_add(body_pos(BODY_EARTH, 0.0), v2d(0.0, g_bodies[BODY_EARTH].radius + 4e5));
            w.crafts[ci].vel = body_vel(BODY_EARTH, 0.0);
            ai = world_eva(&w);
            CHECK(ai >= 0);
            if (ai < 0) continue;
            off = v2d_sub(w.crafts[ai].pos, w.crafts[ci].pos);
            dr = fabs(wrap_angle(w.crafts[ai].rot - w.crafts[ci].rot));
            if (!turned) {
                offU = off;
                CHECK_MSG(dr < 1e-3, "shape %d: upright pod, astronaut turned %.3f rad", shape, dr);
            } else {
                CHECK_MSG(near_f(off.x, -offU.x, 2e-3) && near_f(off.y, -offU.y, 2e-3),
                          "shape %d: astronaut at (%.3f %.3f) of the craft, want mirrored (%.3f %.3f)", shape, off.x, off.y,
                          -offU.x, -offU.y);
                CHECK_MSG(fabs(dr - SKY_PI) < 1e-3, "shape %d: turned pod, astronaut turned %.3f rad from the craft, want pi", shape, dr);
            }
            CHECK_MSG(!inside_own_boxes(&w.crafts[ci], w.crafts[ai].pos, g_parts[P_ASTRONAUT].w, g_parts[P_ASTRONAUT].h),
                      "shape %d turned %d: astronaut appears inside the craft's own collide box", shape, turned);
        }
    }
}

// ---------------------------------------------------------------- autopilot: turned engines / shield
// The upper stage of the reference rocket (pod, shield, tank, Lumen) in a circular Earth orbit.
static void apbp(Craft *bp) {
    int pod, sh, d1, t1, e1;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    sh = blueprint_attach(bp, P_HEATSHIELD_2, pod, ATT_BOTTOM, 0.0f, 0);
    d1 = blueprint_attach(bp, P_DECOUPLER_2, sh, ATT_BOTTOM, 0.0f, 0);
    t1 = blueprint_attach(bp, P_TANK_2x4, d1, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_RTG, t1, ATT_SIDE_R, 0.0f, 1);
    e1 = blueprint_attach(bp, P_ENG_LUMEN, t1, ATT_BOTTOM, 0.0f, 0);
    (void)e1;
    blueprint_autostage(bp);
}

// turned: 0 = as built, 1 = whole craft turned 180 (every part inv), 2 = only the engine turned.
static int ap_world(World *w, int turned) {
    Craft bp;
    int ci, i;
    double alt = 46000.0, R = g_bodies[BODY_EARTH].radius + alt;
    apbp(&bp);
    ci = tf_spawn(w, &bp);
    tf_place(w, ci, BODY_EARTH, 0.0, alt, 0, 0.0, sqrt(g_bodies[BODY_EARTH].gm / R));
    w->crafts[ci].rot = 0.0;
    if (turned == 1) rot180(&w->crafts[ci]);
    if (turned == 2)
        for (i = 0; i < w->crafts[ci].nparts; i++)
            if (g_parts[w->crafts[ci].parts[i].def].kind == PK_ENGINE) w->crafts[ci].parts[i].inv = 1;
    craft_recompute(&w->crafts[ci]);
    return ci;
}

#define WHY_ENG "ENGINES FACE THE WRONG WAY"
#define WHY_SHD "SHIELD FACES THE WRONG WAY"

static int refused_with(const Autopilot *ap, int started, const char *why) {
    return !started && !ap_running(ap) && strcmp(ap->why, why) == 0;
}

TEST(auinv3_autopilot_refuses_turned_engines) {
    int turned;
    for (turned = 0; turned < 3; turned++) {
        static World w;
        static Autopilot ap;
        int ok;
        ap_world(&w, turned);
        ok = ap_start(&ap, &w, BODY_MOON);
        if (turned) CHECK_MSG(refused_with(&ap, ok, WHY_ENG), "turned %d: ap_start started=%d why '%s'", turned, ok, ap.why);
        else CHECK_MSG(ok, "upright craft refused: '%s'", ap.why);
        ap_world(&w, turned);
        ok = ap_start_node(&ap, &w, w.time + 400.0, v2d(100.0, 0.0));
        if (turned) CHECK_MSG(refused_with(&ap, ok, WHY_ENG), "turned %d: ap_start_node started=%d why '%s'", turned, ok, ap.why);
        else CHECK_MSG(ok, "upright craft: node refused '%s'", ap.why);
        ap_world(&w, turned);
        {
            MnvBurn b;
            memset(&b, 0, sizeof b);
            b.t = w.time + 400.0;
            b.pro = 100.0;
            b.body = BODY_EARTH;
            ok = ap_start_nodes(&ap, &w, &b, 1);
        }
        if (turned) CHECK_MSG(refused_with(&ap, ok, WHY_ENG), "turned %d: ap_start_nodes started=%d why '%s'", turned, ok, ap.why);
        else CHECK_MSG(ok, "upright craft: nodes refused '%s'", ap.why);
        ap_world(&w, turned);
        ok = ap_start_land(&ap, &w);
        if (turned) CHECK_MSG(refused_with(&ap, ok, WHY_ENG), "turned %d: ap_start_land started=%d why '%s'", turned, ok, ap.why);
        else CHECK_MSG(strcmp(ap.why, WHY_ENG) != 0, "upright craft: land refused with the turned-engine message");
        ap_world(&w, turned);
        ok = ap_start_dock(&ap, &w, 5);
        if (turned) CHECK_MSG(refused_with(&ap, ok, WHY_ENG), "turned %d: ap_start_dock started=%d why '%s'", turned, ok, ap.why);
        else CHECK_MSG(strcmp(ap.why, WHY_ENG) != 0, "upright craft: dock refused with the turned-engine message");
    }
}

TEST(auinv3_autopilot_landing_refuses_a_turned_shield) {
    static World w;
    static Autopilot ap;
    int ci, i, ok;
    ci = ap_world(&w, 0);
    for (i = 0; i < w.crafts[ci].nparts; i++)   // shield alone turned, engine as built
        if (g_parts[w.crafts[ci].parts[i].def].kind == PK_HEATSHIELD) w.crafts[ci].parts[i].inv = 1;
    craft_recompute(&w.crafts[ci]);
    ok = ap_start_land(&ap, &w);
    CHECK_MSG(refused_with(&ap, ok, WHY_SHD), "started=%d why '%s'", ok, ap.why);
    ok = ap_start(&ap, &w, BODY_MOON);   // a trip never meets the air: the shield does not matter
    CHECK_MSG(ok, "trip with a turned shield refused: '%s'", ap.why);
}

TEST(auinv3_autopilot_refuses_a_turned_solid_booster) {
    static World w;
    static Autopilot ap;
    int ci = ap_world(&w, 0), k, ok;
    k = add(&w.crafts[ci], P_SRB_S, 0.0f, -3.0f, 0);
    w.crafts[ci].parts[k].inv = 1;
    craft_recompute(&w.crafts[ci]);
    ok = ap_start(&ap, &w, BODY_MOON);
    CHECK_MSG(refused_with(&ap, ok, WHY_ENG), "started=%d why '%s'", ok, ap.why);
}
