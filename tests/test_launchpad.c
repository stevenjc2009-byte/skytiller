// test_launchpad.c - the launch pad a flight started on is saved with it (world save 8); a save
// written by 0.2.0 (version 7) loads with the one pad it had.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "../source/game/worldsave_fmt.h"
#include "../source/sim/blueprint.h"
#include "../source/sim/parts.h"
#include "../source/sim/terrain.h"

TEST(launchpad_v7_save_still_loads) {
    static World got;
    static Craft bp;
    unsigned char *buf;
    char name[WSFMT_NAME_LEN];
    long len;
    FILE *f = fopen("tests/fixtures/worldsave_v7_pad.sav", "rb");   // written by the 0.2.0 sources
    CHECK(f != NULL);
    if (!f) return;
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = (unsigned char *)malloc((size_t)len);
    CHECK(fread(buf, 1, (size_t)len, f) == (size_t)len && buf[4] == 7);
    fclose(f);
    memset(&got, 0x5A, sizeof got);
    if (wsfmt_decode(buf, (size_t)len, &got, &bp, name) != WSF_OK) {
        CHECK_MSG(0, "%s", "the version 7 save did not load");
        free(buf);
        return;
    }
    CHECK(got.pad == 0);   // one pad, as it was saved
    CHECK(got.time == 3725.0 && got.goals[BODY_MOON] == 3 && !strcmp(name, "MY ROCKET"));
    CHECK(got.active >= 0 && got.crafts[got.active].nparts == 2 && !strcmp(got.crafts[got.active].name, "OLD_ONE"));
    free(buf);
}

TEST(launchpad_is_saved_with_the_flight) {
    static World w, got;
    static Craft bp, c, gbp;
    char name[WSFMT_NAME_LEN];
    unsigned char *buf;
    size_t n;
    int pad, pod;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    blueprint_attach(&bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    blueprint_autostage(&bp);
    for (pad = 0; pad <= TERRAIN_MAX_PADS + 1; pad++) {
        world_init(&w);
        blueprint_spawn(&bp, &c, w.time, w.nextUid++, 0);
        world_set_active(&w, world_add_craft(&w, &c));
        w.pad = (uint8_t)(pad <= TERRAIN_MAX_PADS ? pad : 200);   // the last one: nonsense in the file
        n = wsfmt_encoded_size(&w, &bp);
        buf = (unsigned char *)malloc(n);
        CHECK(wsfmt_encode(&w, &bp, "P", buf, n) == n && buf[4] >= 8);
        memset(&got, 0xA5, sizeof got);
        CHECK(wsfmt_decode(buf, n, &got, &gbp, name) == WSF_OK);
        CHECK(got.pad == (pad <= TERRAIN_MAX_PADS ? pad : 0));
        free(buf);
    }
}
