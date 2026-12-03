// tutor_step.c - steps of the guided first flight (see tutor_step.h).
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "tutor_step.h"
#include "../sim/bodies.h"
#include "../sim/blueprint.h"
#include "../sim/orbit.h"
#include "../sim/resources.h"

#define CLIMB_ALT 800.0       // m straight up before the turn begins
#define BURN_LEAD 25.0        // s before the top: start the burn
#define WARP_LEAD 40.0        // s before the top: warp off (more at high warp, see below)
#define CHUTE_ALT 6000.0      // m over the ground and ...
#define CHUTE_V 290.0         // ... m/s: time for the parachute
#define ORBIT_S 7.0f
#define DONE_S 12.0f

int tutor_rocket(Craft *bp) {
    int pod, sh, d, t, e;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, P_POD1);
    if (pod < 0 || blueprint_attach(bp, P_CHUTE, pod, ATT_TOP, 0.0f, 0) < 0) return -1;
    if ((sh = blueprint_attach(bp, P_HEATSHIELD_2, pod, ATT_BOTTOM, 0.0f, 0)) < 0) return -1;
    if ((d = blueprint_attach(bp, P_DECOUPLER_2, sh, ATT_BOTTOM, 0.0f, 0)) < 0) return -1;
    if ((t = blueprint_attach(bp, P_TANK_2x4, d, ATT_BOTTOM, 0.0f, 0)) < 0) return -1;
    if ((e = blueprint_attach(bp, P_ENG_LUMEN, t, ATT_BOTTOM, 0.0f, 0)) < 0) return -1;
    if ((d = blueprint_attach(bp, P_DECOUPLER_2, e, ATT_BOTTOM, 0.0f, 0)) < 0) return -1;
    if ((t = blueprint_attach(bp, P_TANK_2x8, d, ATT_BOTTOM, 0.0f, 0)) < 0) return -1;
    if (blueprint_attach(bp, P_ENG_HERON, t, ATT_BOTTOM, 0.0f, 0) < 0) return -1;
    if (blueprint_attach(bp, P_FIN, t, ATT_SIDE_R, -3.0f, 1) < 0) return -1;
    blueprint_autostage(bp);
    strcpy(bp->name, TUTOR_NAME);
    return 0;
}

static const Craft *active(const World *w) {
    if (w->active < 0 || w->active >= WORLD_MAX_CRAFTS) return NULL;
    const Craft *c = &w->crafts[w->active];
    return c->alive && !c->destroyedFlag ? c : NULL;
}

void tutor_start(Tutor *t, const World *w) {
    const Craft *c = active(w);
    memset(t, 0, sizeof *t);
    t->on = c != NULL;
    t->uid = c ? c->uid : 0;
    t->lastTime = w->time;
}

typedef struct {
    int engines, lit, burning, next;   // engines on board, switched on, not flamed out, still to be staged
    int chutes, armed, open;           // packed or armed or open / armed / open
} Parts;

static void look(const Craft *c, Parts *n) {
    memset(n, 0, sizeof *n);
    for (int i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        if (p->state & PS_DESTROYED) continue;
        PartKind k = g_parts[p->def].kind;
        if (k == PK_ENGINE) {
            n->engines++;
            if (p->state & PS_ACTIVE) { n->lit++; if (!(p->state & PS_FLAMEOUT)) n->burning++; }
            else if (p->stage >= c->nextStage) n->next++;
        } else if (k == PK_CHUTE) {
            n->chutes++;
            if (p->state & PS_ACTIVE) n->open++;
            else if (p->state & PS_ARMED) n->armed++;
        }
    }
}

static void set(Tutor *t, TutorStep s, TutorArrow a) { t->step = s; t->arrow = a; }

static int mode_on(const Craft *c, int mode) { return c->sas && c->sasMode == mode; }

static void step_up(Tutor *t, const World *w, const Craft *c, const Parts *n, double alt, double vr, float dt) {
    const Body *b = &g_bodies[BODY_EARTH];
    double ap = c->orbit.ra - b->radius, pe = c->orbit.rp - b->radius, tta, warp;
    if (pe > (double)b->atmoHeight) {
        t->phase = TP_ORBIT;
        t->inOrbit = 1;
        t->t = 0.0f;
        return;
    }
    if (!c->rec.flying && !n->lit) {   // on the pad
        if (c->throttle < 0.9f) set(t, TS_THROTTLE, TA_SLIDER_UP);
        else set(t, TS_LAUNCH, TA_STAGE);
        return;
    }
    if (!n->burning && n->next) { set(t, TS_NEXT_STAGE, TA_STAGE); return; }
    if (!n->burning || (vr < -30.0 && alt < 15000.0)) {   // no fuel left, or it came down again
        t->dry = !n->burning;
        t->phase = TP_DOWN;
        return;
    }
    if (ap >= TUTOR_AP) t->coast = 1;
    if (ap < (double)b->atmoHeight + 4000.0) t->coast = t->burn = 0;   // the air took it: climb on
    if (!t->coast) {
        if (c->throttle < 0.9f) set(t, TS_THROTTLE_UP, TA_SLIDER_UP);
        else if (alt < CLIMB_ALT) set(t, TS_CLIMB, TA_NONE);
        else set(t, TS_TURN, t->tilt < t->want - 5.0 ? TA_PAD_RIGHT : t->tilt > t->want + 8.0 ? TA_PAD_LEFT : TA_NONE);
        return;
    }
    tta = vr > 0.0 ? orbit_time_to_apoapsis(&c->orbit, w->time) : 0.0;
    if (tta < 0.0) tta = 0.0;
    if (tta <= BURN_LEAD) t->burn = 1;
    warp = (double)world_warp_levels[w->warpIndex];
    if (!t->burn) {
        if (c->throttle > 0.0f) set(t, TS_CUT, TA_SLIDER_DOWN);
        else if (!mode_on(c, SAS_PROGRADE)) set(t, TS_PROGRADE, TA_PROGRADE);
        else if (w->warpIndex > 0 && tta < WARP_LEAD + 4.0 * warp) set(t, TS_WARP_DOWN, TA_WARP_DOWN);
        else if (warp < 4.0 && tta > 70.0) set(t, TS_WARP, TA_WARP_UP);
        else set(t, TS_COAST, TA_NONE);
        return;
    }
    if (w->warpIndex > 0 && c->throttle < 0.9f) set(t, TS_WARP_DOWN, TA_WARP_DOWN);
    else if (!mode_on(c, SAS_PROGRADE)) set(t, TS_PROGRADE, TA_PROGRADE);
    else if (c->throttle < 0.9f) set(t, TS_BURN_THR, TA_SLIDER_UP);
    else set(t, TS_BURN, TA_NONE);
    (void)dt;
}

static void step_orbit(Tutor *t, const Craft *c, const Parts *n, float dt) {
    const Body *b = &g_bodies[BODY_EARTH];
    double pe = c->orbit.rp - b->radius;
    if (pe < TUTOR_PE) {
        if (c->throttle > 0.0f && n->burning) set(t, TS_CUT, TA_SLIDER_DOWN);
        else { t->phase = TP_DOWN; set(t, TS_DROP, TA_STAGE); }
        return;
    }
    if (t->t < ORBIT_S) {
        if (c->throttle > 0.0f && n->burning) { set(t, TS_CUT, TA_SLIDER_DOWN); return; }
        t->t += dt;
        set(t, TS_ORBIT, TA_NONE);
        return;
    }
    if (!n->burning && n->next) set(t, TS_NEXT_STAGE, TA_STAGE);
    else if (!n->burning && pe > (double)b->atmoHeight) set(t, TS_STUCK, TA_NONE);
    else if (!n->burning) t->phase = TP_DOWN;
    else if (!mode_on(c, SAS_RETROGRADE)) set(t, TS_RETRO, TA_RETRO);
    else if (c->throttle < 0.3f) set(t, TS_DOWN_THR, TA_SLIDER_UP);
    else set(t, TS_DOWN, TA_NONE);
}

static void step_down(Tutor *t, const World *w, const Craft *c, const Parts *n, double alt, double speed, float dt) {
    if (!c->rec.flying && c->rec.flown) {
        t->phase = TP_END;
        t->t = 0.0f;
        return;
    }
    if (n->engines) {
        if (c->throttle > 0.0f && n->burning) set(t, TS_CUT, TA_SLIDER_DOWN);
        else set(t, TS_DROP, TA_STAGE);
    } else if (n->open) set(t, TS_FLOAT, TA_NONE);
    else if (n->armed) set(t, TS_CHUTE_WAIT, TA_NONE);
    else if (n->chutes && (double)c->altitude < CHUTE_ALT && speed < CHUTE_V) set(t, TS_CHUTE, TA_STAGE);
    else if (alt > 4000.0 && !mode_on(c, SAS_RETROGRADE)) set(t, TS_SHIELD, TA_RETRO);
    else if (alt > (double)g_bodies[BODY_EARTH].atmoHeight + 3000.0 && world_warp_levels[w->warpIndex] < 10.0f)
        set(t, TS_FALL_WARP, TA_WARP_UP);
    else set(t, TS_FALL, TA_NONE);
    (void)dt;
}

void tutor_update(Tutor *t, const World *w, float dt) {
    const Craft *c = active(w);
    Parts n;
    if (!t->on) return;
    if (w->time < t->lastTime) {   // QUICKLOAD to an earlier moment: start the steps again from the pad
        t->phase = TP_UP;
        t->coast = t->burn = t->inOrbit = t->dry = 0;
        t->t = 0.0f;
    }
    t->lastTime = w->time;
    if (c && c->uid != t->uid && c->kind == CRAFT_ROCKET && !c->rec.flown && c->grounded &&
        strcmp(c->name, TUTOR_NAME) == 0) tutor_start(t, w);   // REVERT: a new one is on the pad
    if (!c || c->uid != t->uid || strcmp(c->name, TUTOR_NAME) != 0) {
        int there = 0;
        for (int i = 0; i < WORLD_MAX_CRAFTS; i++)
            there |= w->crafts[i].alive && w->crafts[i].uid == t->uid && strcmp(w->crafts[i].name, TUTOR_NAME) == 0;
        set(t, c && there ? TS_OTHER : TS_HIDDEN, TA_NONE);
        return;
    }
    if (c->soi != BODY_EARTH) { set(t, TS_HIDDEN, TA_NONE); return; }
    if (!c->rec.flown && t->phase != TP_UP) tutor_start(t, w);   // QUICKLOAD to the pad
    look(c, &n);
    Vec2d r = v2d_sub(c->pos, body_pos(BODY_EARTH, w->time)), v = v2d_sub(c->vel, body_vel(BODY_EARTH, w->time));
    double rl = v2d_len(r), alt = rl - g_bodies[BODY_EARTH].radius, vr = rl > 0.0 ? v2d_dot(v, r) / rl : 0.0;
    double f = (alt - 500.0) / 36000.0;
    f = f < 0.0 ? 0.0 : f > 1.0 ? 1.0 : f;
    t->want = floor(1.45 * pow(f, 0.55) * 180.0 / SKY_PI / 5.0 + 0.5) * 5.0;   // whole steps of 5 degrees
    t->tilt = wrap_angle(atan2(r.y, r.x) - SKY_PI * 0.5 - c->rot) * 180.0 / SKY_PI;
    // A new phase is worked out at once (at most one more hop than there are phases).
    for (int hop = 0; hop < 4; hop++) {
        TutorPhase p = t->phase;
        if (p == TP_UP) step_up(t, w, c, &n, alt, vr, dt);
        else if (p == TP_ORBIT) step_orbit(t, c, &n, dt);
        else if (p == TP_DOWN) step_down(t, w, c, &n, alt, v2d_len(v), dt);
        else {
            set(t, TS_DONE, TA_NONE);
            t->t += dt;
            if (t->t > DONE_S) t->on = 0;
        }
        if (t->phase == p) break;
    }
}

typedef struct { const char *title, *line[TUTOR_LINES]; } Text;
static const Text k_text[TS_COUNT] = {
    [TS_OTHER]       = { "TUTORIAL",      { "GO BACK TO YOUR", "ROCKET TO GO ON." } },
    [TS_THROTTLE]    = { "1 THROTTLE",    { "YOUR ROCKET IS ON", "THE PAD. PUSH THE", "SLIDER ALL THE WAY", "UP, OR HOLD X." } },
    [TS_LAUNCH]      = { "2 LAUNCH",      { "PRESS STAGE (OR A)", "TO START THE", "ENGINE." } },
    [TS_CLIMB]       = { "3 CLIMB",       { "GO STRAIGHT UP.", "DO NOT TURN YET." } },
    [TS_TURN]        = { "4 TURN",        { NULL } },
    [TS_THROTTLE_UP] = { "FULL THROTTLE", { "YOU NEED ALL THE", "POWER NOW: SLIDER", "UP, OR HOLD X." } },
    [TS_NEXT_STAGE]  = { "NEXT STAGE",    { "ENGINE IS EMPTY.", "PRESS STAGE (OR A)", "TO DROP IT AND", "START THE NEXT." } },
    [TS_CUT]         = { "ENGINE OFF",    { "THAT IS ENOUGH.", "SLIDER DOWN, OR", "HOLD Y AND TAP B." } },
    [TS_PROGRADE]    = { "POINT FORWARD", { "PRESS PRO. THE NOSE", "THEN POINTS WHERE", "YOU ARE GOING." } },
    [TS_WARP]        = { "5 TO THE TOP",  { "COAST UP TO THE TOP", "OF YOUR PATH. PRESS", "WARP TO SAVE TIME." } },
    [TS_COAST]       = { "5 TO THE TOP",  { "COAST UP TO THE TOP", "OF YOUR PATH." } },
    [TS_WARP_DOWN]   = { "WARP OFF",      { "NEARLY AT THE TOP.", "SLOW TIME DOWN", "TO 1X." } },
    [TS_BURN_THR]    = { "6 ORBIT",       { "AT THE TOP NOW:", "FULL THROTTLE TO", "GO AROUND EARTH." } },
    [TS_BURN]        = { "6 ORBIT",       { NULL } },
    [TS_ORBIT]       = { "IN ORBIT!",     { "WELL DONE. YOU GO", "AROUND EARTH NOW.", "NEXT: COME HOME." } },
    [TS_RETRO]       = { "7 COME HOME",   { "PRESS RETRO TO", "POINT BACKWARD." } },
    [TS_DOWN_THR]    = { "7 COME HOME",   { "WAIT UNTIL IT HAS", "TURNED ROUND, THEN", "THROTTLE UP." } },
    [TS_DOWN]        = { "7 COME HOME",   { NULL } },
    [TS_DROP]        = { "8 CAPSULE",     { "PRESS STAGE (OR A)", "UNTIL ONLY THE", "CAPSULE IS LEFT." } },
    [TS_SHIELD]      = { "HEAT SHIELD",   { "PRESS RETRO SO THE", "SHIELD GOES FIRST", "INTO THE AIR." } },
    [TS_FALL_WARP]   = { "BACK TO EARTH", { "PRESS WARP TWICE OR", "MORE. IT STOPS BY", "ITSELF AT THE AIR." } },
    [TS_FALL]        = { "BACK TO EARTH", { "LET IT FALL. AIR", "SLOWS YOU DOWN." } },
    [TS_CHUTE]       = { "9 PARACHUTE",   { "PRESS STAGE (OR A)", "TO OPEN IT." } },
    [TS_CHUTE_WAIT]  = { "9 PARACHUTE",   { "IT OPENS BY ITSELF", "WHEN YOU ARE SLOW", "ENOUGH." } },
    [TS_FLOAT]       = { "10 LAND",       { "FLOAT DOWN TO THE", "GROUND OR THE SEA." } },
    [TS_DONE]        = { "YOU DID IT!",   { NULL } },
    [TS_STUCK]       = { "NO FUEL LEFT",  { "YOU CANNOT COME", "DOWN. PRESS START", "AND REVERT TO TRY", "AGAIN." } },
};

int tutor_text(const Tutor *t, const char **title, char line[TUTOR_LINES][TUTOR_LINE_LEN]) {
    int n = 0;
    if (!t->on || t->step <= TS_HIDDEN || t->step >= TS_COUNT) return 0;
    *title = k_text[t->step].title;
    for (int i = 0; i < TUTOR_LINES && k_text[t->step].line[i]; i++)
        snprintf(line[n++], TUTOR_LINE_LEN, "%s", k_text[t->step].line[i]);
    if (t->step == TS_TURN) {
        snprintf(line[n++], TUTOR_LINE_LEN, "%s", t->arrow == TA_PAD_RIGHT ? "TURN TO THE RIGHT" :
                 t->arrow == TA_PAD_LEFT ? "TURN TO THE LEFT" : "GOOD. KEEP IT SO.");
        snprintf(line[n++], TUTOR_LINE_LEN, "TILT %d  WANT %d", (int)floor(t->tilt + 0.5), (int)t->want);
        snprintf(line[n++], TUTOR_LINE_LEN, "TOP OF YOUR PATH");
        snprintf(line[n++], TUTOR_LINE_LEN, "MUST REACH 50 KM.");
    } else if (t->step == TS_BURN) {
        snprintf(line[n++], TUTOR_LINE_LEN, "KEEP BURNING UNTIL");
        snprintf(line[n++], TUTOR_LINE_LEN, "PE IS OVER 30 KM.");
    } else if (t->step == TS_DOWN) {
        snprintf(line[n++], TUTOR_LINE_LEN, "BURN UNTIL PE IS");
        snprintf(line[n++], TUTOR_LINE_LEN, "UNDER 12 KM.");
    } else if (t->step == TS_DONE) {
        snprintf(line[n++], TUTOR_LINE_LEN, "%s", t->inOrbit ? "LAUNCH, ORBIT AND" : "DOWN SAFELY. REVERT");
        snprintf(line[n++], TUTOR_LINE_LEN, "%s", t->inOrbit ? "LANDING DONE." : "TO TRY FOR ORBIT.");
        snprintf(line[n++], TUTOR_LINE_LEN, "HAVE FUN!");
    }
    return n;
}
