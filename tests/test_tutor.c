// test_tutor.c - the guided first flight (GAME-1): a bot that does only what the tutorial says
// flies the starter rocket from the pad to orbit and back to the ground; steps in odd cases.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/goals.h"
#include "sim/resources.h"
#include "sim/staging.h"
#include "../source/game/tutor_step.c"

static World w;
static Tutor tu;

static int pad(void) {
    Craft bp;
    int ci;
    if (tutor_rocket(&bp) != 0) return -1;
    ci = tf_spawn(&w, &bp);
    tf_run(&w, 1.0);
    tutor_start(&tu, &w);
    tutor_update(&tu, &w, (float)TF_DT);
    return ci;
}

// Does what the arrow says `delay` s after it came up, and no more. A button once per 0.8 s.
typedef struct { TutorArrow seen; double since, press; float turn; } Bot;
static void bot_step(Bot *b, double delay) {
    Craft *c = &w.crafts[w.active];
    c->rotInput = 0.0f;
    if (tu.arrow != b->seen) { b->seen = tu.arrow; b->since = 0.0; }
    b->since += TF_DT;
    b->press += TF_DT;
    if (b->since < delay) return;
    switch (tu.arrow) {
    case TA_SLIDER_UP: c->throttle = fminf(1.0f, c->throttle + (float)TF_DT); break;
    case TA_SLIDER_DOWN: c->throttle = 0.0f; break;
    case TA_PAD_RIGHT: c->rotInput = -b->turn; break;
    case TA_PAD_LEFT: c->rotInput = b->turn; break;
    default: break;
    }
    if (b->press < 0.8) return;
    b->press = 0.0;
    switch (tu.arrow) {
    case TA_STAGE: world_stage(&w); break;
    case TA_PROGRADE: c->sas = 1; c->sasMode = SAS_PROGRADE; break;
    case TA_RETRO: c->sas = 1; c->sasMode = SAS_RETROGRADE; break;
    case TA_WARP_UP: w.warpIndex = world_clamp_warp(&w, w.warpIndex + 1); break;
    case TA_WARP_DOWN: if (w.warpIndex > 0) w.warpIndex--; break;
    default: b->press = 1.0; break;
    }
}

// Whole flight. Returns seconds of play (steps), 0 when it did not end. seen = steps shown.
static double fly(double delay, float turn, unsigned *seen, double *peMax) {
    Bot b = { TA_NONE, 0.0, 1.0, turn };
    double t;
    *seen = 0;
    *peMax = -1e9;
    for (t = 0.0; t < 2400.0 && tu.on; t += TF_DT) {
        tutor_update(&tu, &w, (float)TF_DT);
        *seen |= 1u << tu.step;
        if (w.active < 0 || !w.crafts[w.active].alive) return 0.0;
        if (w.crafts[w.active].rec.flown && w.crafts[w.active].orbit.rp - g_bodies[BODY_EARTH].radius > *peMax)
            *peMax = w.crafts[w.active].orbit.rp - g_bodies[BODY_EARTH].radius;
        bot_step(&b, delay);
        world_step(&w, TF_DT);
        w.nevents = 0;
    }
    return tu.on ? 0.0 : t;
}

TEST(tutor_following_it_reaches_orbit_and_lands) {
    static const struct { double delay; float turn; } k[] = { { 0.2, 0.3f }, { 0.5, 0.3f }, { 1.0, 0.2f }, { 0.3, 1.0f }, { 1.5, 0.5f } };
    unsigned i;
    for (i = 0; i < sizeof k / sizeof k[0]; i++) {
        unsigned seen;
        double pe, t;
        int ci = pad(), uid = w.crafts[ci].uid;
        t = fly(k[i].delay, k[i].turn, &seen, &pe);
        printf("  delay %.1f turn %.1f: %.0f s of play, best PE %.1f km, steps %08x, last %d\n", k[i].delay,
               (double)k[i].turn, t, pe / 1000.0, seen, (int)tu.step);
        CHECK(t > 0.0 && t < 1500.0);
        CHECK(goals_done(&w, BODY_EARTH, GOAL_ORBIT) && tu.inOrbit && pe > (double)g_bodies[BODY_EARTH].atmoHeight);
        CHECK(w.active >= 0 && w.crafts[w.active].alive && w.crafts[w.active].uid == uid && w.crafts[w.active].crew > 0);
        CHECK(w.active >= 0 && !w.crafts[w.active].rec.flying && w.crafts[w.active].rec.flown);
        CHECK((seen & (1u << TS_THROTTLE)) && (seen & (1u << TS_LAUNCH)) && (seen & (1u << TS_TURN)) && (seen & (1u << TS_BURN)));
        CHECK((seen & (1u << TS_ORBIT)) && (seen & (1u << TS_DOWN)) && (seen & (1u << TS_DROP)) && (seen & (1u << TS_CHUTE)) && (seen & (1u << TS_DONE)));
        CHECK(!(seen & ((1u << TS_STUCK) | (1u << TS_OTHER) | (1u << TS_HIDDEN))));
    }
}

TEST(tutor_pad_steps) {
    int ci = pad();
    Craft *c = &w.crafts[ci];
    CHECK(tu.on && tu.step == TS_THROTTLE && tu.arrow == TA_SLIDER_UP);
    c->throttle = 1.0f;
    tutor_update(&tu, &w, 0.016f);
    CHECK(tu.step == TS_LAUNCH && tu.arrow == TA_STAGE);
    c->throttle = 0.5f;                              // changed his mind
    tutor_update(&tu, &w, 0.016f);
    CHECK(tu.step == TS_THROTTLE);
    c->throttle = 0.0f;                              // staged first: the slider is what is missing
    world_stage(&w);
    tf_run(&w, 0.5);
    tutor_update(&tu, &w, 0.016f);
    CHECK(tu.step == TS_THROTTLE_UP && tu.arrow == TA_SLIDER_UP);
    c->throttle = 1.0f;
    tf_run(&w, 3.0);
    tutor_update(&tu, &w, 0.016f);
    CHECK(tu.step == TS_CLIMB && tu.arrow == TA_NONE);
    c->throttle = 0.2f;
    tutor_update(&tu, &w, 0.016f);
    CHECK(tu.step == TS_THROTTLE_UP);
}

TEST(tutor_turn_arrow_side) {
    int ci = pad();
    Craft *c = &w.crafts[ci];
    c->throttle = 1.0f;
    world_stage(&w);
    tf_run(&w, 2.0);
    tf_place(&w, ci, BODY_EARTH, 1.5, 12000.0, 0, 300.0, 0.0);
    c->rec.flying = 1;
    tf_run(&w, 0.1);
    tutor_update(&tu, &w, 0.016f);
    CHECK(tu.step == TS_TURN && tu.arrow == TA_PAD_RIGHT && fabs(tu.tilt) < 2.0 && tu.want > 20.0);
    c->rot -= 85.0 * SKY_PI / 180.0;                 // nose far over to the right: back left
    tutor_update(&tu, &w, 0.016f);
    CHECK(tu.arrow == TA_PAD_LEFT && tu.tilt > 80.0);
    c->rot += (85.0 - tu.want) * SKY_PI / 180.0;
    tutor_update(&tu, &w, 0.016f);
    CHECK(tu.step == TS_TURN && tu.arrow == TA_NONE);
}

TEST(tutor_not_started_says_nothing) {
    const char *title;
    char line[TUTOR_LINES][TUTOR_LINE_LEN];
    pad();
    memset(&tu, 0, sizeof tu);
    tutor_update(&tu, &w, 0.016f);
    CHECK(!tu.on && tutor_text(&tu, &title, line) == 0 && tu.arrow == TA_NONE);
}

TEST(tutor_other_ship_lost_ship_and_revert) {
    int ci = pad(), k, uid = w.crafts[ci].uid;
    Craft bp, c;
    blueprint_clear(&bp);
    blueprint_place_root(&bp, P_POD1);
    blueprint_spawn(&bp, &c, 0.0, w.nextUid++, 0);
    k = world_add_craft(&w, &c);
    w.active = k;
    tutor_update(&tu, &w, 0.016f);
    CHECK(tu.on && tu.step == TS_OTHER && tu.arrow == TA_NONE);
    strcpy(w.crafts[k].name, TUTOR_NAME);            // a second one that has flown is not this one
    w.crafts[k].rec.flown = 1;
    tutor_update(&tu, &w, 0.016f);
    CHECK(tu.on && tu.step == TS_OTHER && tu.uid == uid);
    strcpy(w.crafts[k].name, "OTHER");
    w.active = ci;
    tutor_update(&tu, &w, 0.016f);
    CHECK(tu.step == TS_THROTTLE);
    w.crafts[ci].rec.flown = 1;
    tu.phase = TP_DOWN;
    w.crafts[ci].alive = 0;                          // crashed
    w.active = -1;
    tutor_update(&tu, &w, 0.016f);
    CHECK(tu.on && tu.step == TS_HIDDEN);
    w.active = k;
    tutor_update(&tu, &w, 0.016f);
    CHECK(tu.step == TS_HIDDEN);
    tutor_rocket(&bp);                               // REVERT: a new one, with another uid
    tf_spawn(&w, &bp);
    w.crafts[w.active].uid = uid + 50;
    tf_run(&w, 1.0);
    tutor_update(&tu, &w, 0.016f);
    CHECK(tu.on && tu.uid == uid + 50 && tu.phase == TP_UP && tu.step == TS_THROTTLE);
}

TEST(tutor_out_of_fuel_on_the_way_up_goes_home) {
    int ci = pad(), i;
    Craft *c = &w.crafts[ci];
    unsigned seen;
    double pe;
    for (i = 0; i < c->nparts; i++)                  // a sip in the first stage, nothing in the second
        if (g_parts[c->parts[i].def].kind == PK_TANK) c->parts[i].fuel = c->parts[i].def == P_TANK_2x8 ? 3000.0f : 0.0f;
    CHECK(fly(0.3, 0.3f, &seen, &pe) > 0.0);
    CHECK(tu.dry && !tu.inOrbit && (seen & (1u << TS_DROP)) && (seen & (1u << TS_DONE)) && w.crafts[w.active].crew > 0);
}

// Every line fits its panel (the builder of the line would cut it off).
TEST(tutor_texts_fit) {
    int s, i;
    for (s = TS_OTHER; s < TS_COUNT; s++) {
        const char *title;
        char line[TUTOR_LINES][TUTOR_LINE_LEN];
        Tutor x;
        memset(&x, 0, sizeof x);
        x.on = 1;
        x.step = (TutorStep)s;
        x.tilt = -180.0;
        x.want = 85.0;
        CHECK_MSG(tutor_text(&x, &title, line) > 0, "step %d has no text", s);
        CHECK(strlen(title) < TUTOR_LINE_LEN);
        for (i = 0; i < TUTOR_LINES && k_text[s].line[i]; i++)
            CHECK_MSG(strlen(k_text[s].line[i]) < TUTOR_LINE_LEN, "'%s'", k_text[s].line[i]);
        if (i > 1)   // no single word left alone on the last line
            CHECK_MSG(strchr(k_text[s].line[i - 1], ' ') != NULL, "step %d ends '%s'", s, k_text[s].line[i - 1]);
    }
}

// M4: a quickload to an earlier moment while the steps were at a late phase starts them again.
TEST(tutor_quickload_resets_phase) {
    int ci = pad();
    Craft *c = &w.crafts[ci];
    c->throttle = 1.0f;
    world_stage(&w);
    tf_run(&w, 3.0);
    tutor_update(&tu, &w, 0.016f);
    CHECK(tu.phase == TP_UP);
    tu.phase = TP_DOWN;                  // as if the flight had got as far as the way home
    tu.inOrbit = 1;
    tu.t = 5.0f;
    tutor_update(&tu, &w, 0.016f);
    CHECK(tu.phase == TP_DOWN || tu.phase == TP_END);   // time moved on: no reset
    w.time -= 20.0;                      // quickload
    tutor_update(&tu, &w, 0.016f);
    CHECK(tu.phase == TP_UP && tu.inOrbit == 0 && tu.t == 0.0f);
    CHECK(tu.step != TS_DROP);
}
