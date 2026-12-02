// test_autopilot.c - "FLY HERE AUTOMATICALLY": whole flights in the real sim (world_step,
// real physics, rails warp) driven only through ap_update / ap_apply.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "sim/autopilot.h"
#include "sim/transfer.h"

void nav_test_rocket(Craft *bp, int full);              // test_transfer.c
int nav_test_orbit(World *w, int body, double alt, double ang);

// Frame timer: the performance counter on Windows hosts (clock() ticks in whole ms there).
#ifdef _WIN32
__declspec(dllimport) int __stdcall QueryPerformanceCounter(long long *c);
__declspec(dllimport) int __stdcall QueryPerformanceFrequency(long long *f);
static double nav_ms(void) {
    long long c, f;
    QueryPerformanceCounter(&c);
    QueryPerformanceFrequency(&f);
    return 1000.0 * (double)c / (double)f;
}
#else
static double nav_ms(void) { return 1000.0 * (double)clock() / CLOCKS_PER_SEC; }
#endif

typedef struct {
    int frames, destroyed, negFuel;
    double simT, ms, worstMs, apMs;   // apMs: total time inside ap_update
    int worstPhase, nSlow;            // phase of the worst frame; frames over 0.2 ms
    ApControl k;
} NavFly;

static const char *k_phase[] = { "IDLE", "ASCENT", "PLAN", "WAIT", "BURN", "COAST", "MCC_SOLVE",
                                 "MCC_BURN", "CAPTURE", "DONE", "ABORT" };

static void nav_fly(World *w, Autopilot *ap, int target, double maxSim, NavFly *r) {
    double t0 = w->time;
    int lastPhase = -1, i;
    clock_t c0 = clock();
    memset(r, 0, sizeof *r);
    ap_start(ap, w, target);
    while (r->frames < 600000 && w->time - t0 < maxSim) {
        double f0 = nav_ms(), fm;
        const Craft *c;
        ap_update(ap, w, TF_DT, &r->k);
        fm = nav_ms() - f0;
        r->apMs += fm;
        if (fm > 0.2) r->nSlow++;
        if (fm > r->worstMs) { r->worstMs = fm; r->worstPhase = (int)ap->phase; }
        if ((int)ap->phase != lastPhase) {
            lastPhase = (int)ap->phase;
            printf("    t+%9.0f s  %-9s %s\n", w->time - t0, k_phase[lastPhase], r->k.status);
        }
        ap_apply(w, &r->k);
        world_step(w, TF_DT);
        for (i = 0; i < w->nevents; i++)
            if ((w->events[i].type == EV_EXPLODE || w->events[i].type == EV_BURNUP) &&
                w->events[i].craft == w->active)
                r->destroyed++;
        w->nevents = 0;
        c = &w->crafts[w->active];
        for (i = 0; i < c->nparts; i++)
            if (c->parts[i].fuel < 0.0f) r->negFuel++;
        r->frames++;
        if (r->k.done || r->k.failed) break;
    }
    r->simT = w->time - t0;
    r->ms = 1000.0 * (double)(clock() - c0) / CLOCKS_PER_SEC;
}

// The end state every flight must reach: in orbit around target, above air and hills.
static void nav_check(World *w, const Autopilot *ap, const NavFly *r, int target, const char *name) {
    const Craft *c = &w->crafts[w->active];
    Orbit o;
    double safe = transfer_safe_radius(target), R = g_bodies[target].radius;
    int ok = orbit_from_state(&o, c->soi, g_bodies[c->soi].gm, tf_rel_pos(w, w->active),
                              tf_rel_vel(w, w->active), w->time) == 0;
    printf("  [%s] %s: dv planned %.0f, used %.0f m/s (%d corrections), %.1f d sim, %d frames, "
           "%.0f ms host; ap_update avg %.4f ms, worst %.3f ms\n", name, r->k.status, ap->dvPlanned,
           ap->dvUsed, ap->nMcc, r->simT / 86400.0, r->frames, r->ms,
           r->frames ? r->apMs / r->frames : 0.0, r->worstMs);
    printf("  [%s] worst frame in phase %s; %d frames over 0.2 ms\n", name, k_phase[r->worstPhase],
           r->nSlow);
    if (ok)
        printf("  [%s] final orbit around %s: pe %.0f m, ap %.0f m, e %.4f (safe alt %.0f m)\n", name,
               g_bodies[c->soi].name, o.rp - g_bodies[c->soi].radius,
               o.e < 1.0 ? o.ra - g_bodies[c->soi].radius : -1.0, o.e, safe - R);
    CHECK_MSG(r->k.done && !r->k.failed, "%s: autopilot did not finish: '%s'", name, r->k.status);
    CHECK_MSG(c->alive && c->soi == target, "%s: ended around body %d", name, c->soi);
    CHECK_MSG(ok && o.e < 1.0, "%s: not in a closed orbit", name);
    CHECK_MSG(ok && o.rp > safe, "%s: periapsis %.0f m below safe %.0f m", name, o.rp - R, safe - R);
    {   // low: apoapsis within the goal periapsis + 2x its margin over the safe height
        double goal = transfer_rp_goal(target), lim = goal + 2.0 * (goal - safe);
        CHECK_MSG(ok && o.e < 1.0 && o.ra <= lim, "%s: apoapsis %.0f m above the low-orbit limit %.0f m",
                  name, o.ra - R, lim - R);
    }
    CHECK_MSG(ap->dvUsed <= 1.25 * ap->dvPlanned, "%s: used %.0f m/s, over 1.25x the %.0f planned",
              name, ap->dvUsed, ap->dvPlanned);
    CHECK_MSG(r->negFuel == 0, "%s: negative fuel seen %d times", name, r->negFuel);
    CHECK_MSG(r->destroyed == 0, "%s: %d parts destroyed", name, r->destroyed);
    CHECK_MSG(tf_find(c, P_POD1) >= 0, "%s: pod lost", name);
}

TEST(autopilot_leo_to_moon) {
    static World w;
    static Autopilot ap;
    NavFly r;
    nav_test_orbit(&w, BODY_EARTH, 46000.0, 0.3);
    nav_fly(&w, &ap, BODY_MOON, 3.0e6, &r);
    nav_check(&w, &ap, &r, BODY_MOON, "leo->moon");
}

TEST(autopilot_leo_to_mars) {
    static World w;
    static Autopilot ap;
    NavFly r;
    nav_test_orbit(&w, BODY_EARTH, 46000.0, 1.0);
    nav_fly(&w, &ap, BODY_MARS, 3.0e7, &r);
    nav_check(&w, &ap, &r, BODY_MARS, "leo->mars");
}

TEST(autopilot_moon_to_earth) {
    static World w;
    static Autopilot ap;
    NavFly r;
    nav_test_orbit(&w, BODY_MOON, 8000.0, 2.0);
    nav_fly(&w, &ap, BODY_EARTH, 3.0e6, &r);
    nav_check(&w, &ap, &r, BODY_EARTH, "moon->earth");
}

TEST(autopilot_pad_to_moon) {
    static World w;
    static Autopilot ap;
    static Craft bp;
    NavFly r;
    nav_test_rocket(&bp, 1);
    tf_spawn(&w, &bp);
    nav_fly(&w, &ap, BODY_MOON, 3.0e6, &r);
    nav_check(&w, &ap, &r, BODY_MOON, "pad->moon");
}

TEST(autopilot_refuses) {
    static World w;
    static Autopilot ap;
    ApControl k;
    nav_test_orbit(&w, BODY_EARTH, 46000.0, 0.0);
    CHECK(!ap_start(&ap, &w, BODY_SUN));
    ap_update(&ap, &w, TF_DT, &k);
    printf("  [refuse] %s\n", k.status);
    CHECK(k.failed && !ap_running(&ap) && k.throttle == 0.0f);
    CHECK(ap_start(&ap, &w, BODY_EARTH));   // already there: done at once
    ap_update(&ap, &w, TF_DT, &k);
    ap_update(&ap, &w, TF_DT, &k);
    ap_update(&ap, &w, TF_DT, &k);
    CHECK(k.done);
}

// A craft whose batteries are flat cannot turn (no wheels, no SAS, no RCS on): the autopilot
// must say so and stop, not sit in a burn phase forever waiting to point (emulator run
// 2026-12-01: two-stage craft, POWER 0, 'CAPTURE BURN' at throttle 0 until it left the Moon).
TEST(autopilot_no_power) {
    static World w;
    static Autopilot ap;
    ApControl k;
    int ci = nav_test_orbit(&w, BODY_EARTH, 46000.0, 0.0), i;
    Craft *c = &w.crafts[ci];
    CHECK(ap_start(&ap, &w, BODY_MOON));
    ap_update(&ap, &w, TF_DT, &k);
    CHECK(ap_running(&ap));   // powered: flies
    for (i = 0; i < c->nparts; i++)
        if (part_content(c->parts[i].def) == PC_EC) c->parts[i].fuel = 0.0f;
    c->resCarry[PC_EC] = 0.0;
    ap_update(&ap, &w, TF_DT, &k);
    printf("  [no power] %s\n", k.status);
    CHECK(k.failed && !ap_running(&ap) && k.throttle == 0.0f);
    CHECK(strstr(ap.why, "POWER") != NULL);
}

// A small course correction must show its real size: 0.03 m/s printed as "0.0 M/S" for the
// whole 90 s turn in the Mars emulator run (2026-12-02), reading as a stuck autopilot.
TEST(autopilot_small_mcc_status) {
    static World w;
    static Autopilot ap;
    ApControl k;
    nav_test_orbit(&w, BODY_EARTH, 46000.0, 0.0);
    CHECK(ap_start(&ap, &w, BODY_MOON));
    ap_update(&ap, &w, TF_DT, &k);
    ap.phase = AP_MCC_BURN;
    ap.dvWant = v2d(0.03, 0.0);
    ap.dvDone = v2d(0.0, 0.0);
    ap.tm = w.time + 1000.0;
    ap_update(&ap, &w, TF_DT, &k);
    printf("  [small mcc] %s\n", k.status);
    CHECK_MSG(strstr(k.status, "0.03 M/S") != NULL, "status '%s'", k.status);
}
