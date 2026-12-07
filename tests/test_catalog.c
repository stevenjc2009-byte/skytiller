// test_catalog.c - the part catalogue (2026-12-01 content batch): every buildable part is
// complete and sane, old ids keep their numbers, new parts round-trip through design
// files, and the builder stats / staging handle solid boosters.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/blueprint.h"
#include "sim/simint.h"
#include "sim/staging.h"

// Saves store PartId numbers: these must never move.
TEST(catalog_old_ids_keep_their_numbers) {
    CHECK(P_POD1 == 0);
    CHECK(P_PROBE == 2);
    CHECK(P_TANK_3x8 == 13);
    CHECK(P_ENG_GOLIATH == 18);
    CHECK(P_ADAPTER_32 == 24);
    CHECK(P_FAIRING_3 == 30);
    CHECK(P_LEGS == 35);
    CHECK(P_ASTRONAUT == 36);
    CHECK(P_SOLAR_TILE == 37);     // first appended id
    CHECK(P_SOLAR_DRUM == 38);     // legacy (2026-12-07) but never renumbered: old saves/QRs/net use the id
    CHECK(P_SRB_L == 70);
    CHECK(P_FAIRING_SHELL == 71 && P_FUEL_LINE == 72);   // 2026-12-02: SFS-style fairing shell half
    CHECK(P_ION_ENGINE == 73 && P_GAS_TANK == 74);   // FEAT-4, appended
    CHECK(P_WING_S == 75 && P_JET_L == 79);   // FEAT-1 planes block, appended
    CHECK(P_DOCK_1 == 80 && P_DOCK_2 == 81);   // GAME-3 docking ports, appended
    CHECK(P_POD_THIMBLE == 82 && P_ANT_TOWER == 121 && P_LEGS_XL == 124);   // 2026-12-02 sizes batch, appended
    CHECK(P_COUNT <= 255);         // Part.def is a uint8_t
}

static int kind_stages(PartKind k) {
    return k == PK_ENGINE || k == PK_SRB || k == PK_DECOUPLER || k == PK_SIDESEP ||
           k == PK_SHELL || k == PK_CHUTE || k == PK_LEGS;   // a fairing base no longer fires
}

TEST(catalog_every_buildable_part_is_complete) {
    int i, j, bad = 0, ncat[CAT_COUNT] = { 0 };
    for (i = 0; i < P_COUNT; i++) {
        const PartDef *d = &g_parts[i];
        if (!part_buildable(i)) continue;
        if (!d->name || !d->desc || !d->sprite || !d->name[0] || !d->desc[0] || !d->sprite[0]) {
            CHECK_MSG(0, "part %d: missing name/desc/sprite", i);
            bad++;
            continue;
        }
        CHECK_MSG(strlen(d->name) <= 16, "%s: name %u chars", d->name, (unsigned)strlen(d->name));
        CHECK_MSG(strlen(d->desc) <= 40, "%s: desc %u chars", d->name, (unsigned)strlen(d->desc));
        CHECK_MSG((unsigned)d->cat < (unsigned)CAT_COUNT, "%s: category %d", d->name, d->cat);
        if ((unsigned)d->cat < (unsigned)CAT_COUNT) ncat[d->cat]++;
        CHECK_MSG(d->w >= 0.1f && d->w <= 3.0f && d->h >= 0.2f && d->h <= 8.0f,
                  "%s: size %.2f x %.2f", d->name, (double)d->w, (double)d->h);
        CHECK_MSG(d->dryMass > 0.0f && d->dryMass < 5000.0f, "%s: dry %.0f", d->name,
                  (double)d->dryMass);
        CHECK_MSG(d->maxTemp >= 900.0f && d->crashTol > 0.0f && d->cd > 0.0f, "%s: temp/crash/cd",
                  d->name);
        CHECK_MSG(d->topW >= 0.0f && d->topW <= d->w + 1e-4f && d->botW > 0.0f &&
                  d->botW <= d->w + 1e-4f, "%s: node widths", d->name);
        // radial parts sit on a side only; stack parts have a stack node and never NODE_RADIAL
        if (d->nodes & NODE_RADIAL)
            CHECK_MSG(!(d->nodes & (NODE_TOP | NODE_BOTTOM | NODE_SURFACE)), "%s: radial + stack",
                      d->name);
        else if (d->nodes & NODE_SHELL)   // a fairing half sits on a base's side only
            CHECK_MSG(d->nodes == NODE_SHELL && d->kind == PK_SHELL, "%s: shell nodes", d->name);
        else
            CHECK_MSG(d->nodes & (NODE_TOP | NODE_BOTTOM), "%s: no node", d->name);
        CHECK_MSG(!!d->stageable == kind_stages(d->kind), "%s: stageable %d", d->name,
                  d->stageable);
        // design files key parts by sprite name: it must be unique
        for (j = 0; j < i; j++)
            if (part_buildable(j))
                CHECK_MSG(strcmp(g_parts[j].sprite, d->sprite) != 0, "sprite %s used twice",
                          d->sprite);
    }
    CHECK(bad == 0);
    for (i = 0; i < CAT_COUNT; i++) CHECK_MSG(ncat[i] > 0, "category %s empty", part_cat_name(i));
    CHECK(strcmp(part_cat_name(CAT_POWER), "POWER") == 0);
    CHECK(strcmp(part_cat_name(CAT_MINING), "MINING") == 0);
    CHECK(!part_buildable(P_ASTRONAUT) && !part_buildable(-1) && !part_buildable(P_COUNT));
    CHECK(g_parts[P_ASTRONAUT].cat == CAT_NONE);
}

TEST(catalog_kind_fields) {
    int i;
    for (i = 0; i < P_COUNT; i++) {
        const PartDef *d = &g_parts[i];
        switch (d->kind) {
        case PK_SRB:
            CHECK_MSG(d->thrust > 0.0f && d->fuelMax > 0.0f && d->ispVac > 0.0f &&
                      d->ispSl > 0.0f && d->gimbal == 0.0f, "%s: SRB fields", d->name);
            break;
        case PK_RCS:
            CHECK_MSG(d->rcsThrust > 0.0f && d->ispVac > 0.0f && d->thrust == 0.0f, "%s: RCS", d->name);
            break;
        case PK_SOLAR: case PK_GENERATOR: case PK_FUELCELL:
            CHECK_MSG(d->ecRate > 0.0f, "%s: makes power", d->name);
            break;
        case PK_BATTERY: CHECK_MSG(d->ecMax > 0.0f, "%s: holds EC", d->name); break;
        case PK_DRILL:
            CHECK_MSG(d->ecRate < 0.0f && d->deployLen > 0.0f, "%s: drill", d->name);
            break;
        case PK_CONVERTER: CHECK_MSG(d->ecRate < 0.0f, "%s: uses power", d->name); break;
        case PK_MONOTANK:
            CHECK_MSG(d->monoMax > 0.0f && d->fuelMax == 0.0f, "%s: mono", d->name);
            break;
        case PK_ORETANK:
            CHECK_MSG(d->oreMax > 0.0f && d->fuelMax == 0.0f, "%s: ore", d->name);
            break;
        case PK_LIGHT:
            CHECK_MSG(d->lightRange > 0.0f && d->ecRate < 0.0f, "%s: lamp", d->name);
            break;
        case PK_ANTENNA: CHECK_MSG(d->deployLen > 0.0f, "%s: antenna reach", d->name); break;
        case PK_LADDER: CHECK_MSG(d->climbable, "%s: climbable", d->name); break;
        case PK_LEGS: CHECK_MSG(d->deployLen > 0.0f, "%s: leg reach", d->name); break;
        default: break;
        }
        if (d->kind != PK_LADDER) CHECK_MSG(!d->climbable, "%s: climbable", d->name);
        // only liquid tanks and SRBs carry propellant in Part.fuel
        if (d->kind != PK_TANK && d->kind != PK_SRB) CHECK_MSG(d->fuelMax == 0.0f, "%s: fuel", d->name);
    }
    CHECK(g_parts[P_POD1].ecMax == 50.0f && g_parts[P_POD3].ecMax == 150.0f);
    CHECK(g_parts[P_PROBE].ecMax == 30.0f && g_parts[P_PROBE].ecRate < 0.0f);
    CHECK(g_parts[P_SOLAR_WING].deployLen > 2.0f && g_parts[P_SOLAR_ARRAY].deployLen > 5.0f);
}

static int add(Craft *bp, int def, int parent, int att, float off) {
    int r = blueprint_attach(bp, def, parent, att, off, 0);
    CHECK_MSG(r >= 0, "attach %s to part %d (att %d, off %.1f) failed", g_parts[def].sprite, parent,
              att, (double)off);
    return r;
}

// A lander using most of the new parts, with a side SRB on a heavy clamp.
static void big_design(Craft *bp) {
    int tank, srb, clamp, mono2;
    blueprint_clear(bp);
    CHECK(blueprint_place_root(bp, P_POD3) == 0);
    add(bp, P_SOLAR_DRUM, 0, ATT_TOP, 0.0f);
    add(bp, P_BATT_2, 0, ATT_BOTTOM, 0.0f);
    mono2 = add(bp, P_MONO_2, 2, ATT_BOTTOM, 0.0f);
    tank = add(bp, P_TANK_2x8, mono2, ATT_BOTTOM, 0.0f);
    srb = add(bp, P_SRB_L, tank, ATT_BOTTOM, 0.0f);
    add(bp, P_SOLAR_WING, tank, ATT_SIDE_R, 3.2f);
    add(bp, P_RCS_QUAD, tank, ATT_SIDE_R, 2.0f);
    add(bp, P_LADDER, srb, ATT_SIDE_R, -2.2f);
    add(bp, P_LADDER_L, srb, ATT_SIDE_L, 1.5f);
    add(bp, P_SOLAR_ARRAY, tank, ATT_SIDE_L, 3.0f);
    add(bp, P_DRILL_L, tank, ATT_SIDE_L, 0.8f);
    add(bp, P_ORE_POD, tank, ATT_SIDE_L, -1.0f);
    add(bp, P_MONO_PACK, tank, ATT_SIDE_L, -2.5f);
    add(bp, P_LEGS_L, tank, ATT_SIDE_R, -2.6f);   // slides up until its hub is on the tank
    clamp = add(bp, P_SIDESEP_L, srb, ATT_SIDE_R, 0.0f);
    add(bp, P_SRB_S, clamp, ATT_SIDE_R, 0.0f);
    add(bp, P_FIN_L, srb, ATT_SIDE_L, -2.0f);
    add(bp, P_FIN_S, srb, ATT_SIDE_R, 3.0f);
    add(bp, P_LIGHT_L, mono2, ATT_SIDE_R, 0.0f);
    add(bp, P_LIGHT_S, mono2, ATT_SIDE_L, 0.0f);
    add(bp, P_FLAG_MAST, 0, ATT_SIDE_R, 0.0f);
    add(bp, P_BATT_PACK, 0, ATT_SIDE_L, 0.0f);
    add(bp, P_RCS_SINGLE, 2, ATT_SIDE_L, 0.0f);
}

TEST(catalog_new_parts_round_trip_design_file) {
    static Craft a, b;
    const char *path = "build-host/test_catalog_rt.txt";
    int i, same = 1;
    big_design(&a);
    CHECK(a.nparts >= 20);
    blueprint_autostage(&a);
    strcpy(a.name, "NEWPARTS");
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
    CHECK(same);
    // every stageable part got a stage, SRBs with the first engines
    for (i = 0; i < a.nparts; i++) {
        const PartDef *d = &g_parts[a.parts[i].def];
        if (d->kind == PK_SRB || d->kind == PK_SIDESEP || d->kind == PK_LEGS)
            CHECK_MSG(a.parts[i].stage >= 0, "%s has no stage", d->name);
        if (!d->stageable) CHECK_MSG(a.parts[i].stage < 0, "%s staged", d->name);
    }
    remove(path);
}

TEST(catalog_part_limit_64) {
    static Craft a, b;
    const char *path = "build-host/test_catalog_64.txt";
    int i, prev = 0;
    CHECK(CRAFT_MAX_PARTS >= 64);
    blueprint_clear(&a);
    CHECK(blueprint_place_root(&a, P_PROBE) == 0);
    for (i = 1; i < CRAFT_MAX_PARTS; i++) {
        int r = blueprint_attach(&a, P_BATT_1, prev, ATT_BOTTOM, 0.0f, 0);
        if (r < 0) break;
        prev = r;
    }
    CHECK(a.nparts == CRAFT_MAX_PARTS);
    CHECK(blueprint_attach(&a, P_BATT_1, prev, ATT_BOTTOM, 0.0f, 0) < 0);   // full
    CHECK(blueprint_save(&a, path) == 0);
    CHECK(blueprint_load(&b, path) == 0);
    CHECK(b.nparts == CRAFT_MAX_PARTS);
    remove(path);
}

TEST(catalog_stats_count_srb) {
    static Craft bp;
    float dv[4], twr[4], m0 = 700.0f + 300.0f + 1400.0f;
    const PartDef *s = &g_parts[P_SRB_S];
    blueprint_clear(&bp);
    CHECK(blueprint_place_root(&bp, P_POD1) == 0);
    CHECK(blueprint_attach(&bp, P_SRB_S, 0, ATT_BOTTOM, 0.0f, 0) == 1);
    blueprint_autostage(&bp);
    CHECK(bp.parts[1].stage == 0);
    CHECK(craft_stage_stats(&bp, 9.81f, dv, twr, 4) == 1);
    CHECK_NEAR(dv[0], (double)s->ispVac * SIM_G0 * log((double)m0 / (double)(m0 - s->fuelMax)), 1.0);
    CHECK_NEAR(twr[0], s->thrust * s->ispSl / s->ispVac / (m0 * 9.81f), 0.01);
    printf("  Spark SRB under an Acorn: dv %.0f m/s, TWR %.2f\n", (double)dv[0], (double)twr[0]);
    // a mono tank adds dry mass only, no liquid delta-v
    {
        static Craft c;
        float dv2[4], twr2[4];
        blueprint_clear(&c);
        CHECK(blueprint_place_root(&c, P_POD1) == 0);
        CHECK(blueprint_attach(&c, P_MONO_1, 0, ATT_BOTTOM, 0.0f, 0) == 1);
        CHECK(blueprint_attach(&c, P_ENG_WREN, 1, ATT_BOTTOM, 0.0f, 0) == 2);
        blueprint_autostage(&c);
        CHECK(craft_stage_stats(&c, 9.81f, dv2, twr2, 4) == 1);
        CHECK(dv2[0] == 0.0f);
    }
}

TEST(catalog_staging_lights_srb) {
    static World w;
    static Craft bp;
    int ci;
    blueprint_clear(&bp);
    CHECK(blueprint_place_root(&bp, P_POD1) == 0);
    CHECK(blueprint_attach(&bp, P_SRB_S, 0, ATT_BOTTOM, 0.0f, 0) == 1);
    blueprint_autostage(&bp);
    ci = tf_spawn(&w, &bp);
    world_stage(&w);
    CHECK(w.crafts[ci].parts[1].state & PS_ACTIVE);
    CHECK(PS_DEPLOYED == 0x80);
}
