// test_dock_save.c - save format v6 (docking, GAME-3): a docked craft (turned parts, docked
// port pair, crew per pod) round-trips byte-identical, and a version-4 file
// (tests/fixtures/worldsave_v4.sav, written by the v4 writer) still loads, with no docking.
// The format .c files are compiled in test_worldsave.c; this file only calls them.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "worldsave_fixture.h"
#include "../source/game/worldsave_fmt.h"
#include "sim/bodies.h"
#include "sim/dock.h"
#include "sim/part_flip.h"

static void port_ship(Craft *bp, int podDef) {
    int pod;
    blueprint_clear(bp);
    pod = blueprint_place_root(bp, podDef);
    blueprint_attach(bp, P_DOCK_2, pod, ATT_BOTTOM, 0.0f, 0);   // port hanging under the pod
    blueprint_autostage(bp);
}

TEST(dock_save_v6_roundtrips_docked_craft) {
    static World w, got;
    static Craft bpa, bpb, cb, gbp;
    char name[WSFMT_NAME_LEN];
    const Body *e = &g_bodies[BODY_EARTH];
    Vec2f ta, tb, na, nb;
    int ia, ib, pa, pb;
    size_t n;
    unsigned char *buf;
    port_ship(&bpa, P_POD3);
    port_ship(&bpb, P_POD1);
    ia = tf_spawn(&w, &bpa);
    tf_place(&w, ia, BODY_EARTH, 1.0, 250000.0, 0, 0.0, sqrt(e->gm / (e->radius + 250000.0)));
    blueprint_spawn(&bpb, &cb, 0.0, 5, 0);
    ib = world_add_craft(&w, &cb);
    w.crafts[ib] = w.crafts[ia];   // same pose, then merged directly (limits are dock_check's job)
    w.crafts[ib].uid = 5;
    memcpy(w.crafts[ib].parts, cb.parts, sizeof cb.parts);
    w.crafts[ib].nparts = cb.nparts;
    w.crafts[ib].crew = 0;
    craft_recompute(&w.crafts[ib]);
    pa = tf_find(&w.crafts[ia], P_DOCK_2);
    pb = tf_find(&w.crafts[ib], P_DOCK_2);
    CHECK(dock_face(&w.crafts[ia], pa, &ta, &na) && na.y < 0.0f);   // bottom faces
    CHECK(dock_face(&w.crafts[ib], pb, &tb, &nb) && nb.y < 0.0f);
    w.crafts[ia].crew = 2;
    CHECK(dock_merge(&w, ia, pa, ib, pb));
    CHECK(world_crew_transfer(&w, ia, -1) == 2);   // one of A's two moves into B's pod
    w.nevents = 0;
    CHECK(dock_pairs(&w.crafts[ia]) == 1 && w.crafts[ia].parts[2].inv == 1);
    n = wsfmt_encoded_size(&w, &bpa);
    buf = (unsigned char *)malloc(n);
    CHECK(wsfmt_encode(&w, &bpa, "DOCK", buf, n) == n && buf[4] == WSFMT_VERSION);
    memset(&got, 0xA5, sizeof got);
    CHECK(wsfmt_decode(buf, n, &got, &gbp, name) == WSF_OK);
    CHECK(memcmp(&w.crafts[ia], &got.crafts[ia], sizeof(Craft)) == 0);
    CHECK(got.crafts[ia].parts[pa].dockWith == w.crafts[ia].parts[pa].dockWith);
    CHECK(dock_pairs(&got.crafts[ia]) == 1);
    CHECK(crew_in_pod(&got.crafts[ia], 0) == 1 && crew_in_pod(&got.crafts[ia], 2) == 1);
    // a damaged link (partner index past the part list) is refused, never loaded
    got.crafts[ia].parts[pa].dockWith = (uint8_t)(got.crafts[ia].nparts + 1);
    n = wsfmt_encoded_size(&got, &bpa);
    CHECK(wsfmt_encode(&got, &bpa, "DOCK", buf, n) == n);
    CHECK(wsfmt_decode(buf, n, &w, &gbp, name) != WSF_OK);
    free(buf);
}

TEST(dock_save_v4_file_still_loads) {
    static World want, got;
    static Craft wbp, gbp;
    char name[WSFMT_NAME_LEN];
    unsigned char *buf;
    long len;
    int i, k, any = 0;
    FILE *f = fopen("tests/fixtures/worldsave_v4.sav", "rb");
    CHECK_MSG(f != NULL, "missing %s", "tests/fixtures/worldsave_v4.sav");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = (unsigned char *)malloc((size_t)len);
    CHECK(fread(buf, 1, (size_t)len, f) == (size_t)len);
    fclose(f);
    CHECK(buf[4] == 4);
    memset(&got, 0x5A, sizeof got);
    CHECK(wsfmt_decode(buf, (size_t)len, &got, &gbp, name) == WSF_OK);
    wsfix_fill_v3(&want, &wbp);
    want.goals[BODY_EARTH] = 0x03;   // what the v4 writer was given
    // The v4 writer's stack-part flips were left-right mirrors; since the vertical flip (world save v10) the loader
    // clears them, so the expectation gets the same clearing (side / shell flips stay).
    if (flip_legacy_clear(FLIPSRC_WORLD, buf[4])) {
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) flip_clear_stack(&want.crafts[i]);
        flip_clear_stack(&wbp);
    }
    CHECK(memcmp(&want, &got, sizeof want) == 0);
    CHECK(memcmp(&wbp, &gbp, sizeof wbp) == 0);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        for (k = 0; k < got.crafts[i].nparts; k++)
            any |= got.crafts[i].parts[k].inv | got.crafts[i].parts[k].dockWith | got.crafts[i].parts[k].seated;
    CHECK(any == 0);
    free(buf);
}
