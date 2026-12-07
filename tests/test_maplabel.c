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

// ---- mvl_layout: priority (own ship > other players > debris) and no two names on each other.
static int prio_of(int i, int n) { return i % 3 == 0 ? MVL_PRIO_OWN : i < n / 2 ? MVL_PRIO_PLAYER : MVL_PRIO_DEBRIS; }

static int layout_scene(MvLabelReq *r, int n, Vec2f at, float spread, MvBox *ico) {
    int i;
    for (i = 0; i < n; i++) {
        float h = 5.0f;
        r[i].p = v2f(clampf(at.x + (rnd() - 0.5f) * spread, 0.0f, SW), clampf(at.y + (rnd() - 0.5f) * spread, 0.0f, YMAX));
        r[i].up = 17.0f;
        r[i].w = 30.0f + 50.0f * rnd();
        r[i].prio = prio_of(i, n);
        ico[i] = (MvBox){ r[i].p.x - h, r[i].p.y - h, r[i].p.x + h, r[i].p.y + h };
    }
    return n;
}

TEST(maplabel_layout_no_two_names_overlap) {
    int seed, n, k, i, j;
    static const float spread[4] = { 0.0f, 12.0f, 40.0f, 120.0f };
    for (seed = 0; seed < 300; seed++)
        for (n = 2; n <= MVL_REQ_MAX; n += 3)
            for (k = 0; k < 4; k++) {
                MvLabelReq r[MVL_REQ_MAX];
                MvBox ico[MVL_REQ_MAX], blocked = { 0.0f, 0.0f, 120.0f, 16.0f }, box[MVL_REQ_MAX];
                int placed = 0;
                srand((unsigned)(seed * 97 + n * 4 + k));
                layout_scene(r, n, v2f(rnd() * SW, rnd() * YMAX), spread[k], ico);
                mvl_layout(r, n, &blocked, 1, ico, n, SW, YMAX);
                placed = 0;
                for (i = 0; i < n; i++) {
                    if (!r[i].placed) continue;
                    box[i] = (MvBox){ r[i].at.x, r[i].at.y, r[i].at.x + r[i].w, r[i].at.y + MVL_H };
                    placed++;
                    CHECK(box[i].x0 >= 2.0f && box[i].x1 <= SW - 2.0f + 0.01f && box[i].y0 >= 2.0f && box[i].y0 <= YMAX);
                    CHECK_MSG(!overlap(box[i], blocked), "seed %d n %d k %d: name %d on the blocked area", seed, n, k, i);
                    for (j = 0; j < n; j++) CHECK_MSG(!overlap(box[i], ico[j]), "seed %d n %d k %d: name %d on ship %d", seed, n, k, i, j);
                    for (j = 0; j < i; j++)
                        if (r[j].placed) CHECK_MSG(!overlap(box[i], box[j]), "seed %d n %d k %d: name %d on name %d", seed, n, k, i, j);
                }
                CHECK(placed >= 1);
            }
}

// A name of lower priority never takes the place of a higher one: the top class lands exactly where it
// would with the others left out; and a placed name of lower priority implies nothing was lost above it
// that it could have blocked (the top class is placed identically with and without the rest).
TEST(maplabel_layout_priority_wins) {
    int seed, n, k, i, j;
    static const float spread[3] = { 0.0f, 12.0f, 40.0f };
    for (seed = 0; seed < 300; seed++)
        for (n = 3; n <= MVL_REQ_MAX; n += 3)
            for (k = 0; k < 3; k++) {
                MvLabelReq all[MVL_REQ_MAX], top[MVL_REQ_MAX], mid[MVL_REQ_MAX];
                MvBox ico[MVL_REQ_MAX], none = { 0 };
                int nt = 0, nm = 0, map[MVL_REQ_MAX];
                srand((unsigned)(seed * 131 + n * 4 + k));
                layout_scene(all, n, v2f(rnd() * SW, rnd() * YMAX), spread[k], ico);
                mvl_layout(all, n, &none, 0, ico, n, SW, YMAX);
                for (i = 0; i < n; i++) if (all[i].prio == MVL_PRIO_OWN) top[nt++] = all[i];
                for (i = 0; i < n; i++) if (all[i].prio <= MVL_PRIO_PLAYER) { map[nm] = i; mid[nm++] = all[i]; }
                for (j = 0; j < nt; j++) top[j].placed = 0;
                mvl_layout(top, nt, &none, 0, ico, n, SW, YMAX);
                for (i = 0, j = 0; i < n; i++)
                    if (all[i].prio == MVL_PRIO_OWN) {
                        CHECK_MSG(all[i].placed == top[j].placed && (!all[i].placed || (all[i].at.x == top[j].at.x && all[i].at.y == top[j].at.y)),
                                  "seed %d n %d: own name %d moved by lower ones", seed, n, i);
                        j++;
                    }
                for (j = 0; j < nm; j++) mid[j].placed = 0;
                mvl_layout(mid, nm, &none, 0, ico, n, SW, YMAX);
                for (j = 0; j < nm; j++) {
                    const MvLabelReq *a = &all[map[j]];
                    CHECK_MSG(a->placed == mid[j].placed && (!a->placed || (a->at.x == mid[j].at.x && a->at.y == mid[j].at.y)),
                              "seed %d n %d: player name %d moved by debris", seed, n, map[j]);
                }
            }
}

TEST(maplabel_layout_debris_gives_way) {
    // two names that can only both fit one place: the player keeps it even when the debris comes first
    MvLabelReq r[2];
    MvBox lab[1] = { { 0.0f, 0.0f, 0.0f, 0.0f } };
    int placed;
    r[0].p = v2f(160.0f, 100.0f); r[0].up = 17.0f; r[0].w = 60.0f; r[0].prio = MVL_PRIO_DEBRIS;
    r[1] = r[0]; r[1].prio = MVL_PRIO_PLAYER;
    placed = mvl_layout(r, 2, lab, 0, lab, 0, SW, YMAX);
    CHECK(placed == 2);
    CHECK(r[1].at.x == 130.0f && r[1].at.y == 83.0f);   // the player: the first choice, above
    CHECK(r[0].at.y != r[1].at.y || r[0].at.x != r[1].at.x);   // the debris: elsewhere
}
