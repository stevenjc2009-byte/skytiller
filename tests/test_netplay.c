// test_netplay.c - multiplayer inside the game, the parts without a screen (game/netplay_logic.c).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "game/netplay_logic.c"
#include "sim/blueprint.h"
#include "sim/terrain.h"

// A game with something in every byte that a session could touch.
static GameState *game_new(void) {
    GameState *g = malloc(sizeof *g);
    unsigned char *p = (unsigned char *)g;
    size_t i;
    unsigned r = 12345u;
    for (i = 0; i < sizeof *g; i++) {
        r = r * 1103515245u + 12345u;
        p[i] = (unsigned char)(r >> 16);
    }
    g->online = 0;
    return g;
}

TEST(netplay_single_player_back_exactly) {
    GameState *g = game_new(), *want = malloc(sizeof *want);
    NplStash *s;
    memcpy(want, g, sizeof *g);
    s = npl_begin(g);
    CHECK(s != NULL);
    CHECK(g->online == 1);
    CHECK(g->flightActive == 0 && g->worldSlot == -1 && g->savedTime == -1.0 && g->launched.nparts == 0);
    CHECK(g->world.active == -1 && g->world.nevents == 0);
    // a session: the world, a launch, a second session
    g->world.time = 777.0;
    g->world.warpIndex = 3;
    g->world.crafts[0].alive = 1;
    g->flightActive = 1;
    g->worldSlot = 2;
    g->savedTime = 5.0;
    g->launched.nparts = 9;
    npl_fresh(g);
    CHECK(g->online == 1 && g->flightActive == 0 && !g->world.crafts[0].alive && g->launched.nparts == 0);
    g->world.time = 99.0;
    g->flightActive = 1;
    npl_end(g, s);
    CHECK(memcmp(g, want, sizeof *g) == 0);
    free(g);
    free(want);
}

TEST(netplay_design_and_settings_stay) {
    GameState *g = game_new();
    NplStash *s = npl_begin(g);
    g->blueprint.nparts = 7;
    strcpy(g->bpName, "BUILT ONLINE");
    g->settings.fpsMode = 30;
    npl_end(g, s);
    CHECK(g->blueprint.nparts == 7 && strcmp(g->bpName, "BUILT ONLINE") == 0 && g->settings.fpsMode == 30);
    npl_end(g, NULL);   // nothing to put back: nothing happens
    CHECK(g->blueprint.nparts == 7 && g->online == 0);
    free(g);
}

static void on_pad(World *w, Craft *c, int pad) {
    Craft bp;
    memset(c, 0, sizeof *c);
    tf_ref2(&bp);
    blueprint_spawn(&bp, c, w->time, 1, pad);
}

TEST(netplay_pad) {
    static World w;
    static Craft c, o;
    int i;
    world_init(&w);
    terrain_set_pads(2);
    w.net.player = 1;
    on_pad(&w, &c, 0);
    CHECK(npl_pad_state(&w, &c) == NPL_PAD_FREE);
    on_pad(&w, &o, 1);                          // the other player on his own pad
    o.remote = 2;
    w.crafts[3] = o;
    CHECK(npl_pad_state(&w, &c) == NPL_PAD_FREE);
    w.crafts[0] = c;                            // mine on my pad
    CHECK(npl_pad_state(&w, &c) == NPL_PAD_MINE);
    w.crafts[0].parts[0].owner = 1;
    CHECK(npl_pad_state(&w, &c) == NPL_PAD_MINE);
    w.crafts[0].parts[0].owner = 2;             // mine now, but with his parts docked on: never removed unasked
    CHECK(npl_pad_state(&w, &c) == NPL_PAD_TAKEN);
    w.crafts[0].parts[0].owner = 0;
    w.crafts[0].remote = 2;                     // his craft on my pad
    CHECK(npl_pad_state(&w, &c) == NPL_PAD_TAKEN && npl_pad_taker(&w, &c) == 2);
    w.crafts[0].remote = 4;                     // ... and it is the right one of four who is named
    CHECK(npl_pad_taker(&w, &c) == 4);
    npl_pad_clear(&w, &c);
    CHECK(w.crafts[0].alive);                   // not mine to take away
    w.crafts[0].remote = 0;
    w.crafts[1] = c;
    w.crafts[1].remote = 2;                     // mine and his: his wins
    CHECK(npl_pad_state(&w, &c) == NPL_PAD_TAKEN);
    w.crafts[1].remote = 0;
    w.crafts[0].kind = CRAFT_DEBRIS;
    w.crafts[1].alive = 0;
    CHECK(npl_pad_state(&w, &c) == NPL_PAD_FREE);   // bits do not block
    w.crafts[1].alive = 1;
    npl_pad_clear(&w, &c);
    CHECK(!w.crafts[0].alive && !w.crafts[1].alive && w.crafts[3].alive);
    // a long craft standing close by: its half size counts (along the ground at most half the 60 m craft width of
    // it: a tall rocket 90 m along is on the next berth, see test_siteui.c)
    w.crafts[2] = c;
    w.crafts[2].halfExtent = 60.0f;
    w.crafts[2].pos = v2d_add(c.pos, v2d(60.0, 0.0));
    CHECK(npl_pad_state(&w, &c) == NPL_PAD_MINE);
    w.crafts[2].halfExtent = 10.0f;
    CHECK(npl_pad_state(&w, &c) == NPL_PAD_FREE);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) w.crafts[i].alive = 0;
    terrain_set_pads(1);
}

TEST(netplay_own_and_nearest) {
    static World w;
    static Craft c;
    world_init(&w);
    CHECK(npl_own_craft(&w) == -1 && npl_nearest_any(&w) == -1);
    on_pad(&w, &c, 0);
    w.crafts[0] = c;
    w.crafts[0].remote = 2;
    CHECK(npl_own_craft(&w) == -1);             // his is not mine to fly
    w.crafts[1] = c;
    w.crafts[1].kind = CRAFT_ASTRONAUT;
    CHECK(npl_own_craft(&w) == 1);
    w.crafts[2] = c;
    CHECK(npl_own_craft(&w) == 2);              // a rocket before an astronaut
    w.crafts[2].destroyedFlag = 1;
    CHECK(npl_own_craft(&w) == 1);
    w.crafts[2].destroyedFlag = 0;
    w.crafts[4] = c;
    w.crafts[4].kind = CRAFT_DEBRIS;
    w.active = 2;
    w.crafts[0].pos = v2d_add(c.pos, v2d(50.0, 0.0));
    w.crafts[1].pos = v2d_add(c.pos, v2d(200.0, 0.0));
    CHECK(npl_nearest_any(&w) == 0);            // his counts for the rendezvous panel
    CHECK(world_nearest_craft(&w) == 1);        // but not for taking control
    w.crafts[0].pos = v2d_add(c.pos, v2d(500.0, 0.0));
    CHECK(npl_nearest_any(&w) == 1);
}
