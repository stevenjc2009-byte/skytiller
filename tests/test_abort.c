// test_abort.c - FLY-3: ABORT fires the pod clear of the rocket and its chute brings it down,
// from the pad, on the way up with boosters that can't be switched off, and from a falling craft.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/abort.h"
#include "sim/bodies.h"
#include "sim/simint.h"

static World s_w;


// Runs until the pod is down (or 600 s). Returns 1 when it landed whole with its crew; *near =
// the smallest gap to the rest after the first second.
static int ride_down(int pc, double *near, double *vEnd) {
    int i, uid = s_w.crafts[pc].uid, crew = s_w.crafts[pc].crew, np = s_w.crafts[pc].nparts;
    *near = 1e9;
    *vEnd = 0.0;
    for (i = 0; i < 600 * 60; i++) {
        Craft *c;
        int k;
        double v;
        world_step(&s_w, TF_DT);
        s_w.nevents = 0;
        pc = -1;
        for (k = 0; k < WORLD_MAX_CRAFTS; k++) if (s_w.crafts[k].alive && s_w.crafts[k].uid == uid) pc = k;
        if (pc < 0) return 0;
        c = &s_w.crafts[pc];
        for (k = 0; k < WORLD_MAX_CRAFTS; k++)
            if (k != pc && s_w.crafts[k].alive && s_w.crafts[k].soi == c->soi && i > 60) {
                double d = v2d_len(v2d_sub(s_w.crafts[k].pos, c->pos));
                if (d < *near) *near = d;
            }
        v = v2d_len(tf_rel_vel(&s_w, pc));
        if (c->grounded) return c->crew == crew && crew > 0 && c->nparts == np;
        *vEnd = v;
    }
    return 0;
}

static void boosted(Craft *bp) {   // ref2 with two solid boosters on the lower tank
    int t;
    tf_ref2(bp);
    t = blueprint_attach(bp, P_SIDESEP, tf_find(bp, P_TANK_2x8), ATT_SIDE_R, 0.0f, 1);
    CHECK(t >= 0 && blueprint_attach(bp, P_SRB_S, t, ATT_SIDE_R, 0.0f, 1) >= 0);
    blueprint_autostage(bp);
}

static int fire(int ci) {
    int pc;
    CHECK(abort_why(&s_w.crafts[ci]) == NULL);
    pc = abort_fire(&s_w, ci);
    CHECK(pc >= 0);
    return pc;
}

TEST(abort_from_the_pad_lands_the_crew) {
    Craft bp;
    double near, v;
    int ci, pc, ok;
    tf_ref2(&bp);
    ci = tf_spawn(&s_w, &bp);
    tf_run(&s_w, 2.0);
    CHECK(tf_count(&s_w, -1) == 1);
    pc = fire(ci);
    CHECK(s_w.active == pc && tf_count(&s_w, -1) == 2);
    CHECK(tf_find(&s_w.crafts[pc], P_POD1) >= 0 && tf_find(&s_w.crafts[pc], P_TANK_2x8) < 0);
    CHECK(tf_find(&s_w.crafts[pc], P_TANK_2x4) < 0);   // the nearest separator, not the lower one
    ok = ride_down(pc, &near, &v);
    printf("  pad abort: touches down at %.1f m/s, never nearer than %.1f m to the rocket\n", v, near);
    CHECK(ok && v < 8.0 && near > 4.0);
}

TEST(abort_on_the_way_up_with_boosters_burning) {
    static const double at[] = { 1.0, 3.0, 8.0, 15.0, 30.0, 50.0 };
    int k;
    for (k = 0; k < 6; k++) {
        Craft bp;
        double near, v, sp, h;
        int ci, pc, ok;
        boosted(&bp);
        ci = tf_spawn(&s_w, &bp);
        s_w.crafts[ci].sas = 1;
        s_w.crafts[ci].throttle = 1.0f;
        world_stage(&s_w);
        tf_run(&s_w, at[k]);
        sp = v2d_len(tf_rel_vel(&s_w, ci));
        h = v2d_len(tf_rel_pos(&s_w, ci)) - g_bodies[BODY_EARTH].radius;
        pc = fire(ci);
        ok = ride_down(pc, &near, &v);
        printf("  abort %.0f s after launch (%.0f m, %.0f m/s): down at %.1f m/s, gap %.1f m, %s\n", at[k], h, sp, v, near,
               ok ? "crew safe" : "LOST");
        CHECK_MSG(ok && v < 8.0 && near > 4.0, "abort at %.0f s", at[k]);
    }
}

TEST(abort_while_tumbling_down) {
    int a;
    for (a = 0; a < 12; a++) {
        Craft bp;
        double near, v;
        int ci, pc, ok;
        tf_ref2(&bp);
        ci = tf_spawn(&s_w, &bp);
        tf_place(&s_w, ci, BODY_EARTH, 1.2, 900.0, 1, -60.0, 20.0);
        s_w.crafts[ci].rot = wrap_angle((double)a * SKY_PI / 6.0);
        s_w.crafts[ci].angv = 0.4;
        s_w.crafts[ci].sas = 0;
        pc = fire(ci);
        ok = ride_down(pc, &near, &v);
        CHECK_MSG(ok && v < 8.0, "start %d deg: %s, %.1f m/s, gap %.1f", a * 30, ok ? "safe" : "lost", v, near);
    }
}

// After ABORT the pod's next stage holds parts it still has (no empty "NEXT n" button).
TEST(abort_next_stage_is_not_empty) {
    static const double at[] = { 0.0, 3.0, 15.0 };
    int k;
    for (k = 0; k < 3; k++) {
        Craft bp;
        const Craft *c;
        int ci, pc, i, n = 0;
        boosted(&bp);
        ci = tf_spawn(&s_w, &bp);
        if (at[k] > 0.0) {
            s_w.crafts[ci].sas = 1;
            s_w.crafts[ci].throttle = 1.0f;
            world_stage(&s_w);
            tf_run(&s_w, at[k]);
        }
        pc = fire(ci);
        c = &s_w.crafts[pc];
        if (c->nextStage > craft_max_stage(c)) continue;
        for (i = 0; i < c->nparts; i++) n += part_alive(&c->parts[i]) && c->parts[i].stage == c->nextStage;
        CHECK_MSG(n > 0, "abort at %.0f s: NEXT %d has no parts (max %d)", at[k], c->nextStage + 1, craft_max_stage(c) + 1);
    }
}

TEST(abort_says_why_not) {
    Craft bp, c;
    int ci, pod, k;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
    ci = tf_spawn(&s_w, &bp);
    CHECK(abort_why(&s_w.crafts[ci]) != NULL && abort_fire(&s_w, ci) < 0 && tf_count(&s_w, -1) == 1);
    tf_ref2(&bp);
    ci = tf_spawn(&s_w, &bp);
    c = s_w.crafts[ci];
    for (k = 0; k < c.nparts; k++) if (g_parts[c.parts[k].def].kind == PK_DECOUPLER) c.parts[k].state |= PS_ACTIVE;
    CHECK(abort_why(&c) != NULL);                   // fired separators do not count
    s_w.crafts[ci].remote = 1;                      // another player's craft is never touched
    CHECK(abort_fire(&s_w, ci) < 0 && tf_count(&s_w, -1) == 1);
}

// A pod that hangs on a side separator is freed there; the piece is a normal craft with its crew.
TEST(abort_through_a_side_separator) {
    Craft bp;
    int root, s, p, ci, pc;
    blueprint_clear(&bp);
    root = blueprint_place_root(&bp, P_PROBE);
    s = blueprint_attach(&bp, P_TANK_2x8, root, ATT_BOTTOM, 0.0f, 0);
    s = blueprint_attach(&bp, P_SIDESEP, s, ATT_SIDE_R, 0.0f, 0);
    CHECK(s >= 0);
    p = blueprint_attach(&bp, P_POD1, s, ATT_SIDE_R, 0.0f, 0);
    if (p < 0) p = blueprint_attach(&bp, P_TANK_1x2, s, ATT_SIDE_R, 0.0f, 0);
    if (p >= 0 && bp.parts[p].def != P_POD1) p = blueprint_attach(&bp, P_POD1, p, ATT_TOP, 0.0f, 0);
    CHECK(p >= 0);
    ci = tf_spawn(&s_w, &bp);
    tf_place(&s_w, ci, BODY_EARTH, 1.2, 500.0, 1, 0.0, 0.0);
    s_w.crafts[ci].crew = 1;
    s_w.crafts[ci].throttle = 1.0f;
    pc = fire(ci);
    for (p = 0; p < WORLD_MAX_CRAFTS; p++)          // nothing that stays behind keeps pushing
        CHECK(!s_w.crafts[p].alive || s_w.crafts[p].throttle == 0.0f);
    CHECK(tf_find(&s_w.crafts[pc], P_POD1) >= 0 && tf_find(&s_w.crafts[pc], P_TANK_2x8) < 0);
    CHECK(s_w.crafts[pc].kind == CRAFT_ROCKET && s_w.crafts[pc].crew == 1 && s_w.active == pc);
    CHECK(v2d_len(v2d_sub(s_w.crafts[pc].vel, s_w.crafts[ci == pc ? (pc ? 0 : 1) : ci].vel)) > 25.0);
}

// ---------- ASK-A12: the boosters ABORT lit drop off once burnt out ----------

// Pod, decoupler, tank, engine below; escape boosters on side separators on the pod, the chute on top.
static void escape_rocket(Craft *bp) {
    int pod, d, t;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    blueprint_attach(bp, P_CHUTE, pod, ATT_TOP, 0.0f, 0);
    d = blueprint_attach(bp, P_DECOUPLER_1, pod, ATT_BOTTOM, 0.0f, 0);
    t = blueprint_attach(bp, P_TANK_2x8, d, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    t = blueprint_attach(bp, P_SIDESEP, pod, ATT_SIDE_R, 0.0f, 1);
    CHECK(t >= 0 && blueprint_attach(bp, P_SRB_S, t, ATT_SIDE_R, 2.0f, 1) >= 0);
    blueprint_autostage(bp);
}

static int count_kind(const Craft *c, PartKind k) {
    int i, n = 0;
    for (i = 0; i < c->nparts; i++) n += g_parts[c->parts[i].def].kind == k;
    return n;
}

static int by_uid(int uid) {
    int k;
    for (k = 0; k < WORLD_MAX_CRAFTS; k++)
        if (s_w.crafts[k].alive && s_w.crafts[k].uid == uid) return k;
    return -1;
}

TEST(abort_spent_boosters_drop_off) {
    static const double h[] = { 0.0, 3000.0 };
    int k, j;
    for (k = 0; k < 2; k++) {
        Craft bp;
        int ci, pc, uid, i, boosters;
        escape_rocket(&bp);
        ci = tf_spawn(&s_w, &bp);
        if (h[k] > 0.0) tf_place(&s_w, ci, BODY_EARTH, 1.2, h[k], 1, 20.0, 0.0);
        else tf_run(&s_w, 1.0);
        pc = fire(ci);
        uid = s_w.crafts[pc].uid;
        boosters = count_kind(&s_w.crafts[pc], PK_SRB);
        CHECK_MSG(boosters == 2, "%d boosters left with the pod", boosters);
        tf_run(&s_w, 1.0);
        CHECK_MSG(count_kind(&s_w.crafts[by_uid(uid)], PK_SRB) == 2, "burning boosters stay on");
        for (i = 0; i < 90 * 60 && (pc = by_uid(uid)) >= 0 && count_kind(&s_w.crafts[pc], PK_SRB); i++)
            tf_run(&s_w, TF_DT);
        CHECK(pc >= 0 && count_kind(&s_w.crafts[pc], PK_SRB) == 0);
        CHECK(s_w.active == pc && s_w.crafts[pc].crew == 1 && count_kind(&s_w.crafts[pc], PK_CHUTE) == 1);
        for (j = 0, i = 0; j < WORLD_MAX_CRAFTS; j++)   // each booster left with its side clamp
            if (j != pc && s_w.crafts[j].alive && s_w.crafts[j].nparts == 2 &&
                count_kind(&s_w.crafts[j], PK_SRB) == 1) i++;
        CHECK_MSG(i == 2, "%d loose boosters", i);
        {
            double near, v;
            int ok;
            tf_run(&s_w, 400.0);   // they took the pod high: the first part of the fall
            ok = ride_down(by_uid(uid), &near, &v);
            printf("  escape boosters dropped, from %.0f m: down at %.1f m/s, %s\n", h[k], v, ok ? "crew safe" : "LOST");
            CHECK(ok && v < 8.0);
        }
    }
}

// A booster the player lit by himself stays on, burnt out or not.
TEST(abort_keeps_boosters_it_did_not_light) {
    Craft bp;
    int ci, pc, i;
    escape_rocket(&bp);
    ci = tf_spawn(&s_w, &bp);
    for (i = 0; i < s_w.crafts[ci].nparts; i++)   // lit before ABORT
        if (g_parts[s_w.crafts[ci].parts[i].def].kind == PK_SRB) s_w.crafts[ci].parts[i].state |= PS_ACTIVE;
    tf_place(&s_w, ci, BODY_EARTH, 1.2, 8000.0, 1, 20.0, 0.0);
    pc = fire(ci);
    for (i = 0; i < s_w.crafts[pc].nparts; i++)
        if (g_parts[s_w.crafts[pc].parts[i].def].kind == PK_SRB) s_w.crafts[pc].parts[i].fuel = 0.0f;
    tf_run(&s_w, 1.0);
    CHECK(count_kind(&s_w.crafts[s_w.active], PK_SRB) == 2);
}

// A booster on the nose with the only parachute on top of it: letting go would take the chute.
TEST(abort_keeps_a_booster_that_carries_the_only_chute) {
    Craft bp;
    int pod, s, d, ci, pc, i;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    s = blueprint_attach(&bp, P_SRB_S, pod, ATT_TOP, 0.0f, 0);
    CHECK(s >= 0 && blueprint_attach(&bp, P_CHUTE, s, ATT_TOP, 0.0f, 0) >= 0);
    d = blueprint_attach(&bp, P_DECOUPLER_1, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_TANK_2x8, d, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    ci = tf_spawn(&s_w, &bp);
    tf_place(&s_w, ci, BODY_EARTH, 1.2, 3000.0, 1, 20.0, 0.0);
    pc = fire(ci);
    for (i = 0; i < s_w.crafts[pc].nparts; i++)
        if (g_parts[s_w.crafts[pc].parts[i].def].kind == PK_SRB) s_w.crafts[pc].parts[i].fuel = 0.0f;
    tf_run(&s_w, 1.0);
    CHECK(count_kind(&s_w.crafts[s_w.active], PK_SRB) == 1 && count_kind(&s_w.crafts[s_w.active], PK_CHUTE) == 1);
}

// An escape booster on the nose (no parachute on it) goes too, and the pod's chute stays.
TEST(abort_drops_a_booster_on_the_nose) {
    Craft bp;
    int pod, t, d, ci, uid, pc, i;
    double near, v;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    CHECK(blueprint_attach(&bp, P_SRB_S, pod, ATT_TOP, 0.0f, 0) >= 0);
    CHECK(blueprint_attach(&bp, P_CHUTE_RADIAL, pod, ATT_SIDE_R, 0.0f, 1) >= 0);
    d = blueprint_attach(&bp, P_DECOUPLER_1, pod, ATT_BOTTOM, 0.0f, 0);
    t = blueprint_attach(&bp, P_TANK_2x8, d, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_ENG_WREN, t, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    ci = tf_spawn(&s_w, &bp);
    tf_run(&s_w, 1.0);
    pc = fire(ci);
    uid = s_w.crafts[pc].uid;
    for (i = 0; i < 90 * 60 && (pc = by_uid(uid)) >= 0 && count_kind(&s_w.crafts[pc], PK_SRB); i++)
        tf_run(&s_w, TF_DT);
    CHECK(pc >= 0 && count_kind(&s_w.crafts[pc], PK_SRB) == 0 && count_kind(&s_w.crafts[pc], PK_CHUTE) == 2);
    tf_run(&s_w, 0.5);
    i = ride_down(by_uid(uid), &near, &v);
    printf("  nose booster dropped: down at %.1f m/s, %s\n", v, i ? "crew safe" : "LOST");
    CHECK(i && v < 8.0);
}
