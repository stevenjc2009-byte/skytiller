// test_audit_auinv.c - audit of Part.inv (the far half of a docked craft is built turned 180 degrees).
// Metamorphic: a craft U and R = U turned 180 degrees about its centre of mass (every part x, y negated,
// inv toggled, flip and attach untouched - exactly what dock_merge does) must behave as U turned: forces
// negate, torques and resource flows match, boxes and anchors mirror, shield / expose flags match.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_audit_auinv.h"
#include "sim/aero.h"
#include "sim/abort.h"
#include "sim/collide_craft.h"
#include "sim/crossfeed.h"
#include "sim/debris.h"
#include "sim/dock.h"
#include "sim/fairing.h"
#include "sim/simint.h"
#include "sim/staging.h"
#include "sim/terrain.h"
#include "sim/wheel.h"

// ---------------------------------------------------------------- collision boxes
TEST(auinv_boxes_mirror_for_every_part) {
    int def, flip, side;
    for (def = 1; def < P_COUNT; def++) {
        if (def == P_ASTRONAUT) continue;
        for (flip = 0; flip < 2; flip++)
            for (side = 0; side < 2; side++) {
                static Craft u, r;
                CcBox bu[CC_MAX_BOX], br[CC_MAX_BOX];
                int nu, nr, k, bad = 0;
                float ru, rr;
                mk(&u, P_POD1);
                add(&u, def, side ? -1.0f : 1.0f, 0.3f, flip);
                u.parts[1].state |= PS_DEPLOYED;
                u.parts[1].anim = 1.0f;
                craft_recompute(&u);
                r = u;
                rot180(&r);
                nu = collide_craft_boxes(&u, bu, &ru);
                nr = collide_craft_boxes(&r, br, &rr);
                CHECK_MSG(nu == nr, "%s flip %d side %d: %d boxes vs %d turned", g_parts[def].name, flip, side, nu, nr);
                for (k = 0; k < nu && k < nr; k++)
                    if (!near_f(br[k].cx, -bu[k].cx, 2e-4) || !near_f(br[k].cy, -bu[k].cy, 2e-4) ||
                        !near_f(br[k].hw, bu[k].hw, 2e-4) || !near_f(br[k].hh, bu[k].hh, 2e-4)) {
                        CHECK_MSG(0, "%s flip %d side %d box %d: U (%.3f %.3f) turned (%.3f %.3f), want (%.3f %.3f)",
                                  g_parts[def].name, flip, side, k, (double)bu[k].cx, (double)bu[k].cy, (double)br[k].cx, (double)br[k].cy, (double)-bu[k].cx, (double)-bu[k].cy);
                        bad = 1;
                        break;
                    }
                (void)bad;
            }
    }
}

// ---------------------------------------------------------------- crossfeed
static void asparagus(Craft *bp) {
    int pr, t, s, b;
    blueprint_clear(bp);
    pr = blueprint_place_root(bp, P_PROBE);
    t = blueprint_attach(bp, P_TANK_2x4, pr, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_HERON, t, ATT_BOTTOM, 0.0f, 0);
    s = blueprint_attach(bp, P_SIDESEP, t, ATT_SIDE_R, -1.0f, 1);
    b = blueprint_attach(bp, P_TANK_1x4, s, ATT_SIDE_R, 1.4f, 1);
    blueprint_attach(bp, P_ENG_KESTREL, b, ATT_BOTTOM, 0.0f, 1);
    CHECK(blueprint_attach(bp, P_FUEL_LINE, b, ATT_SIDE_L, 1.2f, 1) >= 0);
    blueprint_autostage(bp);
}

TEST(auinv_fuel_line_links_the_same_tanks_when_turned) {
    static Craft bp, u, r;
    FeedEdge e[FEED_MAX_EDGES];
    int lab[CRAFT_MAX_PARTS], nu, nr;
    asparagus(&bp);
    blueprint_spawn(&bp, &u, 0.0, 0, 0);
    r = u;
    rot180(&r);
    sim_label(&u, lab, 1);
    nu = sim_feed_edges(&u, lab, e, FEED_MAX_EDGES);
    sim_label(&r, lab, 1);
    nr = sim_feed_edges(&r, lab, e, FEED_MAX_EDGES);
    CHECK(nu >= 1);
    CHECK_MSG(nr == nu, "fuel line links: %d upright, %d turned", nu, nr);
}

// ---------------------------------------------------------------- drag / exposure
static void shape(Craft *bp, int which) {
    int pod, t;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    if (which == 0) {   // rocket: nose, tank, fin and a side tank on one side only
        blueprint_attach(bp, P_NOSE_2, pod, ATT_TOP, 0.0f, 0);
        t = blueprint_attach(bp, P_TANK_2x8, pod, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(bp, P_FIN, t, ATT_SIDE_R, -3.0f, 1);
        blueprint_attach(bp, P_TANK_1x4, t, ATT_SIDE_R, 1.0f, 1);
        blueprint_attach(bp, P_ENG_HERON, t, ATT_BOTTOM, 0.0f, 0);
    } else {            // plane: one wing, an elevator, a jet
        t = blueprint_attach(bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
        blueprint_attach(bp, P_WING_L, t, ATT_SIDE_R, 0.0f, 1);
        blueprint_attach(bp, P_ELEVATOR, t, ATT_SIDE_R, -1.5f, 1);
        blueprint_attach(bp, P_JET_S, t, ATT_BOTTOM, 0.0f, 0);
    }
    blueprint_autostage(bp);
}

TEST(auinv_drag_and_exposure_match_when_turned) {
    static Craft bp, u, r;
    int sh, k, i;
    for (sh = 0; sh < 2; sh++) {
        shape(&bp, sh);
        blueprint_spawn(&bp, &u, 0.0, 1, 0);
        r = u;
        rot180(&r);
        for (k = 0; k < 24; k++) {
            double rot = 0.37 * k - 2.0, a = 0.61 * k + 0.2, sp = 150.0 + 40.0 * k;
            Vec2d v = v2d(sp * cos(a), sp * sin(a));
            AeroOut ou, orr;
            u.aeroN = r.aeroN = 0;
            u.rot = rot + SKY_PI;   // U turned = R at rot
            r.rot = rot;
            aero_compute(&u, v, 1.1, &ou);
            aero_compute(&r, v, 1.1, &orr);
            CHECK_MSG(near_f(orr.force.x, ou.force.x, 1e-3) && near_f(orr.force.y, ou.force.y, 1e-3),
                      "shape %d k %d: drag force (%.2f %.2f) upright-turned vs (%.2f %.2f) inv", sh, k, ou.force.x, ou.force.y, orr.force.x, orr.force.y);
            CHECK_MSG(near_f(orr.torque, ou.torque, 1e-2), "shape %d k %d: drag torque %.3f vs %.3f", sh, k, ou.torque, orr.torque);
            for (i = 0; i < u.nparts; i++)
                CHECK_MSG(near_f(r.parts[i].exposed, u.parts[i].exposed, 1e-4), "shape %d k %d part %s: exposed %.3f vs %.3f",
                          sh, k, g_parts[u.parts[i].def].name, u.parts[i].exposed, r.parts[i].exposed);
        }
    }
}

// ---------------------------------------------------------------- engines + RCS
TEST(auinv_engine_thrust_and_gimbal_match_when_turned) {
    static Craft bp, u;
    int sh, k, j;
    for (sh = 0; sh < 2; sh++) {
        double us[4] = { 0.0, 1.0, -1.0, NAN };
        shape(&bp, sh);
        blueprint_spawn(&bp, &u, 0.0, 1, 0);
        for (k = 0; k < u.nparts; k++)
            if (g_parts[u.parts[k].def].kind == PK_ENGINE) u.parts[k].state |= PS_ACTIVE;
        u.throttle = 1.0f;
        for (j = 0; j < 4; j++) {
            Craft cu = u, cr;
            Vec2d fu, fr;
            double tu, tr, thu, thr;
            cr = u;
            rot180(&cr);
            thu = physics_engines(&cu, 1.0, 200.0, TF_DT, us[j], 0.4, &fu, &tu);
            thr = physics_engines(&cr, 1.0, 200.0, TF_DT, us[j], 0.4, &fr, &tr);
            CHECK(thu > 1.0);
            CHECK_MSG(near_f(thu, thr, 1e-3), "shape %d u %.0f: thrust %.1f vs %.1f", sh, us[j], thu, thr);
            CHECK_MSG(near_f(fr.x, -fu.x, 1e-3) && near_f(fr.y, -fu.y, 1e-3), "shape %d u %.0f: force (%.1f %.1f) vs turned (%.1f %.1f)",
                      sh, us[j], fu.x, fu.y, fr.x, fr.y);
            CHECK_MSG(near_f(tr, tu, 1e-2), "shape %d u %.0f: torque %.2f vs %.2f", sh, us[j], tu, tr);
        }
    }
}

TEST(auinv_rcs_matches_when_turned) {
    Craft u;
    static const double cmd[7][3] = { {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {-1, 0, 0}, {0, -1, 0}, {0, 0, -1}, {0.5, -0.5, 0.5} };
    int k;
    mk(&u, P_POD1);
    add(&u, P_MONO_1, 0.0f, -1.2f, 0);
    add(&u, P_RCS_QUAD, 0.8f, 0.3f, 0);
    add(&u, P_RCS_SINGLE, -0.8f, -0.4f, 1);
    craft_recompute(&u);
    u.rcsOn = 1;
    for (k = 0; k < 7; k++) {
        Craft cu = u, cr = u;
        Vec2d fu, fr;
        double tu, tr, nu, nr;
        rot180(&cr);
        craft_recompute(&cr);
        nu = res_rcs(&cu, 0.0, 0.1, cmd[k][0], cmd[k][1], cmd[k][2], &fu, &tu);
        // the same physical command in the turned craft's own frame: translate axes negate, turn does not
        nr = res_rcs(&cr, 0.0, 0.1, -cmd[k][0], -cmd[k][1], cmd[k][2], &fr, &tr);
        CHECK_MSG(near_f(nu, nr, 1e-3), "rcs cmd %d: total %.2f vs %.2f", k, nu, nr);
        CHECK_MSG(near_f(fr.x, -fu.x, 1e-3) && near_f(fr.y, -fu.y, 1e-3), "rcs cmd %d: force (%.2f %.2f) vs (%.2f %.2f)", k, fu.x, fu.y, fr.x, fr.y);
        CHECK_MSG(near_f(tr, tu, 1e-3), "rcs cmd %d: torque %.2f vs %.2f", k, tu, tr);
    }
}

// ---------------------------------------------------------------- anchors: legs, wheels, dock faces, panels
TEST(auinv_legs_wheels_ports_panels_turn_with_the_part) {
    int def, flip, k;
    for (def = 1; def < P_COUNT; def++) {
        PartKind kd = g_parts[def].kind;
        if (kd != PK_LEGS && kd != PK_WHEEL && kd != PK_DOCK && kd != PK_SOLAR) continue;
        for (flip = 0; flip < 2; flip++) {
            Part u, r;
            Craft cu, cr;
            memset(&u, 0, sizeof u);
            u.def = (uint8_t)def;
            u.flip = (uint8_t)flip;
            u.x = 0.9f;
            u.y = 0.4f;
            u.anim = 1.0f;
            u.state = PS_DEPLOYED;
            u.temp = 290.0f;
            r = u;
            r.x = -u.x;
            r.y = -u.y;
            r.inv = 1;
            if (kd == PK_LEGS) {
                Vec2f fu = part_leg_foot(&u), fr = part_leg_foot(&r), hu = part_leg_hinge(&u), hr = part_leg_hinge(&r);
                CHECK_MSG(near_f(fr.x, -fu.x, 1e-4) && near_f(fr.y, -fu.y, 1e-4), "%s foot (%.3f %.3f) vs (%.3f %.3f)", g_parts[def].name, fu.x, fu.y, fr.x, fr.y);
                CHECK_MSG(near_f(hr.x, -hu.x, 1e-4) && near_f(hr.y, -hu.y, 1e-4), "%s hinge", g_parts[def].name);
            } else if (kd == PK_WHEEL) {
                Vec2f hu = wheel_hub(&u), hr = wheel_hub(&r);
                CHECK_MSG(near_f(hr.x, -hu.x, 1e-4) && near_f(hr.y, -hu.y, 1e-4), "%s hub (%.3f %.3f) vs (%.3f %.3f)", g_parts[def].name, hu.x, hu.y, hr.x, hr.y);
            } else if (kd == PK_DOCK) {
                Vec2f pu, nu, pr, nr;
                mk(&cu, P_POD1);
                cu.parts[1] = u;
                cu.parts[1].parent = 0;
                cu.parts[1].attach = ATT_TOP;
                cu.nparts = 2;
                cr = cu;
                rot180(&cr);
                if (dock_face(&cu, 1, &pu, &nu) && dock_face(&cr, 1, &pr, &nr))
                    CHECK_MSG(near_f(pr.x, -pu.x, 1e-4) && near_f(pr.y, -pu.y, 1e-4) && near_f(nr.x, -nu.x, 1e-4) && near_f(nr.y, -nu.y, 1e-4),
                              "%s port face", g_parts[def].name);
            } else {
                for (k = 0; k < 12; k++) {
                    Vec2d s = v2d(cos(0.5236 * k), sin(0.5236 * k));
                    float fu = res_panel_factor(&u, s), fr = res_panel_factor(&r, v2d(-s.x, -s.y));
                    CHECK_MSG(near_f(fu, fr, 1e-5), "%s panel factor %.3f vs %.3f", g_parts[def].name, fu, fr);
                }
            }
        }
    }
}

// ---------------------------------------------------------------- fairing shield
TEST(auinv_fairing_shields_the_same_parts_when_turned) {
    static Craft bp, u, r;
    int i, su = 0, mism = 0;
    blueprint_clear(&bp);
    i = blueprint_place_root(&bp, P_TANK_2x2);
    i = blueprint_attach(&bp, P_FAIRING_2, i, ATT_TOP, 0.0f, 0);
    i = blueprint_attach(&bp, P_POD1, i, ATT_TOP, 0.0f, 0);
    blueprint_attach(&bp, P_DOCK_1, i, ATT_TOP, 0.0f, 0);
    fairing_autofit(&bp);
    blueprint_autostage(&bp);
    blueprint_spawn(&bp, &u, 0.0, 1, 0);
    r = u;
    rot180(&r);
    for (i = 0; i < u.nparts; i++) { u.parts[i].state &= (uint8_t)~PS_SHIELDED; r.parts[i].state &= (uint8_t)~PS_SHIELDED; }
    fairing_shield(&u);
    fairing_shield(&r);
    for (i = 0; i < u.nparts; i++) {
        su += (u.parts[i].state & PS_SHIELDED) != 0;
        mism += ((u.parts[i].state & PS_SHIELDED) != 0) != ((r.parts[i].state & PS_SHIELDED) != 0);
    }
    CHECK(su >= 2);
    CHECK_MSG(mism == 0, "%d of %d parts shielded upright, %d differ when turned", su, u.nparts, mism);
}

// ---------------------------------------------------------------- drill bit
static double drill_ore(int turned) {
    static World w;
    Craft c;
    char why[40];
    const Part *p;
    int ci, k;
    double tipY, ore0;
    mk(&c, P_PROBE);
    add(&c, P_ORE_1, 0.0f, -1.5f, 0);
    add(&c, P_DRILL_S, 0.6f, -1.5f, 0);
    add(&c, P_RTG, -0.6f, 0.0f, 1);
    add(&c, P_BATT_PACK, 0.6f, 0.0f, 0);
    craft_recompute(&c);
    if (turned) rot180(&c);
    ci = put(&w, &c);
    c = w.crafts[ci];
    for (k = 0; k < c.nparts && g_parts[c.parts[k].def].kind != PK_DRILL; k++) {}
    p = &c.parts[k];
    // bit tip height above the com along the world's up (craft turned: rot = pi), in metres
    tipY = turned ? -((double)p->y + g_parts[p->def].h * 0.5 + g_parts[p->def].deployLen - c.com.y)
                  : (double)p->y - g_parts[p->def].h * 0.5 - g_parts[p->def].deployLen - c.com.y;
    w.crafts[ci].soi = BODY_MOON;
    w.crafts[ci].rot = turned ? SKY_PI : 0.0;
    w.crafts[ci].pos = v2d_add(body_pos(BODY_MOON, 0.0), v2d(0.0, g_bodies[BODY_MOON].radius + terrain_surface(BODY_MOON, SKY_PI * 0.5) - 0.1 - tipY));
    w.crafts[ci].grounded = 1;
    CHECK(res_toggle(&w.crafts[ci], PK_DRILL, why, sizeof why) == 1);
    for (k = 0; k < 120; k++) res_step(&w, ci, 0.0, TF_DT, 0.0, 1);
    ore0 = pool(&w.crafts[ci], 3);
    for (k = 0; k < 600; k++) res_step(&w, ci, 0.0, TF_DT, 0.0, 1);
    return pool(&w.crafts[ci], 3) - ore0;
}

TEST(auinv_drill_bit_reaches_the_ground_when_turned) {
    double up = drill_ore(0), tn = drill_ore(1);
    CHECK_NEAR(up, 20.0, 1e-3);
    CHECK_MSG(near_f(tn, up, 1e-3), "ore in 10 s: %.3f upright, %.3f turned (bit tip must follow the turned part)", up, tn);
}

// ---------------------------------------------------------------- debris geometry
TEST(auinv_antenna_pieces_mirror_when_turned) {
    int defs[3] = { P_ANT_WHIP, P_ANT_DISH, P_ANT_TOWER }, k, flip, i;
    for (k = 0; k < 3; k++)
        for (flip = 0; flip < 2; flip++) {
            Part u, r;
            PieceGeom gu[3], gr[3];
            int nu, nr;
            memset(&u, 0, sizeof u);
            u.def = (uint8_t)defs[k];
            u.flip = (uint8_t)flip;
            u.x = 0.7f;
            u.y = 0.9f;
            u.anim = 1.0f;
            r = u;
            r.x = -u.x;
            r.y = -u.y;
            r.inv = 1;
            nu = debris_antenna_geom(&u, gu);
            nr = debris_antenna_geom(&r, gr);
            CHECK(nu == nr);
            for (i = 0; i < nu && i < nr; i++)
                CHECK_MSG(near_f(gr[i].x, -gu[i].x, 1e-4) && near_f(gr[i].y, -gu[i].y, 1e-4) && gr[i].type == gu[i].type &&
                          near_f(gr[i].w, gu[i].w, 1e-4) && near_f(gr[i].h, gu[i].h, 1e-4),
                          "%s flip %d piece %d: (%.3f %.3f) vs turned (%.3f %.3f)", g_parts[defs[k]].name, flip, i, gu[i].x, gu[i].y, gr[i].x, gr[i].y);
        }
}

static int shards(const World *w, Vec2d *rel) {
    int i, n = 0;
    for (i = 0; i < SHARD_MAX; i++) if (w->shards[i].alive) rel[n++] = w->shards[i].rel;
    return n;
}

TEST(auinv_solar_array_pieces_start_mirrored_when_turned) {
    static World w;
    Craft u;
    Vec2d a[SHARD_MAX], b[SHARD_MAX];
    int na, nb, i, ci;
    mk(&u, P_PROBE);
    add(&u, P_SOLAR_ARRAY, 0.6f, 0.0f, 0);
    u.parts[1].state |= PS_DEPLOYED;
    u.parts[1].anim = 1.0f;
    craft_recompute(&u);
    ci = put(&w, &u);
    w.crafts[ci].parts[1].state |= PS_DESTROYED;
    w.crafts[ci].pos = v2d_add(body_pos(BODY_EARTH, 0.0), v2d(0.0, g_bodies[BODY_EARTH].radius + 4e5));
    debris_shatter(&w, ci);
    na = shards(&w, a);
    debris_clear(&w);
    rot180(&u);
    ci = put(&w, &u);
    w.crafts[ci].parts[1].state |= PS_DESTROYED;
    w.crafts[ci].pos = v2d_add(body_pos(BODY_EARTH, 0.0), v2d(0.0, g_bodies[BODY_EARTH].radius + 4e5));
    debris_shatter(&w, ci);
    nb = shards(&w, b);
    CHECK(na >= 2 && na == nb);
    {
        Vec2d c0 = v2d_sub(w.crafts[ci].pos, body_pos(BODY_EARTH, 0.0));
        for (i = 0; i < na && i < nb; i++) {
            Vec2d du = v2d_sub(a[i], c0), dr = v2d_sub(b[i], c0);
            CHECK_MSG(near_f(dr.x, -du.x, 1e-2) && near_f(dr.y, -du.y, 1e-2), "panel %d starts at (%.2f %.2f) from the craft, turned (%.2f %.2f)", i, du.x, du.y, dr.x, dr.y);
        }
    }
}

