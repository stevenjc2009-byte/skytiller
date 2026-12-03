// test_world_rails.c - SOI transitions, rails warp stops and their event reasons, background
// craft crossing a moon's SOI on rails, parked-craft cooling, crew with no seat after a
// split, world_cull, and the toast text of the new events.
#include <math.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/orbit.h"
#include "sim/staging.h"
#include "game/flight_fmt.h"

static void probe_bp(Craft *bp) {
    int pod;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_PROBE);
    blueprint_attach(bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0);
}

static int count_warp_events(const World *w, int why) {
    int i, n = 0;
    for (i = 0; i < w->nevents; i++)
        if (w->events[i].type == EV_WARP_STOP && w->events[i].part == why) n++;
    return n;
}

// Place craft ci on an Earth orbit at the Moon's distance (apoapsis) that meets the Moon's
// SOI: scans the starting angle until orbit_find_encounter finds the Moon. Returns the
// entry time (-1 if none found).
static double place_on_moon_orbit(World *w, int ci) {
    const Body *e = &g_bodies[BODY_EARTH], *m = &g_bodies[BODY_MOON];
    double alt = m->orbitRadius - e->radius, vc = sqrt(e->gm / m->orbitRadius), a;
    for (a = 0.3; a < 6.2; a += 0.01) {
        Orbit o;
        int child;
        double te;
        tf_place(w, ci, BODY_EARTH, a, alt, 0, 0.0, 0.85 * vc);
        orbit_from_state(&o, BODY_EARTH, e->gm, tf_rel_pos(w, ci), tf_rel_vel(w, ci), w->time);
        if (orbit_find_encounter(&o, w->time, w->time + 3.0 * o.period, &child, &te) &&
            child == BODY_MOON && te > w->time + 2000.0)
            return te;
    }
    return -1.0;
}

TEST(soi_check_switches_body_both_ways) {
    static World w;
    Craft bp;
    int ci;
    const Body *m = &g_bodies[BODY_MOON];
    probe_bp(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_MOON, 0.7, m->soi * 0.97 - m->radius, 0, 0.0, 0.0);
    w.crafts[ci].soi = BODY_EARTH;   // inside the Moon's SOI but still filed under Earth
    world_step(&w, TF_DT);
    CHECK(w.crafts[ci].soi == BODY_MOON);
    CHECK(tf_events(&w, EV_SOI_CHANGE, 0) == 1);
    CHECK(w.nevents >= 1 && w.events[w.nevents - 1].part == BODY_MOON);
    w.nevents = 0;
    tf_place(&w, ci, BODY_MOON, 0.7, m->soi * 1.03 - m->radius, 0, 0.0, 0.0);
    world_step(&w, TF_DT);   // now outside: back to Earth
    CHECK(w.crafts[ci].soi == BODY_EARTH);
    CHECK(tf_events(&w, EV_SOI_CHANGE, 0) == 1);
    CHECK(w.events[w.nevents - 1].part == BODY_EARTH);
}

TEST(rails_encounter_drops_to_1x_and_says_why) {
    static World w;
    Craft bp;
    int ci;
    double te;
    probe_bp(&bp);
    ci = tf_spawn(&w, &bp);
    te = place_on_moon_orbit(&w, ci);
    CHECK_MSG(te > 0.0, "no Moon encounter orbit found");
    if (te < 0.0) return;
    w.warpIndex = 10;   // 100000x
    while (w.warpIndex > 0 && w.time < te + 5000.0) world_step(&w, TF_DT);
    CHECK(w.warpIndex == 0);
    CHECK_NEAR(w.time, te, 1.0);
    CHECK(count_warp_events(&w, WARP_WHY_ENCOUNTER + BODY_MOON) == 1);
    w.nevents = 0;
    world_step(&w, TF_DT);   // the rails state is released: plain 1x from here
    CHECK(w.crafts[ci].soi == BODY_MOON);
    CHECK(!w.crafts[ci].onRails);
}

TEST(rails_atmosphere_and_soi_exit_say_why) {
    static World w;
    Craft bp;
    int ci;
    const Body *e = &g_bodies[BODY_EARTH], *m = &g_bodies[BODY_MOON];
    double alt = 400000.0;
    probe_bp(&bp);
    ci = tf_spawn(&w, &bp);   // apoapsis 400 km, periapsis far inside the air
    tf_place(&w, ci, BODY_EARTH, 0.3, alt, 0, 0.0, 0.5 * sqrt(e->gm / (e->radius + alt)));
    w.warpIndex = 8;
    while (w.warpIndex > 0 && w.time < 3.0e5) world_step(&w, TF_DT);
    CHECK(w.warpIndex == 0);
    CHECK(count_warp_events(&w, WARP_WHY_ATMOSPHERE) == 1);
    CHECK(count_warp_events(&w, WARP_WHY_SOI_EXIT + BODY_EARTH) == 0);
    // escape-ish orbit round the Moon that leaves its SOI
    w.nevents = 0;
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_MOON, 0.5, 2.1e5, 0, 0.0, 1.40 * sqrt(m->gm / (m->radius + 2.1e5)));
    w.warpIndex = 8;
    while (w.warpIndex > 0 && w.time < 3.0e6) world_step(&w, TF_DT);
    CHECK(w.warpIndex == 0);
    CHECK(count_warp_events(&w, WARP_WHY_SOI_EXIT + BODY_MOON) == 1);   // names the body it leaves
}

TEST(rails_blocked_without_orbit_says_why) {
    static World w;
    Craft bp;
    int ci;
    probe_bp(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EARTH, 0.3, 400000.0, 0, 0.0, 200.0);
    w.crafts[ci].vel.x = NAN;   // no valid orbit can be built from this
    w.warpIndex = 8;
    world_step(&w, TF_DT);
    CHECK(w.warpIndex == 0);
    CHECK(count_warp_events(&w, WARP_WHY_ORBIT) == 1);
}

TEST(rails_background_craft_ends_in_moon_soi_at_high_warp) {
    static World w;
    Craft bp, c2;
    int act, bg;
    double te;
    const Body *e = &g_bodies[BODY_EARTH];
    probe_bp(&bp);
    act = tf_spawn(&w, &bp);
    tf_place(&w, act, BODY_EARTH, 0.3, 40000.0, 0, 0.0, sqrt(e->gm / (e->radius + 40000.0)));
    memcpy(&c2, &w.crafts[act], sizeof c2);
    bg = world_add_craft(&w, &c2);
    te = place_on_moon_orbit(&w, bg);
    CHECK_MSG(te > 0.0, "no Moon encounter orbit found");
    if (te < 0.0) return;
    w.warpIndex = 10;
    while (w.time < te + 600.0 && w.warpIndex == 10) world_step(&w, TF_DT);
    CHECK(w.warpIndex == 10);
    CHECK(w.crafts[bg].soi == BODY_MOON);
    CHECK(w.crafts[bg].onRails && w.crafts[bg].orbit.body == BODY_MOON);
    CHECK(w.crafts[act].soi == BODY_EARTH);
}

TEST(rails_background_craft_crossing_whole_soi_in_one_step) {
    static World w;
    Craft bp, c2;
    int act, bg;
    double te, tEnd;
    const Body *e = &g_bodies[BODY_EARTH];
    Vec2d plainR, plainV, r;
    Orbit o0;
    probe_bp(&bp);
    act = tf_spawn(&w, &bp);
    tf_place(&w, act, BODY_EARTH, 0.3, 40000.0, 0, 0.0, sqrt(e->gm / (e->radius + 40000.0)));
    memcpy(&c2, &w.crafts[act], sizeof c2);
    bg = world_add_craft(&w, &c2);
    te = place_on_moon_orbit(&w, bg);
    CHECK_MSG(te > 0.0, "no Moon encounter orbit found");
    if (te < 0.0) return;
    orbit_from_state(&o0, BODY_EARTH, e->gm, tf_rel_pos(&w, bg), tf_rel_vel(&w, bg), w.time);
    tEnd = te + 3.0e5;   // far past the whole Moon pass, in a single step
    w.warpIndex = 10;
    world_step(&w, tEnd / 1.0e5);
    orbit_state_at(&o0, w.time, &plainR, &plainV);
    r = v2d_sub(w.crafts[bg].pos, body_pos(w.crafts[bg].soi, w.time));
    if (w.crafts[bg].soi == BODY_EARTH)
        CHECK_MSG(v2d_len(v2d_sub(plainR, r)) > 1000.0, "flew straight through the Moon SOI");
}

TEST(parked_craft_cools_down) {
    static World w;
    Craft bp, c2;
    int act, ci;
    const Body *e = &g_bodies[BODY_EARTH];
    probe_bp(&bp);
    act = tf_spawn(&w, &bp);   // the active craft is in orbit; the other one sits parked
    tf_place(&w, act, BODY_EARTH, 0.3, 40000.0, 0, 0.0, sqrt(e->gm / (e->radius + 40000.0)));
    blueprint_spawn(&bp, &c2, 0.0, 0, 0);
    ci = world_add_craft(&w, &c2);
    w.crafts[ci].parked = 1;
    w.crafts[ci].parkRel = v2d_sub(w.crafts[ci].pos, body_pos(w.crafts[ci].soi, w.time));
    w.crafts[ci].parts[0].temp = 800.0f;
    tf_run(&w, 60.0);
    CHECK(w.crafts[ci].parked);
    CHECK_MSG(w.crafts[ci].parts[0].temp < 790.0f, "1x: still %.1f K", (double)w.crafts[ci].parts[0].temp);
    CHECK(w.crafts[ci].parts[0].temp > 260.0f);
}

TEST(parked_craft_cools_under_rails_warp) {
    static World w;
    Craft bp, c2;
    int act, pk;
    const Body *e = &g_bodies[BODY_EARTH];
    probe_bp(&bp);
    act = tf_spawn(&w, &bp);
    tf_place(&w, act, BODY_EARTH, 0.3, 40000.0, 0, 0.0, sqrt(e->gm / (e->radius + 40000.0)));
    blueprint_spawn(&bp, &c2, 0.0, 0, 0);   // a second craft, parked on the pad
    pk = world_add_craft(&w, &c2);
    w.crafts[pk].parked = 1;
    w.crafts[pk].parkRel = v2d_sub(w.crafts[pk].pos, body_pos(w.crafts[pk].soi, w.time));
    w.crafts[pk].parts[0].temp = 800.0f;
    w.warpIndex = 6;   // 100x
    world_step(&w, TF_DT);
    CHECK(w.warpIndex == 6 && w.crafts[pk].parked);
    CHECK_MSG(w.crafts[pk].parts[0].temp < 799.0f, "rails warp: still %.2f K",
              (double)w.crafts[pk].parts[0].temp);
    CHECK(w.crafts[pk].parts[0].temp > 260.0f);
}

static int crew_total(const World *w) {
    int i, n = 0;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w->crafts[i].alive) n += w->crafts[i].crew;
    return n;
}

TEST(split_crew_moves_to_other_pod_when_seats_short) {
    static World w;
    Craft bp;
    int pod, d, ci;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    d = blueprint_attach(&bp, P_DECOUPLER_2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_POD1, d, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EARTH, 0.3, 40000.0, 0, 0.0, 300.0);
    w.crafts[ci].crew = 2;
    world_stage(&w);
    world_step(&w, TF_DT);
    CHECK(crew_total(&w) == 2);
    CHECK(w.crafts[ci].crew == 1);
    CHECK(tf_events(&w, EV_CREW_LOST, 0) == 0);
}

TEST(split_crew_with_no_seat_anywhere_is_reported) {
    static World w;
    Craft bp;
    int pod, d, ci, i;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    d = blueprint_attach(&bp, P_DECOUPLER_2, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_attach(&bp, P_TANK_2x2, d, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    tf_place(&w, ci, BODY_EARTH, 0.3, 40000.0, 0, 0.0, 300.0);
    w.crafts[ci].crew = 2;   // one seat only
    world_stage(&w);
    world_step(&w, TF_DT);
    CHECK(w.crafts[ci].crew == 1);
    CHECK(tf_events(&w, EV_CREW_LOST, 0) == 1);
    for (i = 0; i < w.nevents; i++)
        if (w.events[i].type == EV_CREW_LOST)
            CHECK(w.events[i].part == 1 && w.events[i].craft == ci);
}

TEST(world_cull_far_debris_only) {
    static World w;
    Craft bp, d;
    int act, near_, far_, farRails, farRocket, i;
    probe_bp(&bp);
    act = tf_spawn(&w, &bp);
    tf_place(&w, act, BODY_EARTH, 0.3, 40000.0, 0, 0.0, 300.0);
    d = w.crafts[act];
    d.kind = CRAFT_DEBRIS;
    near_ = world_add_craft(&w, &d);
    far_ = world_add_craft(&w, &d);
    farRails = world_add_craft(&w, &d);
    farRocket = world_add_craft(&w, &d);
    w.crafts[near_].pos.x += 10000.0;
    w.crafts[far_].pos.x += 40000.0;
    w.crafts[farRails].pos.x += 40000.0;
    w.crafts[farRails].onRails = 1;
    w.crafts[farRocket].pos.x += 40000.0;
    w.crafts[farRocket].kind = CRAFT_ROCKET;
    world_cull(&w);
    CHECK(w.crafts[act].alive && w.crafts[near_].alive);
    CHECK(!w.crafts[far_].alive);
    CHECK(w.crafts[farRails].alive);
    CHECK(w.crafts[farRocket].alive);
    for (i = 0; i < 1; i++) w.crafts[near_].nparts = 0;
    world_cull(&w);
    CHECK(!w.crafts[near_].alive);   // an empty craft is always dropped
    w.active = -1;
    w.crafts[farRails].onRails = 0;
    w.crafts[farRails].kind = CRAFT_DEBRIS;
    world_cull(&w);
    CHECK(w.crafts[farRails].alive);   // no active craft: nothing is "far" from it
}

TEST(world_event_text_for_warp_stop_and_crew_lost) {
    static World w;
    Craft bp;
    WorldEvent ev;
    char b[40];
    int ci, why[4], i;
    probe_bp(&bp);
    ci = tf_spawn(&w, &bp);
    memset(&ev, 0, sizeof ev);
    ev.craft = ci;
    ev.type = EV_WARP_STOP;
    ev.part = WARP_WHY_ENCOUNTER + BODY_MOON;
    CHECK(flight_event_text(&w, &ev, -1, b, sizeof b) && strcmp(b, "WARP STOPPED: ENTERING MOON") == 0);
    ev.part = WARP_WHY_ATMOSPHERE;
    CHECK(flight_event_text(&w, &ev, -1, b, sizeof b) && strcmp(b, "WARP STOPPED: ATMOSPHERE") == 0);
    w.crafts[ci].soi = BODY_EARTH;   // shown after the crossing: the craft is already in the parent's SOI
    ev.part = WARP_WHY_SOI_EXIT + BODY_MOON;
    CHECK(flight_event_text(&w, &ev, -1, b, sizeof b) && strcmp(b, "WARP STOPPED: LEAVING MOON SOI") == 0);
    why[0] = WARP_WHY_ORBIT; why[1] = WARP_WHY_ENCOUNTER + BODY_MOON;
    why[2] = WARP_WHY_SOI_EXIT + BODY_CALLISTO; why[3] = WARP_WHY_ATMOSPHERE;
    for (i = 0; i < 4; i++) {   // fits the 40-char toast buffer without being cut
        ev.part = why[i];
        CHECK(flight_event_text(&w, &ev, -1, b, sizeof b) && strlen(b) < sizeof b - 1);
    }
    ev.part = WARP_WHY_ORBIT;
    CHECK(flight_event_text(&w, &ev, -1, b, sizeof b) && strcmp(b, "WARP BLOCKED: NO STABLE ORBIT") == 0);
    ev.craft = ci + 1;
    CHECK(flight_event_text(&w, &ev, -1, b, sizeof b) == 0);
    ev.craft = ci;
    ev.type = EV_CREW_LOST;
    ev.part = 1;
    CHECK(flight_event_text(&w, &ev, -1, b, sizeof b) && strcmp(b, "1 CREW LOST") == 0);
}
