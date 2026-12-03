// test_blueprint.c - builder logic: attach, symmetry, overlap, remove, staging, validate,
// save/load round trip, spawn.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"

// tf_ref2 part indices (attach order): 0 pod, 1 chute, 2 shield, 3 upper decoupler, 4 Tank
// 2x4, 5 Lumen, 6 lower decoupler, 7 Tank 2x8, 8 Heron, 9 fin (right), 10 fin twin (left).
TEST(blueprint_attach_and_layout) {
    Craft bp;
    int pod, tank, parent = -1, att = -1;
    float off = 0.0f;
    blueprint_clear(&bp);
    CHECK(bp.nparts == 0);
    pod = blueprint_place_root(&bp, P_POD1);
    CHECK(pod == 0 && bp.nparts == 1);
    CHECK(blueprint_place_root(&bp, P_POD1) < 0); // only one root
    CHECK(blueprint_find_attach(&bp, P_TANK_2x4, 0.0f, -1.6f, 1.5f, &parent, &att, &off) == 1);
    CHECK(parent == pod && att == ATT_BOTTOM);
    tank = blueprint_attach(&bp, P_TANK_2x4, parent, att, off, 0);
    CHECK(tank == 1);
    CHECK_NEAR(bp.parts[tank].y, -2.7, 1e-4);
    CHECK_NEAR(bp.parts[tank].x, 0.0, 1e-6);
    CHECK(bp.parts[tank].parent == pod);
    CHECK(blueprint_pick(&bp, 0.0f, 0.0f) == pod);
    CHECK(blueprint_pick(&bp, 0.5f, -3.0f) == tank);
    CHECK(blueprint_pick(&bp, 5.0f, 0.0f) == -1);
}

TEST(blueprint_symmetry_and_overlap) {
    Craft bp;
    int pod, tank, fin, n;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    tank = blueprint_attach(&bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    fin = blueprint_attach(&bp, P_FIN, tank, ATT_SIDE_R, -1.0f, 1);
    CHECK(fin == 2 && bp.nparts == 4);
    CHECK(bp.parts[3].def == P_FIN && bp.parts[3].parent == tank);
    CHECK_NEAR(bp.parts[3].x, -bp.parts[fin].x, 1e-5); // mirrored twin
    CHECK_NEAR(bp.parts[3].y, bp.parts[fin].y, 1e-5);
    CHECK(bp.parts[fin].x > 1.0f);
    CHECK(bp.parts[fin].flip != bp.parts[3].flip);
    n = bp.nparts;
    // occupied stack node and a radial part on top of another one are both refused
    CHECK(blueprint_attach(&bp, P_TANK_2x2, pod, ATT_BOTTOM, 0.0f, 0) < 0);
    CHECK(blueprint_attach(&bp, P_FIN, tank, ATT_SIDE_R, -1.0f, 0) < 0);
    CHECK(bp.nparts == n);
    // a wide tank hanging under the narrow tank does not overlap anything: accepted
    CHECK(blueprint_attach(&bp, P_TANK_3x4, tank, ATT_BOTTOM, 0.0f, 0) == n);
    // a second radial fin higher up is fine
    CHECK(blueprint_attach(&bp, P_FIN, tank, ATT_SIDE_R, 1.0f, 0) == n + 1);
}

TEST(blueprint_remove_subtree) {
    Craft bp;
    tf_ref2(&bp);
    CHECK(bp.nparts == 11);
    blueprint_remove(&bp, 9, 0); // one fin only
    CHECK(bp.nparts == 10);
    tf_ref2(&bp);
    blueprint_remove(&bp, 9, 1); // fin + its twin
    CHECK(bp.nparts == 9);
    CHECK(tf_find(&bp, P_FIN) < 0);
    tf_ref2(&bp);
    blueprint_remove(&bp, 7, 1); // Tank 2x8: takes the Heron and both fins with it
    CHECK(bp.nparts == 7);
    CHECK(tf_find(&bp, P_ENG_HERON) < 0 && tf_find(&bp, P_FIN) < 0);
    CHECK(tf_find(&bp, P_ENG_LUMEN) >= 0);
    blueprint_remove(&bp, 0, 0); // root clears everything
    CHECK(bp.nparts == 0);
}

TEST(blueprint_autostage_and_set_stage) {
    Craft bp;
    tf_ref2(&bp);
    CHECK(bp.parts[8].def == P_ENG_HERON && bp.parts[8].stage == 0);
    CHECK(bp.parts[5].def == P_ENG_LUMEN && bp.parts[5].stage == 1);
    CHECK(bp.parts[6].def == P_DECOUPLER_2 && bp.parts[6].stage == 1);
    CHECK(bp.parts[3].def == P_DECOUPLER_2 && bp.parts[3].stage == 2);
    CHECK(bp.parts[1].def == P_CHUTE && bp.parts[1].stage == 3);
    CHECK(bp.parts[7].stage == -1 && bp.parts[9].stage == -1 && bp.parts[0].stage == -1);
    CHECK(craft_max_stage(&bp) == 3);
    blueprint_set_stage(&bp, 1, 0); // chute joins the first stage; stage 3 disappears
    CHECK(bp.parts[1].stage == 0);
    CHECK(craft_max_stage(&bp) == 2);
    blueprint_set_stage(&bp, 8, 5); // Heron moved past the end: clamped to a new last stage (3)
    CHECK(bp.parts[8].stage == 3 && bp.parts[3].stage == 2 && bp.parts[5].stage == 1);
    CHECK(bp.parts[1].stage == 0 && craft_max_stage(&bp) == 3);
    blueprint_set_stage(&bp, 7, 0); // a tank has no stage slot
    CHECK(bp.parts[7].stage == -1);
}

TEST(blueprint_validate_messages) {
    Craft bp;
    char msg[32];
    blueprint_clear(&bp);
    CHECK(!blueprint_validate(&bp, msg, sizeof msg));
    CHECK(strcmp(msg, "NO PARTS") == 0);
    blueprint_place_root(&bp, P_TANK_2x4);
    CHECK(!blueprint_validate(&bp, msg, sizeof msg));
    CHECK(strcmp(msg, "NEEDS A COMMAND POD") == 0);
    tf_ref2(&bp);
    CHECK(blueprint_validate(&bp, msg, sizeof msg));
    CHECK(msg[0] == 0);
}

TEST(blueprint_save_load_round_trip) {
    Craft a, b;
    const char *path = "build-host/test_blueprint_rt.txt";
    FILE *f;
    int i, same = 1;
    tf_ref2(&a);
    strcpy(a.name, "TEST ROCKET");
    blueprint_set_stage(&a, 1, 0);
    CHECK(blueprint_save(&a, path) == 0);
    CHECK(blueprint_load(&b, path) == 0);
    CHECK(b.nparts == a.nparts);
    for (i = 0; i < a.nparts && i < b.nparts; i++) {
        const Part *p = &a.parts[i], *q = &b.parts[i];
        if (p->def != q->def || p->parent != q->parent || p->attach != q->attach ||
            p->flip != q->flip || p->stage != q->stage || fabsf(p->x - q->x) > 1e-3f ||
            fabsf(p->y - q->y) > 1e-3f)
            same = 0;
    }
    CHECK_MSG(same, "round trip changed a part");
    CHECK(strcmp(b.name, "TEST_ROCKET") == 0);
    f = fopen(path, "w"); // a damaged file is refused and leaves an empty blueprint
    if (f) {
        fputs("SKYTILLER_CRAFT 1\nname X\nparts 2\npod1 -1 0 0 0 -1\nnot_a_part 0 2 0 0 -1\n", f);
        fclose(f);
    }
    CHECK(blueprint_load(&b, path) != 0);
    CHECK(b.nparts == 0);
    CHECK(blueprint_load(&b, "build-host/no_such_file.txt") != 0);
    f = fopen(path, "w"); // a broken side offset (nan / huge) is refused too
    if (f) {
        fputs("SKYTILLER_CRAFT 1\nname X\nparts 2\npod1 -1 0 0 0 -1\neng_wren 0 4 0 nan -1\n", f);
        fclose(f);
    }
    CHECK(blueprint_load(&b, path) != 0);
    f = fopen(path, "w");
    if (f) {
        fputs("SKYTILLER_CRAFT 1\nname X\nparts 2\npod1 -1 0 0 0 -1\neng_wren 0 4 0 1e30 -1\n", f);
        fclose(f);
    }
    CHECK(blueprint_load(&b, path) != 0);
    f = fopen(path, "w"); // a bad root parent is stored as -1 (the world save checks it)
    if (f) {
        fputs("SKYTILLER_CRAFT 1\nname X\nparts 1\npod1 -5 0 0 0 -1\n", f);
        fclose(f);
    }
    CHECK(blueprint_load(&b, path) == 0 && b.parts[0].parent == -1);
    {   // saving goes through <path>.tmp; only the .tmp left (cut off) still loads
        char tmp[96];
        snprintf(tmp, sizeof tmp, "%s.tmp", path);
        CHECK(blueprint_save(&a, path) == 0);
        f = fopen(tmp, "r");
        CHECK_MSG(f == NULL, "the .tmp was left behind");
        if (f) fclose(f);
        CHECK(rename(path, tmp) == 0);
        CHECK(blueprint_load(&b, path) == 0 && b.nparts == a.nparts);
        remove(tmp);
    }
    remove(path);
}

TEST(blueprint_spawn_on_pad) {
    Craft bp, c;
    int i, fuelOk = 1;
    tf_ref2(&bp);
    blueprint_spawn(&bp, &c, 0.0, 7, 0);
    CHECK(c.alive && c.kind == CRAFT_ROCKET && c.uid == 7);
    CHECK(c.soi == BODY_EARTH);
    CHECK(c.crew == 1);
    CHECK(c.throttle == 0.0f && c.sas == 1 && c.nextStage == 0);
    for (i = 0; i < c.nparts; i++)
        if (c.parts[i].fuel != part_start_fill(c.parts[i].def)) fuelOk = 0;   // EC full, ore bins empty
    CHECK(fuelOk);
    CHECK(c.mass > 16000.0f && c.mass < 17500.0f);
    printf("  ref2 on the pad: %d parts, %.0f kg, %d stages\n", c.nparts, (double)c.mass,
           craft_max_stage(&c) + 1);
}

// A side part touches the parent's drawn surface: Acorn Pod is 18 px wide at the neck, 38 px at the base.
TEST(blueprint_side_part_follows_taper) {
    Craft bp;
    int pod, tank, fin, k;
    float hwTop, hwBot, root, y;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    fin = blueprint_attach(&bp, P_FIN, pod, ATT_SIDE_R, 0.6f, 0);   // near the narrow top
    CHECK(fin == 1);
    hwTop = blueprint_surface_hw(P_POD1, 0.6f);
    CHECK(hwTop < 0.5f);                                                 // really narrower than w/2 = 0.8
    // The 2 m fin reaches down the pod: its root clears the pod along its whole length
    // and touches it at the widest point it spans.
    root = bp.parts[fin].x - g_parts[P_FIN].w * 0.5f;
    printf("  fin on pod top: root edge %.3f m, widest pod surface it spans %.3f m\n",
           (double)root, (double)blueprint_side_hw(P_POD1, 0.6f, g_parts[P_FIN].h));
    CHECK_NEAR(root, blueprint_side_hw(P_POD1, 0.6f, g_parts[P_FIN].h), 1e-6);
    for (y = -0.7f; y <= 0.7f; y += 0.05f)
        if (fabsf(y - 0.6f) <= g_parts[P_FIN].h * 0.5f)
            CHECK_MSG(root >= blueprint_surface_hw(P_POD1, y) - 1e-5f, "fin sinks into pod at y %.2f", (double)y);
    CHECK(root < 0.8f - 1e-3f);                                         // still hugs the taper, not w/2
    hwBot = blueprint_surface_hw(P_POD1, -0.7f + 3.5f / 32.0f);          // drawn base row 41: 38 px
    CHECK_NEAR(hwBot, 19.0f / 32.0f, 1e-4);
    CHECK_NEAR(blueprint_surface_hw(P_POD1, 5.0f), 8.0f / 32.0f, 1e-4);  // clamped to the top row (16 px neck)
    // a straight tank is unchanged: root edge exactly at w/2
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    tank = blueprint_attach(&bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    for (k = 0; k < 3; k++) {
        float off = -1.0f + (float)k;
        fin = blueprint_attach(&bp, P_FIN, tank, ATT_SIDE_R, off, 0);
        CHECK(fin > 0);
        if (fin > 0) CHECK_NEAR(bp.parts[fin].x, g_parts[P_TANK_2x4].w * 0.5f + g_parts[P_FIN].w * 0.5f, 1e-6);
        if (fin > 0) bp.nparts = fin;      // drop it again
    }
}

// A side part sits on the part's DRAWN edge (2026-12-02: "make sure each part connects properly").
// Expected widths measured from the sprites with PIL (gfx/parts/*.png, alpha >= 128), not from the table.
TEST(blueprint_side_part_touches_drawn_edge) {
    const float px = 1.0f / 32.0f;
    // Acorn: neck 18 px (row 1), cone start 20 px (row 11), cone 32 px (row 30), base 38 px (row 41)
    CHECK_NEAR(blueprint_surface_hw(P_POD1, 0.7f - 1.5f * px), 9.0f * px, 1e-4);
    CHECK_NEAR(blueprint_surface_hw(P_POD1, 0.7f - 11.5f * px), 10.0f * px, 1e-4);
    CHECK_NEAR(blueprint_surface_hw(P_POD1, 0.7f - 30.5f * px), 16.0f * px, 1e-4);
    CHECK_NEAR(blueprint_surface_hw(P_POD1, 0.7f - 41.5f * px), 19.0f * px, 1e-4);
    // Bastion: neck collar 20 px (row 1), base 64 px (row 60)
    CHECK_NEAR(blueprint_surface_hw(P_POD3, 1.0f - 1.5f * px), 10.0f * px, 1e-4);
    CHECK_NEAR(blueprint_surface_hw(P_POD3, 1.0f - 60.5f * px), 32.0f * px, 1e-4);
    // Big SRB: straight 64 px casing down to row 208 (a taper model sank side parts 0.1 m into it)
    CHECK_NEAR(blueprint_surface_hw(P_SRB_L, 0.0f), 1.0f, 1e-4);
    CHECK_NEAR(blueprint_surface_hw(P_SRB_L, 4.0f - 208.5f * px), 1.0f, 1e-4);
    // nozzle row 238: 36 px wide (x 14..49)
    CHECK_NEAR(blueprint_surface_hw(P_SRB_L, 4.0f - 238.5f * px), 18.0f * px, 1e-4);
    // a fin spanning Acorn's cone touches the widest drawn row it covers, never the box edge
    {
        Craft bp;
        int pod, fin;
        float root, widest = 0.0f, y;
        blueprint_clear(&bp);
        pod = blueprint_place_root(&bp, P_POD1);
        fin = blueprint_attach(&bp, P_FIN, pod, ATT_SIDE_R, 0.0f, 0);
        CHECK(fin == 1);
        root = bp.parts[fin].x - g_parts[P_FIN].w * 0.5f;
        for (y = -0.7f + 0.5f * px; y < 0.7f; y += px)
            if (fabsf(y) < g_parts[P_FIN].h * 0.5f) {
                float hw = blueprint_surface_hw(P_POD1, y);
                if (hw > widest) widest = hw;
            }
        CHECK_NEAR(root, widest, 1e-4);
    }
}
