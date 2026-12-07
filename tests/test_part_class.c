// test_part_class.c - part size classes (R16), forgiving touch pick and list gestures (R1), 2026-12-02:
// every buildable part's class comes from its real joint widths, stackable parts of one class meet
// with equal widths, the list sorts by class, a lamp can always be grabbed, delete honours symmetry.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "sim/blueprint.h"
#include "sim/blueprint_edit.h"
#include "sim/part_class.h"
#include "game/builder_logic.h"

// Every buildable part whose joint widths are real stack joints matches a class (none is CUSTOM).
TEST(partclass_every_part_matches_its_widths) {
    int checked = 0;
    for (int i = 0; i < P_COUNT; i++) {
        if (!part_buildable(i)) continue;
        PartJoints j;
        char lab[40];
        part_joints(i, &j);
        part_size_label(i, NULL, lab, (int)sizeof lab);
        CHECK_MSG(strncmp(lab, "CUSTOM", 6) != 0, "%s has no size class: %s", g_parts[i].name, lab);
        if (j.side) { CHECK(strcmp(lab, "SIDE MOUNT") == 0); continue; }
        if (j.hasTop) CHECK_MSG(j.topCls >= 0, "%s top width %.3f", g_parts[i].name, (double)j.topW);
        if (j.hasBot) CHECK_MSG(j.botCls >= 0, "%s bottom width %.3f", g_parts[i].name, (double)j.botW);
        if (j.hasTop && j.topCls >= 0) CHECK(fabsf(j.topW - part_class_width(j.topCls)) <= PSZ_TOL);
        if (j.hasBot && j.botCls >= 0) CHECK(fabsf(j.botW - part_class_width(j.botCls)) <= PSZ_TOL);
        checked++;
    }
    CHECK(checked > 40);
}

// Stackable parts of one class meet with equal widths: all joints of a class are within PSZ_TOL
// of each other, and a plain (one-class) part has the same top and bottom width.
TEST(partclass_one_class_meets_with_equal_widths) {
    float lo[PSZ_COUNT], hi[PSZ_COUNT];
    for (int c = 0; c < PSZ_COUNT; c++) { lo[c] = 99.0f; hi[c] = 0.0f; }
    for (int i = 0; i < P_COUNT; i++) {
        PartJoints j;
        if (!part_buildable(i)) continue;
        part_joints(i, &j);
        if (j.side) continue;
        if (j.hasTop && j.topCls >= 0) {
            if (j.topW < lo[j.topCls]) lo[j.topCls] = j.topW;
            if (j.topW > hi[j.topCls]) hi[j.topCls] = j.topW;
        }
        if (j.hasBot && j.botCls >= 0) {
            if (j.botW < lo[j.botCls]) lo[j.botCls] = j.botW;
            if (j.botW > hi[j.botCls]) hi[j.botCls] = j.botW;
        }
        if (j.hasTop && j.hasBot && j.topCls == j.botCls && g_parts[i].kind != PK_POD)
            CHECK_MSG(fabsf(j.topW - j.botW) <= PSZ_TOL, "%s top %.3f bottom %.3f", g_parts[i].name,
                      (double)j.topW, (double)j.botW);
    }
    for (int c = 0; c < PSZ_COUNT; c++) {
        CHECK_MSG(hi[c] > 0.0f, "class %d has no part", c);
        CHECK_MSG(hi[c] - lo[c] <= PSZ_TOL, "class %d joint widths %.3f .. %.3f", c, (double)lo[c],
                  (double)hi[c]);
    }
    // a tank's bottom meets a decoupler's top of the same class
    PartJoints t, d;
    part_joints(P_TANK_2x4, &t);
    part_joints(P_DECOUPLER_2, &d);
    CHECK(t.botCls == d.topCls && t.botCls >= 0);
    CHECK_NEAR(t.botW, d.topW, PSZ_TOL);
}

static void label_of(int def, const Part *p, char *out) { part_size_label(def, p, out, 40); }

// Names and descriptions say "Size 1", never "1m" / "Mini" (BUILD-2), and the size they say is the
// size the builder shows for the part.
static int has_metre(const char *s) {   // a digit straight before an 'm' that ends the word, or "N.N m"
    for (const char *q = s; *q; q++)
        if (q[0] >= '0' && q[0] <= '9' && q[1] == 'm' && (q[2] == 0 || q[2] == ' ')) return 1;
    return strstr(s, "Mini") != NULL || strstr(s, "mini ") != NULL;
}

TEST(partclass_names_use_size_wording) {
    int sized = 0;
    for (int i = 0; i < P_COUNT; i++) {
        const PartDef *d = &g_parts[i];
        if (!part_buildable(i)) continue;
        CHECK_MSG(!has_metre(d->name) && !has_metre(d->desc), "%s: %s", d->name, d->desc);
        CHECK_MSG(!strstr(d->desc, " m pod"), "%s: %s", d->name, d->desc);
        const char *n = strstr(d->name, "Size ");
        if (!n) continue;
        char badge[8], want[8];
        part_size_badge(i, badge, (int)sizeof badge);
        snprintf(want, sizeof want, "S%c", n[5]);
        CHECK_MSG(strcmp(badge, want) == 0, "%s has badge %s", d->name, badge);
        sized++;
    }
    CHECK_MSG(sized == 26, "%d names with a size", sized);
    CHECK(has_metre("Cone 1m") && has_metre("Mini Cone") && !has_metre("4 m ladder"));
    // saved designs keep the sprite name, which did not change
    CHECK(strcmp(g_parts[P_DECOUPLER_1].sprite, "decoupler_1") == 0 && strcmp(g_parts[P_NOSE_0].sprite, "nose_0") == 0);
}

TEST(partclass_labels) {
    char s[40];
    label_of(P_TANK_2x4, NULL, s);
    CHECK_MSG(strcmp(s, "(2 METERS)") == 0, "%s", s);
    label_of(P_TANK_1x2, NULL, s);
    CHECK_MSG(strcmp(s, "(1.2 METERS)") == 0, "%s", s);
    label_of(P_ADAPTER_21, NULL, s);
    CHECK_MSG(strcmp(s, "TOP SIZE 1 / BOTTOM SIZE 2") == 0, "%s", s);
    label_of(P_ADAPTER_10, NULL, s);
    CHECK_MSG(strcmp(s, "TOP SIZE 0 / BOTTOM SIZE 1") == 0, "%s", s);
    label_of(P_LIGHT_S, NULL, s);
    CHECK_MSG(strcmp(s, "SIDE MOUNT") == 0, "%s", s);
    Part p;
    memset(&p, 0, sizeof p);
    p.def = P_TANK_2x4;
    p.sizeW = 1.7f;
    label_of(P_TANK_2x4, &p, s);
    CHECK_MSG(strcmp(s, "1.7 x 4.0 m") == 0, "%s", s);
    p.sizeW = 3.0f;
    label_of(P_TANK_2x4, &p, s);
    CHECK_MSG(strcmp(s, "SIZE 3 (3 x 4.0 m)") == 0, "%s", s);
    p.sizeW = 0.0f;       // only the length was changed
    p.sizeH = 5.5f;
    label_of(P_TANK_2x4, &p, s);
    CHECK_MSG(strcmp(s, "SIZE 2 (2 x 5.5 m)") == 0, "%s", s);
    p.sizeH = 0.0f;       // not resized: the catalogue line
    label_of(P_TANK_2x4, &p, s);
    CHECK_MSG(strcmp(s, "(2 METERS)") == 0, "%s", s);
    for (int i = 0; i < P_COUNT; i++) {   // the part card shows 26 characters
        label_of(i, NULL, s);
        CHECK_MSG(strlen(s) <= 26, "%s: %s", g_parts[i].name, s);
    }
    char b[8];
    part_size_badge(P_ADAPTER_10, b, (int)sizeof b);
    CHECK_MSG(strcmp(b, "S0-1") == 0, "%s", b);
    part_size_badge(P_POD1, b, (int)sizeof b);   // a pod shows the size it sits on, not S0-1
    CHECK_MSG(strcmp(b, "S1") == 0, "%s", b);
    label_of(P_POD1, NULL, s);                   // the card keeps both joints
    CHECK_MSG(strcmp(s, "TOP SIZE 0 / BOTTOM SIZE 1") == 0, "%s", s);
    CHECK(strcmp(part_type_name(P_TANK_2x4), "FUEL TANK") == 0);
    CHECK(strcmp(part_type_name(P_POD1), "COMMAND POD") == 0);
    for (int i = 0; i < P_COUNT; i++)   // every part has a type, short enough for the card line
        CHECK_MSG(strcmp(part_type_name(i), "PART") != 0 && strlen(part_type_name(i)) <= 16, "%s", g_parts[i].name);
    part_size_badge(P_LIGHT_S, b, (int)sizeof b);
    CHECK(strcmp(b, "SIDE") == 0);
}

// An adapter's name gives its two sizes in the same order as the picker's tag: top, then bottom (ASK-A9).
TEST(partclass_adapter_name_matches_badge) {
    int adapters = 0;
    for (int i = 0; i < P_COUNT; i++) {
        const PartDef *d = &g_parts[i];
        if (d->kind != PK_ADAPTER) continue;
        char badge[8];
        part_size_badge(i, badge, (int)sizeof badge);
        const char *sizes = strrchr(d->name, ' ');   // "Adapter 1-2" -> "1-2"
        CHECK_MSG(sizes && badge[0] == 'S' && strcmp(badge + 1, sizes + 1) == 0, "%s has badge %s", d->name, badge);
        adapters++;
    }
    CHECK_MSG(adapters == 8, "%d adapters", adapters);
}

// The list is sorted by class within each category; the same parts as before are still in it.
TEST(partclass_list_sorted_by_class) {
    int total = 0, built = 0;
    for (int i = 0; i < P_COUNT; i++) built += part_buildable(i) ? 1 : 0;
    bl_set_legacy(1);   // lane-b2: the LEGACY tab lists its parts only while the debug menu is on
    for (int c = 0; c < CAT_COUNT; c++) {
        int ids[P_COUNT];
        int n = bl_cat_parts(c, ids, P_COUNT);
        total += n;
        for (int k = 1; k < n; k++)
            CHECK_MSG(part_size_rank(ids[k - 1]) <= part_size_rank(ids[k]), "cat %d: %s then %s", c,
                      g_parts[ids[k - 1]].name, g_parts[ids[k]].name);
    }
    bl_set_legacy(0);
    CHECK(total == built);
    // saved designs store ids: sorting is display only, the table itself is untouched
    CHECK(P_TANK_3x8 == 13 && P_ENG_GOLIATH == 18 && P_ADAPTER_32 == 24);
}

// A lamp (tiny) on a big tank: the lamp wins on the lamp, even a few px off at any zoom; a miss is -1.
TEST(pick_min_small_parts_win) {
    static Craft bp;
    blueprint_clear(&bp);
    int pod = blueprint_place_root(&bp, P_POD1);
    int t = blueprint_attach(&bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    int lamp = blueprint_attach(&bp, P_LIGHT_S, t, ATT_SIDE_R, 0.0f, 0);
    CHECK(pod == 0 && t == 1 && lamp >= 0);
    const Part *L = &bp.parts[lamp];
    float half = 5.0f / 4.0f;   // 5 px at zoom 4 px/m = 1.25 m, far bigger than the lamp
    CHECK(blueprint_pick_min(&bp, L->x, L->y, half) == lamp);
    CHECK(blueprint_pick_min(&bp, L->x + 0.6f * half, L->y - 0.6f * half, half) == lamp);
    CHECK(blueprint_pick_min(&bp, bp.parts[t].x, bp.parts[t].y, 0.25f) == t);   // zoomed in: the tank's middle
    CHECK(blueprint_pick_min(&bp, 50.0f, 50.0f, half) == -1);
    // at huge zoom (1 px = 1 cm) the lamp's own box still counts and wins on the lamp
    CHECK(blueprint_pick_min(&bp, L->x, L->y, 0.05f) == lamp);
    // the plain exact pick is what the old builder used: a tiny lamp is hit-or-miss there
    CHECK(blueprint_pick_min(&bp, L->x + part_w(L), L->y, half) == lamp);
}

// Fairing halves (shells) come last: a part inside the fairing wins over the shell, a point
// that only the shell covers still picks the shell.
TEST(pick_min_shell_last) {
    static Craft bp;
    blueprint_clear(&bp);
    int probe = blueprint_place_root(&bp, P_PROBE);
    int base = blueprint_attach(&bp, P_FAIRING_2, probe, ATT_TOP, 0.0f, 0);
    int pay = blueprint_attach(&bp, P_TANK_1x1, base, ATT_TOP, 0.0f, 0);
    int sh = blueprint_attach(&bp, P_FAIRING_SHELL, base, ATT_SIDE_L, 0.0f, 1);
    CHECK(base >= 0 && pay >= 0 && sh >= 0);
    if (sh < 0) return;
    const Part *S = &bp.parts[sh], *Y = &bp.parts[pay];
    CHECK(blueprint_pick_min(&bp, Y->x, Y->y, 0.05f) == pay);   // the payload, not the shell around it
    CHECK(blueprint_pick_min(&bp, Y->x, Y->y, 3.0f) == pay);   // zoomed far out both boxes inflate equal: shell still last
    float qx = S->x - part_w(S) * 0.45f, qy = S->y;             // shell box only
    int hit = -2;
    if (fabsf(qx - Y->x) > part_w(Y) * 0.5f + 0.1f) hit = blueprint_pick_min(&bp, qx, qy, 0.05f);
    CHECK_MSG(hit == sh, "shell-only point picked %d (want %d)", hit, sh);
}

// An adapter sorts by its larger end: 1-Mini with size 1, 2-1 with size 2, 3-2 with size 3.
TEST(partclass_adapter_rank_is_larger_end) {
    CHECK(part_size_rank(P_ADAPTER_10) == 1);
    CHECK(part_size_rank(P_ADAPTER_21) == 2);
    CHECK(part_size_rank(P_ADAPTER_32) == 3);
    CHECK(part_size_rank(P_ADAPTER_31) == 3);
    CHECK(part_size_rank(P_TANK_2x4) == 2 && part_size_rank(P_LIGHT_S) == PSZ_SIDE);
}

TEST(grid_gesture_scroll_or_pull) {
    CHECK(bl_grid_gesture(0, 0) == BLG_UNDECIDED);
    CHECK(bl_grid_gesture(3, -3) == BLG_UNDECIDED);
    CHECK(bl_grid_gesture(0, 12) == BLG_SCROLL);
    CHECK(bl_grid_gesture(2, -20) == BLG_SCROLL);
    CHECK(bl_grid_gesture(15, 3) == BLG_PULL);
    CHECK(bl_grid_gesture(-15, -4) == BLG_PULL);
}

// Letting a part go over the list deletes it with symmetry on too: both lamps go, the rest stays.
TEST(delete_with_symmetry_removes_both_sides) {
    static Craft bp, held;
    blueprint_clear(&bp);
    int pod = blueprint_place_root(&bp, P_POD1);
    int t = blueprint_attach(&bp, P_TANK_2x4, pod, ATT_BOTTOM, 0.0f, 0);
    int lamp = blueprint_attach(&bp, P_LIGHT_S, t, ATT_SIDE_R, 0.0f, 1);
    CHECK(lamp >= 0);
    int lamps = 0;
    for (int i = 0; i < bp.nparts; i++) lamps += bp.parts[i].def == P_LIGHT_S;
    CHECK(lamps == 2);
    int map[CRAFT_MAX_PARTS];
    CHECK(bpe_detach(&bp, lamp, 1, &held, map) == 2);
    lamps = 0;
    for (int i = 0; i < bp.nparts; i++) lamps += bp.parts[i].def == P_LIGHT_S;
    CHECK(lamps == 0 && bp.nparts == 2);
}

// part_size_normalise cuts a stored size to what the builder can make; a catalogue size (0) and an
// in-range size are left alone, and a part that cannot be resized is not touched.
TEST(partclass_size_normalise_clamps_a_tank) {
    Part p;
    memset(&p, 0, sizeof p);
    p.def = P_TANK_2x4;
    p.sizeW = 9.0f;
    p.sizeH = 40.0f;
    part_size_normalise(&p);
    CHECK_NEAR(p.sizeW, 3.0, 1e-6);
    CHECK_NEAR(p.sizeH, TANK_LEN_MAX, 1e-6);
    p.sizeW = 0.1f;
    p.sizeH = 0.1f;
    part_size_normalise(&p);
    CHECK_NEAR(p.sizeW, 0.6, 1e-6);
    CHECK_NEAR(p.sizeH, TANK_LEN_MIN, 1e-6);
    p.sizeW = 1.2f;
    p.sizeH = 6.5f;
    part_size_normalise(&p);
    CHECK(p.sizeW == 1.2f && p.sizeH == 6.5f);
    p.sizeW = 0.0f;
    p.sizeH = 0.0f;
    part_size_normalise(&p);
    CHECK(p.sizeW == 0.0f && p.sizeH == 0.0f);   // 0 = catalogue, stays 0
    p.def = P_POD1;
    p.sizeW = 9.0f;
    part_size_normalise(&p);
    CHECK(p.sizeW == 9.0f);
}
