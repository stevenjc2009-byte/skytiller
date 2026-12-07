// test_new_parts.c - the radiator + rover bodies batch (2026-12-07, agent -parts): P_RADIATOR,
// P_ROVER_CHASSIS, P_ROVER_CAB, P_ROVER_LIGHTBAR. Ids never move, every part is complete (category,
// mass, sprite + profile + PNG size), the new parts survive a text blueprint round trip, and the
// radiator really takes equipment (drill / refinery) heat off a ship over simulated time.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/blueprint.h"
#include "sim/heat.h"
#include "sim/part_profile.h"
#include "sim/resources.h"

#define NEW_FIRST P_RADIATOR
#define NEW_LAST P_ROVER_LIGHTBAR

TEST(newparts_ids_are_appended_and_pinned) {
    CHECK(P_ROVER_WHEEL == 126);        // the last id before this batch never moved
    CHECK(P_RADIATOR == 127);
    CHECK(P_ROVER_CHASSIS == 128);
    CHECK(P_ROVER_CAB == 129);
    CHECK(P_ROVER_LIGHTBAR == 130);
    CHECK(P_COUNT == 131);              // Part.def is a uint8_t: P_COUNT <= 255 (test_catalog)
}

TEST(newparts_categories_and_kinds) {
    CHECK(g_parts[P_RADIATOR].cat == CAT_FLAME && g_parts[P_RADIATOR].kind == PK_RADIATOR);
    CHECK(g_parts[P_ROVER_CHASSIS].cat == CAT_ROVER && g_parts[P_ROVER_CHASSIS].kind == PK_BATTERY);
    CHECK(g_parts[P_ROVER_CAB].cat == CAT_ROVER && g_parts[P_ROVER_CAB].kind == PK_POD);
    CHECK(g_parts[P_ROVER_LIGHTBAR].cat == CAT_ROVER && g_parts[P_ROVER_LIGHTBAR].kind == PK_LIGHT);
    CHECK(g_parts[P_ROVER_CAB].crew == 1);
    CHECK(g_parts[P_ROVER_CHASSIS].ecMax > 0.0f);
    CHECK(g_parts[P_ROVER_LIGHTBAR].ecRate < 0.0f && g_parts[P_ROVER_LIGHTBAR].lightRange > 0.0f);
    CHECK(g_parts[P_RADIATOR].coolW > 0.0f);
    CHECK(g_parts[P_ROVER_CHASSIS].coolW == 0.0f && g_parts[P_DRILL_S].coolW == 0.0f);
}

static int png_size(const char *path, unsigned *w, unsigned *h) {
    unsigned char b[24];
    FILE *f = fopen(path, "rb");
    size_t n;
    if (!f) return 0;
    n = fread(b, 1, sizeof b, f);
    fclose(f);
    if (n < 24 || b[1] != 'P' || b[2] != 'N' || b[3] != 'G') return 0;
    *w = (unsigned)b[16] << 24 | (unsigned)b[17] << 16 | (unsigned)b[18] << 8 | b[19];
    *h = (unsigned)b[20] << 24 | (unsigned)b[21] << 16 | (unsigned)b[22] << 8 | b[23];
    return 1;
}

TEST(newparts_each_has_mass_names_and_a_sprite) {
    int id;
    for (id = NEW_FIRST; id <= NEW_LAST; id++) {
        const PartDef *d = &g_parts[id];
        const PartProfile *pp;
        char path[160];
        unsigned w = 0, h = 0, ew, eh;
        CHECK_MSG(d->name && d->name[0] && strlen(d->name) <= 14, "part %d name", id);
        CHECK_MSG(d->desc && d->desc[0] && strlen(d->desc) <= 38, "part %d desc", id);
        CHECK_MSG(d->dryMass > 0.0f, "%s has no mass", d->name);
        CHECK_MSG(d->w > 0.0f && d->h > 0.0f, "%s has no size", d->name);
        CHECK_MSG(d->sprite != NULL, "%s has no sprite", d->name);
        if (!d->sprite) continue;
        ew = (unsigned)lroundf(d->w * PART_PROFILE_PPM);
        eh = (unsigned)lroundf(d->h * PART_PROFILE_PPM);
        pp = part_profile_find(d->sprite);
        CHECK_MSG(pp != NULL, "%s: no part profile for sprite %s", d->name, d->sprite);
        if (pp) CHECK_MSG(pp->rows == eh, "%s: profile rows %u want %u", d->name, (unsigned)pp->rows, eh);
        snprintf(path, sizeof path, "gfx/parts/%s.png", d->sprite);
        CHECK_MSG(png_size(path, &w, &h), "missing %s", path);
        CHECK_MSG(w == ew && h == eh, "%s: %ux%u want %ux%u", path, w, h, ew, eh);
        snprintf(path, sizeof path, "gfx/partsh/%s.png", d->sprite);   // the sharp 2x sheet
        CHECK_MSG(png_size(path, &w, &h), "missing %s", path);
        CHECK_MSG(w == ew * 2 && h == eh * 2, "%s: %ux%u want %ux%u", path, w, h, ew * 2, eh * 2);
    }
}

TEST(newparts_round_trip_text_blueprint) {
    static Craft a, b;
    const char *path = "build/test_new_parts_rt.txt";
    int cab, fr, i, same = 1, id;
    blueprint_clear(&a);
    cab = blueprint_place_root(&a, P_ROVER_CAB);
    CHECK(cab == 0);
    fr = blueprint_attach(&a, P_ROVER_CHASSIS, cab, ATT_BOTTOM, 0.0f, 0);
    CHECK(fr >= 0);
    CHECK(blueprint_attach(&a, P_ROVER_WHEEL, fr, ATT_SIDE_L, 0.0f, 0) >= 0);
    CHECK(blueprint_attach(&a, P_ROVER_LIGHTBAR, cab, ATT_SIDE_R, 0.5f, 0) >= 0);
    CHECK(blueprint_attach(&a, P_RADIATOR, fr, ATT_SIDE_R, 0.0f, 0) >= 0);
    CHECK(a.nparts == 5);
    for (id = NEW_FIRST; id <= NEW_LAST; id++) CHECK_MSG(tf_find(&a, id) >= 0, "part %d not placed", id);
    blueprint_autostage(&a);
    strcpy(a.name, "NEWPARTS");
    CHECK(blueprint_save(&a, path) == 0);
    CHECK(blueprint_load(&b, path) == 0);
    CHECK(b.nparts == a.nparts);
    for (i = 0; i < a.nparts && i < b.nparts; i++) {
        const Part *p = &a.parts[i], *q = &b.parts[i];
        if (p->def != q->def || p->parent != q->parent || p->attach != q->attach ||
            fabsf(p->x - q->x) > 1e-3f || fabsf(p->y - q->y) > 1e-3f)
            same = 0;
    }
    CHECK(same);
    for (id = NEW_FIRST; id <= NEW_LAST; id++) CHECK_MSG(tf_find(&b, id) >= 0, "part %d lost in the file", id);
    remove(path);
}

// ---- the radiator against drill / refinery heat ----

// Pod + tank 2x6 + radial drill + refinery, plus `nrad` (0..3) radiators. Returns the craft index.
static int equip_ship(World *w, int nrad, int *drill, int *conv) {
    Craft bp;
    int pod, t, ci, i;
    blueprint_clear(&bp);
    pod = blueprint_place_root(&bp, P_POD1);
    t = blueprint_attach(&bp, P_TANK_2x6, pod, ATT_BOTTOM, 0.0f, 0);
    *drill = blueprint_attach(&bp, P_DRILL_S, t, ATT_SIDE_R, 0.0f, 0);
    *conv = blueprint_attach(&bp, P_CONVERTER, t, ATT_BOTTOM, 0.0f, 0);
    CHECK(t >= 0 && *drill >= 0 && *conv >= 0);
    for (i = 0; i < nrad; i++) {   // down the left of the tank, 2.4 m apart: no two touch
        static const float off[3] = { 0.0f, 2.4f, -2.4f };
        CHECK_MSG(blueprint_attach(&bp, P_RADIATOR, t, ATT_SIDE_L, off[i], 0) >= 0,
                  "radiator %d found no room", i);
    }
    ci = tf_spawn(w, &bp);
    w->crafts[ci].rot = 0.0;
    CHECK(w->crafts[ci].nparts == 4 + nrad);
    return ci;
}

static void run_hot(World *w, int ci, int drill, int conv, int secs) {
    Craft *c = &w->crafts[ci];
    int i;
    for (i = 0; i < c->nparts; i++) c->parts[i].temp = 290.0f;
    c->parts[drill].state |= PS_DEPLOYED;
    c->parts[conv].state |= PS_DEPLOYED;
    c->resWhy = 0;
    for (i = 0; i < secs && !c->needSplit; i++) heat_step(w, ci, 0.0, 0.0, 0.0, 1.0);
}

TEST(newparts_radiator_hook_reports_its_capacity) {
    static World w;
    int drill, conv, ci = equip_ship(&w, 1, &drill, &conv), r;
    Craft *c = &w.crafts[ci];
    r = tf_find(c, P_RADIATOR);
    CHECK(r >= 0);
    CHECK_NEAR(heat_radiator_power(&c->parts[r]), (double)g_parts[P_RADIATOR].coolW, 1.0);
    CHECK(heat_radiator_power(&c->parts[drill]) == 0.0 && heat_radiator_power(&c->parts[conv]) == 0.0);
}

TEST(newparts_radiator_cuts_equipment_power_in_steps) {
    static World w0, w1, w3;
    int d0, c0, d1, c1, d3, c3;
    int i0 = equip_ship(&w0, 0, &d0, &c0), i1 = equip_ship(&w1, 1, &d1, &c1), i3 = equip_ship(&w3, 3, &d3, &c3);
    double p0, p1, p3, cap = (double)g_parts[P_RADIATOR].coolW;
    run_hot(&w0, i0, d0, c0, 1);
    run_hot(&w1, i1, d1, c1, 1);
    run_hot(&w3, i3, d3, c3, 1);
    p0 = heat_equip_power(&w0.crafts[i0], &w0.crafts[i0].parts[c0]) + heat_equip_power(&w0.crafts[i0], &w0.crafts[i0].parts[d0]);
    p1 = heat_equip_power(&w1.crafts[i1], &w1.crafts[i1].parts[c1]) + heat_equip_power(&w1.crafts[i1], &w1.crafts[i1].parts[d1]);
    p3 = heat_equip_power(&w3.crafts[i3], &w3.crafts[i3].parts[c3]) + heat_equip_power(&w3.crafts[i3], &w3.crafts[i3].parts[d3]);
    CHECK_MSG(p0 > 2.0 * cap && p0 < 3.0 * cap, "equipment makes %.0f W, radiators carry %.0f each", p0, cap);   // 3 are just enough, 2 are not
    CHECK_MSG(p3 == 0.0, "three radiators left %.0f W", p3);
    CHECK_NEAR(p1, p0 - cap, 1.0);            // one radiator takes exactly its capacity, shared out
    CHECK(p1 > 0.0 && p1 < p0);
}

TEST(newparts_enough_radiators_stop_the_explosion_without_them_it_blows) {
    static World w0, w2, w3;
    int d0, c0, d2, c2, d3, c3, i;
    int i0 = equip_ship(&w0, 0, &d0, &c0), i2 = equip_ship(&w2, 2, &d2, &c2), i3 = equip_ship(&w3, 3, &d3, &c3);
    Craft *k0 = &w0.crafts[i0], *k2 = &w2.crafts[i2], *k3 = &w3.crafts[i3];
    float lim = g_parts[P_CONVERTER].maxTemp;
    // control: no radiator, the same equipment runs g_equipHeatSecs and the thermostat shuts something
    // off ("TOO HOT", aucost 2026-12-07): it does not explode any more, it stops before maxTemp
    run_hot(&w0, i0, d0, c0, (int)g_equipHeatSecs + 120);
    CHECK_MSG(((k0->resWhy >> RES_WHY_DRILL_SHIFT) & 15) == RES_WHY_TOO_HOT ||
              ((k0->resWhy >> RES_WHY_CONV_SHIFT) & 15) == RES_WHY_TOO_HOT, "control ship did not trip the thermostat");
    CHECK(!k0->needSplit && !((k0->parts[d0].state | k0->parts[c0].state) & PS_DESTROYED));
    CHECK(k0->parts[d0].temp < g_parts[P_DRILL_S].maxTemp && k0->parts[c0].temp < lim);
    // full cover: 3 radiators, nothing gets hot, even after twice the explosion time
    run_hot(&w3, i3, d3, c3, (int)g_equipHeatSecs * 2);
    CHECK(!k3->needSplit);
    CHECK(!(k3->parts[d3].state & PS_DESTROYED) && !(k3->parts[c3].state & PS_DESTROYED));
    for (i = 0; i < k3->nparts; i++)
        CHECK_MSG(k3->parts[i].temp < 300.0f, "part %d at %.1f K", i, (double)k3->parts[i].temp);
    // one radiator short of the total: it still warms, but slower than the control by 5 minutes in
    run_hot(&w2, i2, d2, c2, 300);
    {
        static World wc;   // 300 s of the control for the comparison
        int dd, cc, ic;
        ic = equip_ship(&wc, 0, &dd, &cc);
        run_hot(&wc, ic, dd, cc, 300);
        CHECK_MSG(k2->parts[c2].temp > 295.0f, "two radiators: refinery %.1f K", (double)k2->parts[c2].temp);
        CHECK_MSG(k2->parts[c2].temp < wc.crafts[ic].parts[cc].temp - 20.0f,
                  "refinery %.1f K with 2 radiators vs %.1f K with none", (double)k2->parts[c2].temp,
                  (double)wc.crafts[ic].parts[cc].temp);
    }
    CHECK(lim > 300.0f);
}

TEST(newparts_radiator_works_on_rails_too) {
    static World w0, w3;
    int d0, c0, d3, c3;
    int i0 = equip_ship(&w0, 0, &d0, &c0), i3 = equip_ship(&w3, 3, &d3, &c3), i;
    for (i = 0; i < w0.crafts[i0].nparts; i++) w0.crafts[i0].parts[i].temp = 290.0f;
    for (i = 0; i < w3.crafts[i3].nparts; i++) w3.crafts[i3].parts[i].temp = 290.0f;
    w0.crafts[i0].parts[d0].state |= PS_DEPLOYED; w0.crafts[i0].parts[c0].state |= PS_DEPLOYED; w0.crafts[i0].resWhy = 0;
    w3.crafts[i3].parts[d3].state |= PS_DEPLOYED; w3.crafts[i3].parts[c3].state |= PS_DEPLOYED; w3.crafts[i3].resWhy = 0;
    heat_cool_rails(&w0, i0, 120.0);
    heat_cool_rails(&w3, i3, 120.0);
    CHECK(w0.crafts[i0].parts[d0].temp > 320.0f);
    CHECK_MSG(w3.crafts[i3].parts[d3].temp < 295.0f && isfinite((double)w3.crafts[i3].parts[d3].temp),
              "drill on rails with radiators %.1f K", (double)w3.crafts[i3].parts[d3].temp);
}
