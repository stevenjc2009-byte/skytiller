// test_nethud_role.c - a remote player who ejected: the astronaut keeps his name, his empty ship shows as
// debris until he boards again (game/nethud_role.c).
#include <string.h>
#include "t.h"
#include "game/nethud_role.c"

static World s_w;

static int add(int kind, int remote, int crew, int alive) {
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (!s_w.crafts[i].alive && s_w.crafts[i].uid == 0) break;
    memset(&s_w.crafts[i], 0, sizeof s_w.crafts[i]);
    s_w.crafts[i].uid = i + 1;
    s_w.crafts[i].kind = (CraftKind)kind;
    s_w.crafts[i].remote = remote;
    s_w.crafts[i].crew = crew;
    s_w.crafts[i].alive = alive;
    return i;
}

static void fresh(void) { memset(&s_w, 0, sizeof s_w); }

TEST(nethud_role_empty_ship_beside_his_astronaut_is_debris) {
    int ship, astro;
    fresh();
    ship = add(CRAFT_ROCKET, 2, 0, 1);
    astro = add(CRAFT_ASTRONAUT, 2, 0, 1);
    CHECK(nh_role_ghost(&s_w, &s_w.crafts[ship]) == 1);
    CHECK(nh_role_ghost(&s_w, &s_w.crafts[astro]) == 0);    // the astronaut keeps the name
    CHECK(s_w.crafts[ship].kind == CRAFT_ROCKET && s_w.crafts[ship].remote == 2);   // nothing is changed
}

TEST(nethud_role_name_comes_back_when_he_boards) {
    int ship, astro;
    fresh();
    ship = add(CRAFT_ROCKET, 3, 0, 1);
    astro = add(CRAFT_ASTRONAUT, 3, 0, 1);
    CHECK(nh_role_ghost(&s_w, &s_w.crafts[ship]) == 1);
    s_w.crafts[astro].alive = 0;                             // eva.c world_board: astronaut gone, crew++
    s_w.crafts[ship].crew = 1;
    CHECK(nh_role_ghost(&s_w, &s_w.crafts[ship]) == 0);
    s_w.crafts[ship].crew = 0;                               // gone astronaut alone (not the crew count) names it
    CHECK(nh_role_ghost(&s_w, &s_w.crafts[ship]) == 0);
}

TEST(nethud_role_probe_without_astronaut_stays_named) {
    int probe;
    fresh();
    probe = add(CRAFT_ROCKET, 2, 0, 1);
    CHECK(nh_role_ghost(&s_w, &s_w.crafts[probe]) == 0);
    add(CRAFT_ASTRONAUT, 3, 0, 1);                           // another player's astronaut: not his
    CHECK(nh_role_ghost(&s_w, &s_w.crafts[probe]) == 0);
    add(CRAFT_ASTRONAUT, 0, 0, 1);                           // my own astronaut: not his either
    CHECK(nh_role_ghost(&s_w, &s_w.crafts[probe]) == 0);
}

TEST(nethud_role_crewed_ship_and_other_cases_stay_named) {
    int ship, other;
    fresh();
    ship = add(CRAFT_ROCKET, 2, 1, 1);                       // one still aboard, one outside
    add(CRAFT_ASTRONAUT, 2, 0, 1);
    CHECK(nh_role_ghost(&s_w, &s_w.crafts[ship]) == 0);
    other = add(CRAFT_ROCKET, 2, 0, 1);                      // a second empty ship of his: same rule
    s_w.crafts[ship].crew = 0;
    CHECK(nh_role_ghost(&s_w, &s_w.crafts[ship]) == 1 && nh_role_ghost(&s_w, &s_w.crafts[other]) == 1);
    fresh();
    ship = add(CRAFT_ROCKET, 0, 0, 1);                       // my own empty ship is never touched
    add(CRAFT_ASTRONAUT, 0, 0, 1);
    CHECK(nh_role_ghost(&s_w, &s_w.crafts[ship]) == 0);
    fresh();
    ship = add(CRAFT_DEBRIS, 2, 0, 1);                       // real debris is already debris
    add(CRAFT_ASTRONAUT, 2, 0, 1);
    CHECK(nh_role_ghost(&s_w, &s_w.crafts[ship]) == 0);
    CHECK(nh_role_ghost(&s_w, NULL) == 0 && nh_role_ghost(NULL, &s_w.crafts[ship]) == 0);
}
