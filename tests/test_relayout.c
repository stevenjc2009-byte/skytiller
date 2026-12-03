// test_relayout.c - craft_relayout re-stacks a loaded craft after part sizes changed (2026-12-02).
#include <math.h>
#include <stdio.h>
#include "t.h"
#include "test_flight_util.h"

static float lowest(const Craft *c) {
    float lo = 1e30f, cx, cy, w, h;
    int i;
    for (i = 0; i < c->nparts; i++) {
        part_rect(&c->parts[i], &cx, &cy, &w, &h);
        if (cy - h * 0.5f < lo) lo = cy - h * 0.5f;
    }
    return lo;
}

// A craft already on its nodes is left exactly as it is.
TEST(relayout_noop_when_sizes_match) {
    Craft bp, c, before;
    int i, same = 1;
    tf_ref2(&bp);
    blueprint_spawn(&bp, &c, 0.0, 1, 0);
    c.alive = 1;
    before = c;
    CHECK(craft_relayout(&c) == 0);
    for (i = 0; i < c.nparts; i++)
        if (c.parts[i].x != before.parts[i].x || c.parts[i].y != before.parts[i].y) same = 0;
    CHECK(same);
    CHECK(c.pos.x == before.pos.x && c.pos.y == before.pos.y);
}

// An old save laid out for a shorter bottom engine: the engine overlaps the tank. Relayout puts it
// back on the tank's bottom node, keeps the lowest point in place, and moves a parked anchor along.
TEST(relayout_restacks_old_engine_and_keeps_bottom) {
    Craft bp, c;
    int heron, tank;
    float lo0, want;
    double px0, py0;
    tf_ref2(&bp);
    blueprint_spawn(&bp, &c, 0.0, 1, 0);
    c.alive = 1;
    heron = tf_find(&c, P_ENG_HERON);
    tank = tf_find(&c, P_TANK_2x8);
    CHECK(heron >= 0 && tank >= 0);
    c.parts[heron].y += 1.0f;   // as if the engine were 2 m shorter (centre 1 m higher)
    craft_recompute(&c);
    c.parked = 1;
    c.parkRel = v2d(100.0, 200.0);
    px0 = c.pos.x; py0 = c.pos.y;
    lo0 = lowest(&c);
    CHECK(craft_relayout(&c) == 1);
    want = c.parts[tank].y - (g_parts[P_TANK_2x8].h + g_parts[P_ENG_HERON].h) * 0.5f;
    CHECK_NEAR(c.parts[heron].y, want, 1e-4);
    CHECK_NEAR(lowest(&c), lo0, 1e-4);
    // the parked anchor moved by exactly what the craft's position moved
    CHECK_NEAR(c.parkRel.x - 100.0, c.pos.x - px0, 1e-6);
    CHECK_NEAR(c.parkRel.y - 200.0, c.pos.y - py0, 1e-6);
    CHECK(craft_relayout(&c) == 0);   // settled: a second pass changes nothing
}
