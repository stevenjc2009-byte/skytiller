// test_maplabel.c - ship names on the map never lie on each other or on a ship, also when
// ships are close together (game/mapview_label.h, MP-6); and which ships can be taken over
// from the map (sim/world_take.h, ASK-3).
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "sim/world_take.h"
#include "../source/game/mapview_label.h"

#define SW 320.0f
#define YMAX 208.0f
#define SHIPS 6

static float rnd(void) { return (float)(rand() % 10000) / 10000.0f; }

static int overlap(MvBox a, MvBox b) { return a.x0 < b.x1 && a.x1 > b.x0 && a.y0 < b.y1 && a.y1 > b.y0; }

// Ships within `spread` px of a place; names placed in turn. Returns the names shown.
static int scene(Vec2f at, float spread, int n) {
    MvBox ico[SHIPS], lab[SHIPS];
    Vec2f p[SHIPS];
    int i, j, shown = 0;
    for (i = 0; i < n; i++) {
        float h = i ? 5.0f : 8.0f;
        p[i] = v2f(clampf(at.x + (rnd() - 0.5f) * spread, 0.0f, SW), clampf(at.y + (rnd() - 0.5f) * spread, 0.0f, YMAX));
        ico[i] = (MvBox){ p[i].x - h, p[i].y - h, p[i].x + h, p[i].y + h };
    }
    for (i = 0; i < n; i++) {
        float w = 30.0f + 50.0f * rnd();
        Vec2f q;
        MvBox b;
        if (!mvl_place(lab, shown, ico, n, p[i], 17.0f, w, SW, YMAX, &q)) continue;
        b = (MvBox){ q.x, q.y, q.x + w, q.y + MVL_H };
        CHECK(b.x0 >= 2.0f && b.x1 <= SW - 2.0f + 0.01f && b.y0 >= 2.0f && b.y0 <= YMAX);
        for (j = 0; j < shown; j++) CHECK_MSG(!overlap(b, lab[j]), "name %d on name %d", i, j);
        for (j = 0; j < n; j++) CHECK_MSG(!overlap(b, ico[j]), "name %d on ship %d", i, j);
        lab[shown++] = b;
    }
    return shown;
}

TEST(maplabel_close_ships_all_named) {
    int seed, n, k;
    static const float spread[4] = { 0.0f, 12.0f, 40.0f, 120.0f };
    for (seed = 0; seed < 400; seed++)
        for (n = 2; n <= SHIPS; n++)
            for (k = 0; k < 4; k++) {
                srand((unsigned)(seed * 64 + n * 4 + k));
                CHECK_MSG(scene(v2f(rnd() * SW, rnd() * YMAX), spread[k], n) == n, "seed %d n %d spread %d: a name is missing", seed, n, k);
            }
}

TEST(maplabel_first_choice_is_above) {
    Vec2f q, e;
    MvBox on = { 0 };
    CHECK(mvl_place(&on, 0, &on, 0, v2f(160.0f, 100.0f), 17.0f, 60.0f, SW, YMAX, &q));
    CHECK(q.x == 130.0f && q.y == 83.0f);
    CHECK(!mvl_leader(q, 60.0f, v2f(160.0f, 100.0f), 17.0f, &e));
    on = (MvBox){ 130.0f, 83.0f, 190.0f, 91.0f };   // another name there: below
    CHECK(mvl_place(&on, 1, &on, 0, v2f(160.0f, 100.0f), 17.0f, 60.0f, SW, YMAX, &q));
    CHECK(q.x == 130.0f && q.y == 110.0f);
    on = (MvBox){ 0.0f, 0.0f, SW, 240.0f };
    CHECK(!mvl_place(&on, 1, &on, 0, v2f(160.0f, 100.0f), 17.0f, 60.0f, SW, YMAX, &q));
    CHECK(mvl_leader(v2f(130.0f, 40.0f), 60.0f, v2f(160.0f, 100.0f), 17.0f, &e));
    CHECK(e.x == 160.0f && e.y == 48.0f);
}

TEST(world_take_rules) {
    static World w;
    int i;
    memset(&w, 0, sizeof w);
    w.active = 0;
    for (i = 0; i < 6; i++) w.crafts[i].alive = 1;
    w.crafts[2].kind = CRAFT_DEBRIS;
    w.crafts[3].remote = 2;
    w.crafts[4].destroyedFlag = 1;
    w.crafts[5].kind = CRAFT_ASTRONAUT;
    CHECK(!world_can_take(&w, 0));   // flown now
    CHECK(world_can_take(&w, 1));
    CHECK(!world_can_take(&w, 2));
    CHECK(!world_can_take(&w, 3));
    CHECK(!world_can_take(&w, 4));
    CHECK(world_can_take(&w, 5));
    CHECK(!world_can_take(&w, 6));   // no craft there
    CHECK(!world_can_take(&w, -1) && !world_can_take(&w, WORLD_MAX_CRAFTS));
    w.crafts[0].destroyedFlag = 1;   // wrecked: the others still can
    CHECK(world_can_take(&w, 1));
    w.active = 1;
    CHECK(!world_can_take(&w, 1));
}
