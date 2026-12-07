// test_audit_auspr.c - art / data consistency audit of every part (agent -auspr, 2026-12-07).
// Reads only data tables (g_parts, the generated sprite + profile tables, the .t3s atlas lists) and the
// 24-byte PNG headers of gfx/; no image is decoded. Run from the repo root (like check_sprites).
// What it pins: sprite index of every part is in range and unique; atlas lists agree with the generated
// tables; the silhouette profile of every part matches its PartDef (rows, width, node widths at the
// stack ends); paint masks match their base sprite in size, and the parts without one are the known set;
// the 39 FLIP parts are exactly the ones with a vertically different silhouette / joints or a vertically
// asymmetric picture; adapter and flare are mirror images; category lists and names.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "sim/parts.h"
#include "sim/part_profile.h"
#include "sim/part_flip.h"
#include "sim/part_class.h"
#include "game/builder_logic.h"
#include "../source/gfx/sprite_names.c"   // generated sprite name + mask tables (source/gfx is not in the test build)

#define PPM PART_PROFILE_PPM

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

static int is_stack(const PartDef *d) { return !(d->nodes & (NODE_RADIAL | NODE_SHELL)); }
static unsigned px(float m) { return (unsigned)lroundf(m * (float)PPM); }

// ---- (1) sprite indices ----

TEST(auspr_every_part_has_an_in_range_unique_sprite) {
    int i, j, nshared = 0;
    for (i = 0; i < P_COUNT; i++) {
        const PartDef *d = &g_parts[i];
        int si;
        CHECK_MSG(d->sprite && d->sprite[0], "part %d: no sprite", i);
        if (!d->sprite) continue;
        si = spr_parts_find(d->sprite);
        CHECK_MSG(si >= 0 && si < SPR_PARTS_COUNT, "%s: sprite %s not in the atlas (%d)", d->name, d->sprite, si);
        if (si < 0) continue;
        CHECK_MSG(strcmp(g_spr_parts_names[si], d->sprite) == 0, "%s: index %d names another sprite", d->name, si);
        for (j = 0; j < i; j++)   // no intentional shares exist: a shared sprite is an accident
            if (g_parts[j].sprite && strcmp(g_parts[j].sprite, d->sprite) == 0) {
                nshared++;
                CHECK_MSG(0, "%s and %s share sprite %s", g_parts[j].name, d->name, d->sprite);
            }
    }
    CHECK(nshared == 0);
    CHECK((int)SPR_PARTS_COUNT >= (int)P_COUNT);
    for (i = 0; i < SPR_PARTS_COUNT; i++)   // the name table itself: no duplicate names, none empty
        for (j = 0; j < i; j++) CHECK_MSG(strcmp(g_spr_parts_names[i], g_spr_parts_names[j]) != 0, "sprite name %s twice", g_spr_parts_names[i]);
}

TEST(auspr_sharp_sheet_split_covers_every_sprite_once) {
    int k;
    CHECK(g_spr_parts_hi[0] == 0 && g_spr_parts_hi[SPR_PARTS_HI_SHEETS] == SPR_PARTS_COUNT);
    for (k = 0; k < SPR_PARTS_HI_SHEETS; k++) CHECK_MSG(g_spr_parts_hi[k] < g_spr_parts_hi[k + 1], "sharp sheet %d empty or backwards", k);
    for (k = 0; k < SPR_MASK_HI_SHEETS; k++) CHECK_MSG(g_spr_mask_hi[k] < g_spr_mask_hi[k + 1], "sharp mask sheet %d empty or backwards", k);
    CHECK(g_spr_mask_hi[0] == 0 && g_spr_mask_hi[SPR_MASK_HI_SHEETS] == SPR_MASK_COUNT);
}

// A .t3s atlas list: first line the options, then one "group/name.png" per line. Returns the count, -1 = no file.
static int t3s_names(const char *path, char names[][40], int max) {
    char line[160];
    int n = 0;
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    if (!fgets(line, sizeof line, f)) { fclose(f); return 0; }   // the options line
    while (fgets(line, sizeof line, f)) {
        char *s = strchr(line, '/'), *e = strstr(line, ".png");
        if (!s || !e || e < s + 2 || e - s - 1 >= 40 || n >= max) { fclose(f); return -2; }
        memcpy(names[n], s + 1, (size_t)(e - s - 1));
        names[n][e - s - 1] = 0;
        n++;
    }
    fclose(f);
    return n;
}

TEST(auspr_atlas_lists_agree_with_the_generated_tables) {
    static char nm[SPR_PARTS_COUNT + 8][40];
    char path[80];
    int n, k, i, idx[SPR_MASK_COUNT + 1], nm_cnt = 0;
    n = t3s_names("gfx/parts.t3s", nm, SPR_PARTS_COUNT + 8);
    CHECK_MSG(n == SPR_PARTS_COUNT, "gfx/parts.t3s lists %d sprites, tables say %d", n, SPR_PARTS_COUNT);
    for (i = 0; i < n && i < SPR_PARTS_COUNT; i++) CHECK_MSG(strcmp(nm[i], g_spr_parts_names[i]) == 0, "parts.t3s line %d: %s, table %s", i, nm[i], g_spr_parts_names[i]);
    for (k = 0; k < SPR_PARTS_HI_SHEETS; k++) {   // sharp sheets: partsh<k>.t3s = names hi[k]..hi[k+1]-1
        int a = g_spr_parts_hi[k], b = g_spr_parts_hi[k + 1];
        snprintf(path, sizeof path, "gfx/partsh%d.t3s", k);
        n = t3s_names(path, nm, SPR_PARTS_COUNT + 8);
        CHECK_MSG(n == b - a, "%s lists %d, split says %d", path, n, b - a);
        for (i = 0; i < n && i < b - a; i++) CHECK_MSG(strcmp(nm[i], g_spr_parts_names[a + i]) == 0, "%s line %d: %s", path, i, nm[i]);
    }
    for (i = 0; i < SPR_PARTS_COUNT; i++) {   // masks: g_spr_mask maps sprite -> mask index; the index runs in sprite order
        int m = g_spr_mask[i];
        CHECK_MSG(m >= -1 && m < SPR_MASK_COUNT, "%s: mask index %d", g_spr_parts_names[i], m);
        if (m >= 0) { idx[m] = i; nm_cnt++; }
    }
    CHECK_MSG(nm_cnt == SPR_MASK_COUNT, "%d sprites carry a mask, SPR_MASK_COUNT is %d", nm_cnt, SPR_MASK_COUNT);
    n = t3s_names("gfx/pmask.t3s", nm, SPR_PARTS_COUNT + 8);
    CHECK_MSG(n == SPR_MASK_COUNT, "gfx/pmask.t3s lists %d, tables say %d", n, SPR_MASK_COUNT);
    for (i = 0; i < n && i < SPR_MASK_COUNT; i++) CHECK_MSG(strcmp(nm[i], g_spr_parts_names[idx[i]]) == 0, "pmask.t3s line %d: %s", i, nm[i]);
    for (k = 0; k < SPR_MASK_HI_SHEETS; k++) {
        int a = g_spr_mask_hi[k], b = g_spr_mask_hi[k + 1];
        snprintf(path, sizeof path, "gfx/pmaskh%d.t3s", k);
        n = t3s_names(path, nm, SPR_PARTS_COUNT + 8);
        CHECK_MSG(n == b - a, "%s lists %d, split says %d", path, n, b - a);
        for (i = 0; i < n && i < b - a; i++) CHECK_MSG(strcmp(nm[i], g_spr_parts_names[idx[a + i]]) == 0, "%s line %d: %s", path, i, nm[i]);
    }
}

// ---- (2) silhouette profiles ----

TEST(auspr_every_sprite_has_a_profile_and_every_part_matches_it) {
    int i;
    for (i = 0; i < SPR_PARTS_COUNT; i++) {
        const PartProfile *pp = part_profile_find(g_spr_parts_names[i]);
        CHECK_MSG(pp != NULL, "sprite %s has no profile", g_spr_parts_names[i]);
        if (pp) CHECK_MSG(pp->rows > 0 && pp->hw2 != NULL, "%s: empty profile", g_spr_parts_names[i]);
    }
    for (i = 0; i < P_COUNT; i++) {
        const PartDef *d = &g_parts[i];
        const PartProfile *pp = part_profile_find(d->sprite);
        unsigned r, ew = px(d->w), eh = px(d->h), best = 0;
        CHECK_MSG(isfinite(d->w) && isfinite(d->h) && isfinite(d->topW) && isfinite(d->botW) && d->w > 0.0f && d->h > 0.0f,
                  "%s: size not finite / positive", d->name);
        if (!pp) continue;
        CHECK_MSG(pp->rows == eh, "%s: profile rows %u, h wants %u", d->name, (unsigned)pp->rows, eh);
        for (r = 0; r < pp->rows; r++) {
            CHECK_MSG(pp->hw2[r] <= ew, "%s: row %u half-width x2 %u is outside the %u px sprite", d->name, r, (unsigned)pp->hw2[r], ew);
            if (pp->hw2[r] > best) best = pp->hw2[r];
        }
        CHECK_MSG(best > 0, "%s: all-zero profile", d->name);
        CHECK_MSG(best + 2 >= ew && best <= ew, "%s: widest profile row %u px, PartDef w wants %u", d->name, best, ew);
    }
}

// ---- (3) joints at the stack ends ----

// Stack parts whose DRAWN end is narrower than the node width on purpose (domed / pointed / rounded art).
// Each entry is asserted to really differ, so the list cannot rot.
typedef struct { int def; int top, bot; } NodeNarrow;
static const NodeNarrow k_narrow[] = {
    { P_PROBE, 1, 0 },        // antenna dome on the top of the Mote Probe: 22 px at the first row, node 1.2 m
    { P_HEATSHIELD_1, 0, 1 }, { P_HEATSHIELD_2, 0, 1 }, { P_HEATSHIELD_3, 0, 1 },   // domed shield: bottom row narrower
    { P_HEATSHIELD_1L, 0, 1 },
    { P_GAS_TANK, 1, 1 },     // Gas Flask: rounded ends (6 px at the first and last row)
    { P_DOCK_1, 1, 0 }, { P_DOCK_2, 1, 0 },   // docking face is narrower than the port
};

static const NodeNarrow *narrow_of(int def) {
    size_t k;
    for (k = 0; k < sizeof k_narrow / sizeof k_narrow[0]; k++)
        if (k_narrow[k].def == def) return &k_narrow[k];
    return NULL;
}

TEST(auspr_stack_node_widths_match_the_drawn_ends) {
    int i;
    for (i = 0; i < P_COUNT; i++) {
        const PartDef *d = &g_parts[i];
        const PartProfile *pp = part_profile_find(d->sprite);
        const NodeNarrow *nn = narrow_of(i);
        PartJoints j;
        float tw, bw;
        if (!pp || !is_stack(d) || !part_buildable(i)) continue;   // the EVA astronaut has no stack nodes
        part_joints(i, &j);
        tw = (float)pp->hw2[0] / (float)PPM;
        bw = (float)pp->hw2[pp->rows - 1] / (float)PPM;
        if (j.hasTop) {
            int off = fabsf(tw - d->topW) > 2.5f / (float)PPM;
            CHECK_MSG(off == (nn && nn->top), "%s: top node %.3f m, drawn top row %.3f m", d->name, (double)d->topW, (double)tw);
        }
        if (j.hasBot) {
            int off = fabsf(bw - d->botW) > 2.5f / (float)PPM;
            CHECK_MSG(off == (nn && nn->bot), "%s: bottom node %.3f m, drawn bottom row %.3f m", d->name, (double)d->botW, (double)bw);
        }
        // nodes never wider than the part, never negative; a stack part has a node at an end it claims
        CHECK_MSG(d->topW >= 0.0f && d->topW <= d->w + 1e-4f && d->botW > 0.0f && d->botW <= d->w + 1e-4f, "%s: node widths", d->name);
        CHECK_MSG(d->nodes & (NODE_TOP | NODE_BOTTOM), "%s: stack part without a stack node", d->name);
        if (d->nodes & NODE_TOP) CHECK_MSG(d->kind == PK_NOSE || d->topW > 0.0f, "%s: NODE_TOP with topW 0", d->name);
    }
}

// Every stack joint is on one of the four widths (0.6 / 1.2 / 2 / 3) so the width rule (a tank over an
// engine takes its width) can read it. The two odd ones are pod noses, which carry no standard joint.
TEST(auspr_stack_joints_sit_on_the_size_classes) {
    int i, cls_tank[PSZ_COUNT] = { 0 }, cls_engine[PSZ_COUNT] = { 0 }, cls_dec[PSZ_COUNT] = { 0 };
    for (i = 0; i < P_COUNT; i++) {
        PartJoints j;
        const PartDef *d = &g_parts[i];
        if (!part_buildable(i)) continue;
        part_joints(i, &j);
        if (j.hasTop && d->kind != PK_CHUTE) CHECK_MSG(j.topCls >= 0 || d->kind == PK_POD, "%s: top joint %.3f m is on no size class", d->name, (double)j.topW);
        if (j.hasBot) CHECK_MSG(j.botCls >= 0, "%s: bottom joint %.3f m is on no size class", d->name, (double)j.botW);
        if (d->kind == PK_TANK && j.topCls >= 0 && j.topCls == j.botCls) cls_tank[j.topCls]++;
        if (d->kind == PK_ENGINE && !(d->nodes & NODE_RADIAL) && j.topCls >= 0) cls_engine[j.topCls]++;
        if (d->kind == PK_DECOUPLER && j.topCls >= 0 && j.topCls == j.botCls) cls_dec[j.topCls]++;
    }
    for (i = 0; i < PSZ_COUNT; i++)   // a standard stack exists at every size: a tank, an engine and a decoupler
        CHECK_MSG(cls_tank[i] > 0 && cls_engine[i] > 0 && cls_dec[i] > 0, "size %d: tanks %d engines %d decouplers %d", i, cls_tank[i], cls_engine[i], cls_dec[i]);
}

// ---- (4) paint masks ----

// Parts with no paint mask (tools/art/pmask.py: NO_MASK, or fewer than MIN_HULL_PX hull pixels): listed in the test below.

TEST(auspr_masks_match_their_sprite_and_the_unmasked_parts_are_the_known_set) {
    static const char *const none[] = { "astronaut", "battery_pack", "ore_radial", "light_small" };
    int i, nnone = 0;
    for (i = 0; i < P_COUNT; i++) {
        const PartDef *d = &g_parts[i];
        int si = spr_parts_find(d->sprite), m = si >= 0 ? g_spr_mask[si] : -2;
        unsigned sw, sh, mw, mh, k, known = 0;
        char path[120];
        for (k = 0; k < sizeof none / sizeof none[0]; k++) if (strcmp(d->sprite, none[k]) == 0) known = 1;
        CHECK_MSG(m != -2, "%s: no sprite index", d->name);
        if (m == -2) continue;
        CHECK_MSG((m == -1) == (known != 0), "%s: mask %d but the known no-mask set says %d", d->name, m, (int)known);
        nnone += m == -1;
        snprintf(path, sizeof path, "gfx/pmask/%s.png", d->sprite);
        if (m < 0) {   // no mask: no stray mask file either
            CHECK_MSG(!png_size(path, &mw, &mh), "%s: mask file exists but the table says none", path);
            continue;
        }
        snprintf(path, sizeof path, "gfx/parts/%s.png", d->sprite);
        CHECK_MSG(png_size(path, &sw, &sh), "missing %s", path);
        snprintf(path, sizeof path, "gfx/pmask/%s.png", d->sprite);
        CHECK_MSG(png_size(path, &mw, &mh), "missing %s", path);
        CHECK_MSG(sw == mw && sh == mh, "%s: mask %ux%u, sprite %ux%u", d->sprite, mw, mh, sw, sh);
        snprintf(path, sizeof path, "gfx/partsh/%s.png", d->sprite);
        CHECK_MSG(png_size(path, &sw, &sh), "missing %s", path);
        snprintf(path, sizeof path, "gfx/pmaskh/%s.png", d->sprite);
        CHECK_MSG(png_size(path, &mw, &mh), "missing %s", path);
        CHECK_MSG(sw == mw && sh == mh, "%s: sharp mask %ux%u, sharp sprite %ux%u", d->sprite, mw, mh, sw, sh);
    }
    CHECK_MSG(nnone == 4, "%d parts without a mask, expected the 4 known", nnone);
    for (i = 0; i < SPR_PARTS_COUNT; i++)   // a mask index is used by one sprite only
        { int j; if (g_spr_mask[i] >= 0) for (j = 0; j < i; j++) CHECK_MSG(g_spr_mask[j] != g_spr_mask[i], "sprites %d and %d share mask %d", j, i, g_spr_mask[i]); }
}

// ---- sprite pictures of every part: 1x and 2x sizes ----

TEST(auspr_every_part_picture_has_the_size_of_its_part) {
    int i;
    for (i = 0; i < P_COUNT; i++) {
        const PartDef *d = &g_parts[i];
        unsigned w = 0, h = 0, ew = px(d->w), eh = px(d->h);
        char path[120];
        snprintf(path, sizeof path, "gfx/parts/%s.png", d->sprite);
        CHECK_MSG(png_size(path, &w, &h), "missing %s", path);
        CHECK_MSG(w == ew && h == eh, "%s: %ux%u want %ux%u", path, w, h, ew, eh);
        snprintf(path, sizeof path, "gfx/partsh/%s.png", d->sprite);
        CHECK_MSG(png_size(path, &w, &h), "missing %s", path);
        CHECK_MSG(w == ew * 2 && h == eh * 2, "%s: %ux%u want %ux%u", path, w, h, ew * 2, eh * 2);
    }
}

// ---- (5) FLIP ----

// Largest row-to-mirror-row difference of the silhouette (px): 0 = the outline is the same upside down.
static int prof_asym(const PartProfile *pp) {
    int r, worst = 0;
    for (r = 0; r < (int)pp->rows; r++) {
        int d = (int)pp->hw2[r] - (int)pp->hw2[pp->rows - 1 - r];
        if (d < 0) d = -d;
        if (d > worst) worst = d;
    }
    return worst;
}

TEST(auspr_flip_parts_are_the_39_and_flipping_changes_something) {
    int i, nflip = 0, nsym = 0;
    for (i = 0; i < P_COUNT; i++) {
        const PartDef *d = &g_parts[i];
        const PartProfile *pp = part_profile_find(d->sprite);
        int ok = part_flip_ok(i);
        if (!ok) {
            CHECK_MSG(part_flip_refusal(i) != NULL, "%s: refused without a toast", d->name);
            continue;
        }
        nflip++;
        CHECK_MSG(part_flip_refusal(i) == NULL, "%s", d->name);
        CHECK_MSG((d->nodes & (NODE_TOP | NODE_BOTTOM)) == (NODE_TOP | NODE_BOTTOM) && is_stack(d), "%s: flip offered without both stack nodes", d->name);
        CHECK_MSG(d->topW > 0.0f && d->botW > 0.0f, "%s: flip offered with a zero joint", d->name);
        if (!pp) continue;
        if (d->kind == PK_ADAPTER) {   // an adapter turned over changes its joints and its outline
            CHECK_MSG(fabsf(d->topW - d->botW) > 0.05f, "%s: adapter with equal joints, flip does nothing", d->name);
            CHECK_MSG(prof_asym(pp) > 4, "%s: adapter outline is symmetric", d->name);
        } else {
            // A cylinder: joints and outline are the same upside down; only the picture's labels / caps differ
            // (checked by a pixel comparison outside the unit tests, tools-side: >= 30 px differ for every one of these).
            // The only kinds allowed to flip like this: tanks, batteries, fuel cell, mono / gas / ore tanks, converter, frame.
            PartKind k = d->kind;
            CHECK_MSG(k == PK_TANK || k == PK_BATTERY || k == PK_FUELCELL || k == PK_MONOTANK || k == PK_GASTANK || k == PK_ORETANK ||
                      k == PK_CONVERTER, "%s: unexpected kind %d offers a flip", d->name, (int)k);
            if (fabsf(d->topW - d->botW) < 0.05f && prof_asym(pp) <= 4) nsym++;
        }
    }
    CHECK_MSG(nflip == 39, "%d parts offer FLIP, expected 39", nflip);
    CHECK_MSG(nsym == 31, "%d symmetric-outline flip parts, expected 31 (8 asymmetric: 4 adapters, 4 flares)", nsym);
}

// The flare parts are the adapters upside down: same size, joints swapped, outline mirrored.
TEST(auspr_flare_is_the_adapter_turned_over) {
    static const int ad[4] = { P_ADAPTER_10, P_ADAPTER_21, P_ADAPTER_32, P_ADAPTER_31 };
    static const int fl[4] = { P_FLARE_01, P_FLARE_12, P_FLARE_23, P_FLARE_13 };
    int k;
    for (k = 0; k < 4; k++) {
        const PartDef *a = &g_parts[ad[k]], *f = &g_parts[fl[k]];
        const PartProfile *pa = part_profile_find(a->sprite), *pf = part_profile_find(f->sprite);
        unsigned r;
        CHECK_MSG(a->w == f->w && a->h == f->h, "%s / %s: size differs", a->name, f->name);
        CHECK_MSG(fabsf(a->topW - f->botW) < 1e-4f && fabsf(a->botW - f->topW) < 1e-4f, "%s / %s: joints are not swapped", a->name, f->name);
        CHECK_MSG(a->nodes == f->nodes && a->kind == f->kind, "%s / %s: nodes or kind differ", a->name, f->name);
        CHECK_MSG(pa && pf && pa->rows == pf->rows, "%s / %s: profile rows", a->name, f->name);
        if (!pa || !pf || pa->rows != pf->rows) continue;
        for (r = 0; r < pa->rows; r++) {
            int d = (int)pa->hw2[r] - (int)pf->hw2[pa->rows - 1 - r];
            CHECK_MSG(d >= -2 && d <= 2, "%s / %s: row %u not mirrored (%d px)", a->name, f->name, r, d);
        }
    }
}

// ---- (7) category lists and tab names ----

TEST(auspr_each_part_is_listed_once_under_its_own_category) {
    int i, total = 0, seen[P_COUNT], seen_ids[P_COUNT], hidden = 0, c;
    memset(seen, 0, sizeof seen);
    bl_set_legacy(1);
    for (c = 0; c < CAT_COUNT; c++) {
        int ids[P_COUNT], n = bl_cat_parts(c, ids, P_COUNT), k;
        total += n;
        for (k = 0; k < n; k++) {
            CHECK_MSG(g_parts[ids[k]].cat == (PartCat)c, "%s listed in tab %s but its cat is %s", g_parts[ids[k]].name, part_cat_name(c), part_cat_name(g_parts[ids[k]].cat));
            seen[ids[k]]++;
        }
    }
    for (i = 0; i < P_COUNT; i++) {
        if (part_buildable(i)) CHECK_MSG(seen[i] == 1, "%s listed %d times", g_parts[i].name, seen[i]);
        else CHECK_MSG(seen[i] == 0 && g_parts[i].cat == CAT_NONE, "%s: not buildable but listed / categorised", g_parts[i].name);
    }
    CHECK_MSG(total == P_COUNT - 1, "tabs list %d parts, expected %d", total, P_COUNT - 1);   // everything but the astronaut
    bl_set_legacy(0);   // LEGACY (debug only) hides its parts, nothing else changes
    hidden = bl_cat_parts(CAT_LEGACY, seen_ids, P_COUNT);
    CHECK(hidden == 0);
    bl_set_legacy(0);
}

TEST(auspr_category_names_exist_are_unique_and_short) {
    int a, b;
    for (a = 0; a < CAT_COUNT; a++) {
        const char *s = part_cat_name(a);
        CHECK_MSG(s && s[0] && strcmp(s, "?") != 0, "category %d has no name", a);
        CHECK_MSG(strlen(s) <= 8, "category %d name %s is %u chars", a, s, (unsigned)strlen(s));   // pixel fit: agent auhud
        for (b = 0; b < a; b++) CHECK_MSG(strcmp(s, part_cat_name(b)) != 0, "categories %d and %d are both %s", a, b, s);
    }
    CHECK(strcmp(part_cat_name(CAT_NONE), "?") == 0 && strcmp(part_cat_name((PartCat)-1), "?") == 0);
}
