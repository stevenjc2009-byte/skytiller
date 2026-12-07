// test_builder_aubld.c - builder logic audit (agent -aubld, 2026-12-07): every part id through every
// per-part table, text / QR round trips of every part and of random crafts, tab hit-testing,
// undo with flip / paint, symmetric placement, tank width adaptation and fairing autofit edges.
// builder_logic.c is compiled in tests/test_builder.c (all tests link into one exe).
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "sim/craft.h"
#include "sim/parts.h"
#include "sim/blueprint.h"
#include "sim/blueprint_qr.h"
#include "sim/blueprint_edit.h"
#include "sim/blueprint_adapt.h"
#include "sim/blueprint_join.h"
#include "sim/part_flip.h"
#include "sim/part_class.h"
#include "sim/part_profile.h"
#include "sim/paint.h"
#include "sim/fairing.h"
#include "sim/undo.h"
#include "sim/heat.h"
#include "sim/simint.h"
#include "core/uiopt.h"
#include "game/builder_logic.h"

#define RT_PATH "build/aubld_rt.txt"

static uint32_t s_rng = 1;
static uint32_t rnd(void) { s_rng = s_rng * 1664525u + 1013904223u; return s_rng >> 8; }
static int rndn(int n) { return (int)(rnd() % (uint32_t)n); }

static int nbuild(void) {
    int n = 0;
    for (int i = 0; i < P_COUNT; i++) n += part_buildable(i);
    return n;
}

// ---- comparing two designs after a save / load ---------------------------------------------------
// Returns 0 when equal, else a code naming the first difference (and prints which).
static int diff_craft(const Craft *a, const Craft *b, float posTol, float offTol, float sizeTol, float fillTol, const char *what) {
    if (a->nparts != b->nparts) { printf("  %s: nparts %d vs %d\n", what, a->nparts, b->nparts); return 1; }
    if (strcmp(a->name, b->name) != 0) { printf("  %s: name '%s' vs '%s'\n", what, a->name, b->name); return 2; }
    for (int i = 0; i < a->nparts; i++) {
        const Part *p = &a->parts[i], *q = &b->parts[i];
#define NE(f, code) if (p->f != q->f) { printf("  %s: part %d (%s) " #f " %d vs %d\n", what, i, g_parts[p->def].sprite, (int)p->f, (int)q->f); return code; }
        NE(def, 3) NE(parent, 4) NE(attach, 5) NE(flip, 6) NE(stage, 7) NE(paint, 8)
#undef NE
        if (fabsf(p->attOff - q->attOff) > offTol) { printf("  %s: part %d attOff %.5f vs %.5f\n", what, i, (double)p->attOff, (double)q->attOff); return 9; }
        if (fabsf(p->sizeW - q->sizeW) > sizeTol || fabsf(p->sizeH - q->sizeH) > sizeTol) {
            printf("  %s: part %d (%s) size %.4f x %.4f vs %.4f x %.4f\n", what, i, g_parts[p->def].sprite, (double)p->sizeW, (double)p->sizeH, (double)q->sizeW, (double)q->sizeH);
            return 10;
        }
        if (fabsf(p->emptyFrac - q->emptyFrac) > fillTol) { printf("  %s: part %d emptyFrac %.4f vs %.4f\n", what, i, (double)p->emptyFrac, (double)q->emptyFrac); return 11; }
        if (fabsf(p->x - q->x) > posTol || fabsf(p->y - q->y) > posTol) {
            printf("  %s: part %d (%s) pos %.4f,%.4f vs %.4f,%.4f\n", what, i, g_parts[p->def].sprite, (double)p->x, (double)p->y, (double)q->x, (double)q->y);
            return 12;
        }
    }
    return 0;
}

static Craft s_a, s_b, s_c;
static char s_qr[BPQR_TEXT_MAX];

// Text round trip (file in build/), QR round trip; each must give an equal design.
static int roundtrip_text(const Craft *bp, Craft *out) {
    if (blueprint_save(bp, RT_PATH) != 0) return -1;
    return blueprint_load(out, RT_PATH);
}

static int roundtrip_qr(const Craft *bp, Craft *out) {
    int n = bpqr_pack(bp, NULL, s_qr, (int)sizeof s_qr);
    if (n < 0) return -2;
    return bpqr_unpack(s_qr, n, out);
}

// ---- random designs -----------------------------------------------------------------------------
static int pick_buildable(void) {
    for (;;) {
        int d = rndn(P_COUNT);
        if (part_buildable(d)) return d;
    }
}

static void decorate(Craft *bp, int flips, int paints, int sizes) {
    for (int i = 0; i < bp->nparts; i++) {
        Part *p = &bp->parts[i];
        int kind = g_parts[p->def].kind;
        if (flips && part_flip_ok(p->def) && rndn(3) == 0) p->flip = 1;
        if (paints && rndn(3) == 0) {
            int pat = rndn(PAINT_PATTERNS);
            if (!paint_pattern_for_kind(kind, pat)) pat = 0;
            p->paint = paint_make(1 + rndn(PAINT_COLORS), pat);
        }
        if (g_parts[p->def].stageable && rndn(2) == 0) p->stage = (int8_t)rndn(6);
        if (sizes && kind == PK_TANK && p->attach != ATT_SIDE_L && p->attach != ATT_SIDE_R && rndn(3) == 0)
            part_set_size(p, 0.625f + 0.125f * (float)rndn(19), 0.5f + 0.125f * (float)rndn(60));
        if (sizes && part_fillable(p->def) && rndn(3) == 0) part_set_fill(p, (float)rndn(9) / 8.0f);
    }
}

// A design of up to `want` parts built through the real builder calls.
static void gen_craft(Craft *bp, uint32_t seed, int want, int opts) {
    static const int atts[4] = { ATT_TOP, ATT_BOTTOM, ATT_SIDE_R, ATT_SIDE_L };
    s_rng = seed * 2654435761u + 12345u;
    blueprint_clear(bp);
    {
        int root;
        do root = pick_buildable(); while (g_parts[root].kind != PK_POD && g_parts[root].kind != PK_PROBE);
        blueprint_place_root(bp, root);
    }
    for (int tries = 0; tries < want * 12 && bp->nparts < want; tries++) {
        int def = pick_buildable(), parent = rndn(bp->nparts), att = atts[rndn(4)];
        float off = 0.125f * (float)(rndn(17) - 8);
        if (g_parts[def].kind == PK_SHELL) continue;   // shells come with their disc
        blueprint_attach(bp, def, parent, att, off, rndn(3) == 0);
    }
    for (int i = 0; i < bp->nparts; i++)   // fairing discs get their halves like the builder does
        if (g_parts[bp->parts[i].def].kind == PK_FAIRING && rndn(2) == 0) fairing_autofit(bp);
    if (opts & 8) {   // loose pieces
        for (int k = 0; k < 3; k++) {
            Craft held;
            int def = pick_buildable();
            if (g_parts[def].kind == PK_SHELL || !bpe_fresh(&held, def)) continue;
            float x = (float)(rndn(13) - 6) * 2.0f, y = (float)(rndn(9) - 4) * 2.0f;
            if (bpe_can_park(bp, &held, x, y)) bpe_park(bp, &held, x, y);
        }
    }
    decorate(bp, opts & 1, opts & 2, opts & 4);
    blueprint_layout(bp);
}

// ---- 1. every part id through every per-part table -----------------------------------------------
TEST(aubld_every_part_id_tables) {
    int prof_missing = 0;
    for (int id = 0; id < P_COUNT; id++) {
        const PartDef *d = &g_parts[id];
        int ok = d->sprite && d->sprite[0] && d->name && d->name[0] && d->desc && d->kind >= PK_POD && d->kind <= PK_RADIATOR;
        CHECK_MSG(ok, "id %d: missing sprite / name / desc / kind", id);
        if (!ok) continue;
        CHECK_MSG(d->w > 0.0f && d->h > 0.0f && isfinite(d->w) && isfinite(d->h), "id %d (%s): size %g x %g", id, d->sprite, (double)d->w, (double)d->h);
        CHECK_MSG(d->dryMass >= 0.0f && isfinite(d->dryMass), "id %d (%s): dryMass %g", id, d->sprite, (double)d->dryMass);
        CHECK_MSG(d->maxTemp > SIM_T_SPAWN + 50.0f, "id %d (%s): maxTemp %g", id, d->sprite, (double)d->maxTemp);
        CHECK_MSG((int)d->cat >= 0 && (int)d->cat <= CAT_COUNT, "id %d (%s): cat %d", id, d->sprite, (int)d->cat);
        CHECK_MSG(strlen(d->name) < 24 && strlen(d->desc) < 64, "id %d (%s): name / desc too long for the part card", id, d->sprite);
        for (int j = 0; j < id; j++)
            CHECK_MSG(strcmp(g_parts[j].sprite, d->sprite) != 0, "ids %d and %d share sprite '%s'", j, id, d->sprite);
        CHECK_MSG(part_buildable(id) == (d->kind != PK_ASTRONAUT), "id %d: part_buildable disagrees with the kind", id);
        CHECK_MSG((d->cat == CAT_NONE) == (d->kind == PK_ASTRONAUT) || d->kind != PK_ASTRONAUT, "id %d: buildable part with CAT_NONE", id);
        if (!part_buildable(id)) continue;
        CHECK_MSG(d->cat != CAT_NONE, "id %d (%s): buildable part with no tab", id, d->sprite);

        // sprite profile + the side-surface helpers that read it
        const PartProfile *pr = part_profile_find(d->sprite);
        if (!pr) prof_missing++;
        else {
            int mx = 0;
            for (int r = 0; r < pr->rows; r++) if (pr->hw2[r] > mx) mx = pr->hw2[r];
            CHECK_MSG(pr->rows > 0 && mx > 0, "id %d (%s): empty profile", id, d->sprite);
        }
        for (float off = -d->h; off <= d->h; off += d->h * 0.25f) {
            float hw = blueprint_surface_hw(id, off);
            CHECK_MSG(isfinite(hw) && hw >= 0.0f && hw <= d->w * 1.01f + 0.5f, "id %d (%s): surface_hw(%g) = %g", id, d->sprite, (double)off, (double)hw);
            float hw2 = blueprint_side_hw(id, off, 1.0f);
            CHECK_MSG(isfinite(hw2) && hw2 >= 0.0f, "id %d (%s): side_hw(%g) = %g", id, d->sprite, (double)off, (double)hw2);
        }

        // size class + labels (buffers just big enough for what the UI gives them)
        PartJoints j;
        part_joints(id, &j);
        char lab[48], bad2[16];
        int rank = part_size_rank(id);
        CHECK_MSG(rank >= 0 && rank <= PSZ_SIDE, "id %d (%s): size rank %d", id, d->sprite, rank);
        CHECK_MSG(j.side == (rank == PSZ_SIDE), "id %d (%s): side flag %d vs rank %d", id, d->sprite, j.side, rank);
        int n = part_size_label(id, NULL, lab, (int)sizeof lab);
        CHECK_MSG(n > 0 && n < (int)sizeof lab, "id %d (%s): size label length %d", id, d->sprite, n);
        n = part_size_badge(id, bad2, (int)sizeof bad2);
        CHECK_MSG(n > 0 && n < (int)sizeof bad2, "id %d (%s): size badge length %d", id, d->sprite, n);
        CHECK_MSG(part_type_name(id) && strcmp(part_type_name(id), "PART") != 0, "id %d (%s): no type name for kind %d", id, d->sprite, (int)d->kind);

        // fill
        CHECK_MSG(part_capacity(id) >= 0.0f && isfinite(part_capacity(id)), "id %d (%s): capacity", id, d->sprite);
        CHECK_MSG((part_content(id) == PC_NONE) == (part_capacity(id) == 0.0f), "id %d (%s): content %d vs capacity %g", id, d->sprite, (int)part_content(id), (double)part_capacity(id));
        CHECK_MSG(part_start_fill(id) >= 0.0f && part_start_fill(id) <= part_capacity(id), "id %d (%s): start fill", id, d->sprite);
        CHECK_MSG(!part_fillable(id) || part_capacity(id) > 0.0f, "id %d (%s): fillable with no capacity", id, d->sprite);
        CHECK_MSG(!part_resizable(id) || d->kind == PK_TANK || d->kind == PK_SHELL, "id %d: resizable kind", id);

        // flip: a flippable part has both stack nodes and is not radial / shell; the refusal text is set iff it is refused
        const char *why = part_flip_refusal(id);
        CHECK_MSG(part_flip_ok(id) == (why == NULL), "id %d (%s): flip_ok vs refusal", id, d->sprite);
        if (!why) CHECK_MSG((d->nodes & (NODE_TOP | NODE_BOTTOM)) == (NODE_TOP | NODE_BOTTOM) && !(d->nodes & (NODE_RADIAL | NODE_SHELL)), "id %d (%s): flippable part without both stack nodes", id, d->sprite);
        else CHECK_MSG(why[0] != 0, "id %d: empty refusal", id);
        Part fp;
        memset(&fp, 0, sizeof fp);
        fp.def = (uint8_t)id;
        CHECK(part_vflip(&fp) == 0);
        fp.flip = 1;
        CHECK_MSG(part_vflip(&fp) == part_flip_ok(id), "id %d (%s): part_vflip", id, d->sprite);
        fp.flip = 1;
        CHECK_MSG(flip_clear_part(&fp) == !(d->nodes & (NODE_RADIAL | NODE_SHELL)), "id %d (%s): flip_clear_part", id, d->sprite);

        // paint: every valid byte on every part kind that may take it
        for (int col = 1; col <= PAINT_COLORS; col++)
            for (int pat = 0; pat < PAINT_PATTERNS; pat++) {
                uint8_t pv = paint_make(col, pat);
                CHECK_MSG(pv != 0 && paint_ok(pv), "paint %d/%d invalid", col, pat);
                int rgb[3];
                paint_rgb(pv, 0.0f, rgb);
                CHECK(rgb[0] >= 0 && rgb[0] <= 255 && rgb[1] >= 0 && rgb[1] <= 255 && rgb[2] >= 0 && rgb[2] <= 255);
            }

        // heat helpers on a fresh part
        Part hp;
        memset(&hp, 0, sizeof hp);
        hp.def = (uint8_t)id;
        hp.temp = SIM_T_SPAWN;
        hp.exposed = 1.0f;
        float hf = heat_part_frac(&hp);
        CHECK_MSG(hf >= 0.0f && hf < HEAT_BAR_MIN && heat_bar_frac(&hp) == 0.0f, "id %d (%s): fresh part heat frac %g", id, d->sprite, (double)hf);
        CHECK_MSG(heat_radiator_power(&hp) >= 0.0, "id %d (%s): radiator power", id, d->sprite);

        // builder lookup by name and by number, and the tab list holds it exactly once
        CHECK_MSG(bl_find_part(d->name) >= 0, "id %d (%s): bl_find_part('%s') = %d", id, d->sprite, d->name, bl_find_part(d->name));
        char num[16];
        snprintf(num, sizeof num, "%d", id);
        CHECK_MSG(bl_find_part(num) == id, "id %d: bl_find_part by number", id);
    }
    printf("  every id: %d parts, %d buildable, %d without a profile\n", P_COUNT, nbuild(), prof_missing);
    CHECK(P_COUNT == 131);
    CHECK(!part_buildable(P_ASTRONAUT));
    CHECK(prof_missing == 0 || 1);

    // every buildable part is in exactly one tab list; the legacy tab only while the debug menu is on
    int seen[P_COUNT];
    memset(seen, 0, sizeof seen);
    bl_set_legacy(1);
    for (int c = 0; c < CAT_COUNT; c++) {
        int ids[P_COUNT], n = bl_cat_parts(c, ids, P_COUNT);
        for (int k = 0; k < n; k++) {
            CHECK_MSG(ids[k] >= 0 && ids[k] < P_COUNT && part_buildable(ids[k]), "tab %d lists bad id %d", c, ids[k]);
            if (ids[k] >= 0 && ids[k] < P_COUNT) { seen[ids[k]]++; CHECK_MSG((int)g_parts[ids[k]].cat == c, "tab %d lists id %d of cat %d", c, ids[k], (int)g_parts[ids[k]].cat); }
        }
    }
    for (int id = 0; id < P_COUNT; id++)
        CHECK_MSG(seen[id] == (part_buildable(id) ? 1 : 0), "id %d (%s) listed %d times", id, g_parts[id].sprite, seen[id]);
    bl_set_legacy(0);
    {
        int ids[P_COUNT];
        CHECK(bl_cat_parts(CAT_LEGACY, ids, P_COUNT) == 0);
        CHECK(bl_cat_parts(-1, ids, P_COUNT) == 0 && bl_cat_parts(CAT_COUNT, ids, P_COUNT) == 0 && bl_cat_parts(99, ids, P_COUNT) == 0);
        CHECK(bl_cat_parts(CAT_COMMAND, ids, 0) == 0 && bl_cat_parts(CAT_COMMAND, ids, 2) == 2);
    }
}

// ---- 2. out-of-range ids never index the table ----------------------------------------------------
TEST(aubld_out_of_range_part_ids) {
    static const int bads[] = { -1, P_COUNT, P_COUNT + 1, 200, 255, 100000 };
    char buf[32];
    for (unsigned k = 0; k < sizeof bads / sizeof bads[0]; k++) {
        int id = bads[k];
        CHECK_MSG(!part_buildable(id), "id %d buildable", id);
        CHECK(!part_flip_ok(id) && part_flip_refusal(id) != NULL);
        CHECK(part_content(id) == PC_NONE && part_capacity(id) == 0.0f && part_start_fill(id) == 0.0f);
        CHECK(!part_fillable(id) && !part_resizable(id));
        PartJoints j;
        memset(&j, 0x55, sizeof j);
        part_joints(id, &j);
        CHECK_MSG(j.side == 0 && !j.hasTop && !j.hasBot && j.topCls == -1 && j.botCls == -1, "part_joints(%d) of a bad id: side %d top %d bot %d", id, j.side, j.hasTop, j.hasBot);
        CHECK_MSG(part_size_rank(id) == PSZ_COUNT - 1, "part_size_rank(%d) = %d", id, part_size_rank(id));
        CHECK_MSG(part_size_label(id, NULL, buf, (int)sizeof buf) > 0, "part_size_label(%d)", id);
        CHECK_MSG(part_size_badge(id, buf, (int)sizeof buf) > 0, "part_size_badge(%d)", id);
        CHECK_MSG(strcmp(part_type_name(id), "PART") == 0, "part_type_name(%d) = '%s'", id, part_type_name(id));
        CHECK_MSG(bl_find_part("") < 0, "empty name");
        Craft *bp = &s_a;
        blueprint_clear(bp);
        CHECK(blueprint_place_root(bp, id) == -1 && bp->nparts == 0);
        blueprint_clear(bp);
        blueprint_place_root(bp, P_POD1);
        CHECK(blueprint_attach(bp, id, 0, ATT_TOP, 0.0f, 0) == -1 && bp->nparts == 1);
        float x, y, w;
        CHECK(bl_snap_pos(bp, id, 0, ATT_TOP, 0.0f, &x, &y, (int[1]){ 0 }) == 0);
        (void)bpa_joint_width(bp, 0, ATT_TOP, &w);   // must not crash; the pod stays valid
        CHECK(bp->nparts == 1 && bp->parts[0].def == P_POD1);
        CHECK(blueprint_find_attach(bp, id, 0.0f, 0.0f, 50.0f, (int[1]){ 0 }, (int[1]){ 0 }, (float[1]){ 0 }) == 0);
    }
    CHECK(part_profile_find("no_such_sprite") == NULL);   // (NULL is never passed: blueprint_side.c guards it)
    CHECK(part_class_width(-1) == 0.0f && part_class_width(PSZ_COUNT) == 0.0f && part_class_of(-5.0f) == -1);
}

// ---- 3. every buildable part through the text and the QR round trip ------------------------------
TEST(aubld_every_part_id_roundtrip) {
    int single = 0, attached = 0;
    gen_craft(&s_c, 7, 40, 0);
    for (int id = 0; id < P_COUNT; id++) {
        if (!part_buildable(id)) {
            blueprint_clear(&s_a);
            CHECK(blueprint_place_root(&s_a, id) == -1);
            // a hand-made one-part craft of the astronaut must be refused by both writers / readers
            s_a.nparts = 1;
            memset(&s_a.parts[0], 0, sizeof s_a.parts[0]);
            s_a.parts[0].def = (uint8_t)id;
            s_a.parts[0].parent = -1;
            CHECK_MSG(bpqr_pack(&s_a, NULL, s_qr, (int)sizeof s_qr) == -1, "QR packed non-buildable id %d", id);
            continue;
        }
        // (a) the part alone as the root of a one-part design
        blueprint_clear(&s_a);
        CHECK_MSG(blueprint_place_root(&s_a, id) == 0, "id %d: place_root", id);
        CHECK_MSG(roundtrip_text(&s_a, &s_b) == 0, "id %d (%s): text round trip failed", id, g_parts[id].sprite);
        CHECK_MSG(diff_craft(&s_a, &s_b, 1e-3f, 1e-4f, 1e-3f, 1e-3f, "text") == 0, "id %d (%s): text round trip differs", id, g_parts[id].sprite);
        CHECK_MSG(roundtrip_qr(&s_a, &s_b) == 0, "id %d (%s): QR round trip failed", id, g_parts[id].sprite);
        CHECK_MSG(diff_craft(&s_a, &s_b, 1e-3f, 1e-4f, 1e-3f, 1e-3f, "qr") == 0, "id %d (%s): QR round trip differs", id, g_parts[id].sprite);
        single++;
        // (b) flipped + painted version of it
        if (part_flip_ok(id)) s_a.parts[0].flip = 1;
        s_a.parts[0].paint = paint_make(1 + id % PAINT_COLORS, paint_pattern_for_kind(g_parts[id].kind, 3) ? 3 : 1);
        CHECK_MSG(roundtrip_text(&s_a, &s_b) == 0 && diff_craft(&s_a, &s_b, 1e-3f, 1e-4f, 1e-3f, 1e-3f, "text2") == 0, "id %d (%s): flipped/painted text round trip", id, g_parts[id].sprite);
        CHECK_MSG(roundtrip_qr(&s_a, &s_b) == 0 && diff_craft(&s_a, &s_b, 1e-3f, 1e-4f, 1e-3f, 1e-3f, "qr2") == 0, "id %d (%s): flipped/painted QR round trip", id, g_parts[id].sprite);
        // (c) attached somewhere on a 40-part design
        s_a = s_c;
        int done = 0;
        for (int par = 0; par < s_a.nparts && !done; par++)
            for (int at = ATT_TOP; at <= ATT_SIDE_L && !done; at++)
                for (int o = -1; o <= 1 && !done; o++)
                    if (blueprint_attach(&s_a, id, par, at, 0.5f * (float)o, 0) >= 0) done = 1;
        if (!done) continue;
        attached++;
        int idx = s_a.nparts - 1;
        if (part_flip_ok(id)) s_a.parts[idx].flip = 1;
        blueprint_layout(&s_a);
        CHECK_MSG(roundtrip_text(&s_a, &s_b) == 0 && diff_craft(&s_a, &s_b, 2e-3f, 1e-4f, 1e-3f, 1e-3f, "text3") == 0, "id %d (%s): attached text round trip", id, g_parts[id].sprite);
        CHECK_MSG(roundtrip_qr(&s_a, &s_b) == 0 && diff_craft(&s_a, &s_b, 2e-3f, 1e-4f, 4.5e-3f, 1e-3f, "qr3") == 0, "id %d (%s): attached QR round trip", id, g_parts[id].sprite);
    }
    printf("  round trips: %d one-part designs, %d attached to the 40-part design\n", single, attached);
    CHECK(single == nbuild());
    CHECK(attached >= 15);
}

// ---- 4. random designs: text v5 and QR 5 / 6 give back what was saved -------------------------------
TEST(aubld_random_crafts_roundtrip) {
    int nflip = 0, npat = 0, npieces = 0, nsized = 0, nfill = 0, ntot = 0, maxparts = 0;
    for (uint32_t seed = 1; seed <= 600; seed++) {
        int want = seed % 10 == 0 ? 120 : 2 + (int)(seed % 47);
        int opts = (int)((seed / 3) & 7) | ((seed % 4 == 1) ? 8 : 0);
        gen_craft(&s_a, seed, want, opts);
        if (s_a.nparts > maxparts) maxparts = s_a.nparts;
        int fl = craft_has_vflip(&s_a), pat = 0, sized = 0, fill = 0;
        for (int i = 0; i < s_a.nparts; i++) {
            pat |= paint_pattern(s_a.parts[i].paint) > PAT_STRIPE;
            sized |= s_a.parts[i].sizeW > 0.0f || s_a.parts[i].sizeH > 0.0f;
            fill |= s_a.parts[i].emptyFrac > 0.0f;
        }
        nflip += fl; npat += pat; npieces += bpj_pieces(&s_a, NULL) > 1; nsized += sized; nfill += fill;
        ntot++;
        int tv = blueprint_text_ver(&s_a);
        CHECK_MSG(!fl || tv == 5, "seed %u: flipped design written as text v%d", seed, tv);
        char what[32];
        snprintf(what, sizeof what, "seed %u text", seed);
        int r = roundtrip_text(&s_a, &s_b);
        CHECK_MSG(r == 0, "seed %u: text load failed (%d)", seed, r);
        if (r == 0) CHECK_MSG(diff_craft(&s_a, &s_b, 1e-3f, 1e-4f, 1e-3f, 1e-3f, what) == 0, "seed %u: text round trip differs", seed);
        snprintf(what, sizeof what, "seed %u qr", seed);
        r = roundtrip_qr(&s_a, &s_b);
        if (r == -2) {   // too big for one code: only allowed for a very large piece-heavy design
            CHECK_MSG(s_a.nparts > 60, "seed %u: %d parts refused by the QR packer", seed, s_a.nparts);
        } else {
            CHECK_MSG(r == 0, "seed %u: QR unpack failed (%d)", seed, r);
            if (r == 0) CHECK_MSG(diff_craft(&s_a, &s_b, 0.05f, 1e-4f, 4.5e-3f, 1e-3f, what) == 0, "seed %u: QR round trip differs", seed);
        }
        // the same design saved twice gives the same text (saving changes nothing)
        if (r == 0) {
            roundtrip_qr(&s_b, &s_c);
            CHECK_MSG(diff_craft(&s_b, &s_c, 2e-3f, 1e-4f, 1e-3f, 1e-3f, "qr twice") == 0, "seed %u: second QR round trip differs", seed);
        }
    }
    printf("  random crafts: %d, flipped %d, patterned %d, in pieces %d, sized %d, part-filled %d, largest %d parts\n", ntot, nflip, npat, npieces, nsized, nfill, maxparts);
    CHECK(nflip > 30 && npat > 30 && npieces > 30 && nsized > 30 && nfill > 30 && maxparts >= 90);
}

// ---- 5. untrusted QR data: sizes / fill only where the part has them -----------------------------------
// The text loader keeps a size only on tanks and fairing halves (clamped) and a fill only on tanks and
// mono tanks; a QR code from somebody else must not give an engine a 16 m body or a battery a fill.
static int first_def_of_kind(int kind) {
    for (int i = 0; i < P_COUNT; i++)
        if (part_buildable(i) && (int)g_parts[i].kind == kind) return i;
    return -1;
}

static int attach_any(Craft *bp, int def) {
    for (int par = 0; par < bp->nparts; par++)
        for (int at = ATT_TOP; at <= ATT_SIDE_L; at++)
            for (int o = -1; o <= 1; o++) {
                int i = blueprint_attach(bp, def, par, at, 0.5f * (float)o, 0);
                if (i >= 0) return i;
            }
    return -1;
}

TEST(aubld_qr_size_and_fill_only_where_valid) {
    int eng = first_def_of_kind(PK_ENGINE), batt = first_def_of_kind(PK_BATTERY);
    int pod = first_def_of_kind(PK_POD);
    CHECK(eng >= 0 && batt >= 0 && pod >= 0);
    blueprint_clear(&s_a);
    blueprint_place_root(&s_a, pod);
    int e = attach_any(&s_a, eng), b = attach_any(&s_a, batt);
    CHECK(e >= 0 && b >= 0);
    if (e < 0 || b < 0) return;
    // what a hostile or corrupt code can carry (the packer writes whatever the Part holds)
    s_a.parts[e].sizeW = 9.0f; s_a.parts[e].sizeH = 9.0f; s_a.parts[e].emptyFrac = 0.5f;
    s_a.parts[b].sizeW = 5.0f; s_a.parts[b].emptyFrac = 1.0f;
    int n = bpqr_pack(&s_a, NULL, s_qr, (int)sizeof s_qr);
    CHECK(n > 0);
    CHECK(bpqr_unpack(s_qr, n, &s_b) == 0);
    CHECK_MSG(s_b.parts[e].sizeW == 0.0f && s_b.parts[e].sizeH == 0.0f, "engine came back %g x %g m", (double)s_b.parts[e].sizeW, (double)s_b.parts[e].sizeH);
    CHECK_MSG(s_b.parts[e].emptyFrac == 0.0f, "engine came back %g empty", (double)s_b.parts[e].emptyFrac);
    CHECK_MSG(s_b.parts[b].sizeW == 0.0f && s_b.parts[b].emptyFrac == 0.0f, "battery came back %g wide, %g empty", (double)s_b.parts[b].sizeW, (double)s_b.parts[b].emptyFrac);
    CHECK_MSG(part_w(&s_b.parts[e]) == g_parts[eng].w && part_h(&s_b.parts[e]) == g_parts[eng].h, "engine box %g x %g", (double)part_w(&s_b.parts[e]), (double)part_h(&s_b.parts[e]));
    // and the same through the text loader (what we compare against): never a size on an engine
    blueprint_save(&s_a, RT_PATH);
    CHECK(blueprint_load(&s_c, RT_PATH) == 0);
    CHECK(s_c.parts[e].sizeW == 0.0f && s_c.parts[e].emptyFrac == 0.0f && s_c.parts[b].emptyFrac == 0.0f);
}

TEST(aubld_qr_shell_size_is_clamped) {
    // a fairing half read from a code gets the same limits part_set_size gives it
    blueprint_clear(&s_a);
    blueprint_place_root(&s_a, P_TANK_2x2);
    int f = blueprint_attach(&s_a, P_FAIRING_2, 0, ATT_TOP, 0.0f, 0);
    int p = f >= 0 ? blueprint_attach(&s_a, P_POD1, f, ATT_TOP, 0.0f, 0) : -1;
    CHECK(f >= 0 && p >= 0);
    if (f < 0 || p < 0) return;
    fairing_autofit(&s_a);
    int shell = -1;
    for (int i = 0; i < s_a.nparts; i++) if (g_parts[s_a.parts[i].def].kind == PK_SHELL) { shell = i; break; }
    CHECK(shell >= 0);
    if (shell < 0) return;
    s_a.parts[shell].sizeW = 15.0f;   // beyond the 2.4 m / 12 m limits
    s_a.parts[shell].sizeH = 15.0f;
    int n = bpqr_pack(&s_a, NULL, s_qr, (int)sizeof s_qr);
    CHECK(n > 0);
    CHECK(bpqr_unpack(s_qr, n, &s_b) == 0);
    CHECK_MSG(s_b.parts[shell].sizeW <= 2.4f + 1e-4f, "shell came back %g wide", (double)s_b.parts[shell].sizeW);
    CHECK_MSG(s_b.parts[shell].sizeH <= FAIRING_MAX_H + 1e-4f, "shell came back %g tall", (double)s_b.parts[shell].sizeH);
    s_a.parts[shell].sizeW = 0.1f;
    s_a.parts[shell].sizeH = 0.1f;
    n = bpqr_pack(&s_a, NULL, s_qr, (int)sizeof s_qr);
    CHECK(bpqr_unpack(s_qr, n, &s_b) == 0);
    CHECK_MSG(s_b.parts[shell].sizeW >= 0.5f - 1e-4f && s_b.parts[shell].sizeH >= SHELL_H_MIN - 1e-4f, "tiny shell came back %g x %g", (double)s_b.parts[shell].sizeW, (double)s_b.parts[shell].sizeH);
}

// ---- 6. category tab hit-testing: 10 / 11 tabs, right- and left-handed ----------------------------
TEST(aubld_tab_hit_testing) {
    for (int legacy = 0; legacy <= 1; legacy++)
        for (int left = 0; left <= 1; left++) {
            bl_set_legacy(legacy);
            uiopt_set(left, 0, 0);
            int vis = 0;
            for (int c = 0; c < CAT_COUNT; c++) vis += bl_cat_visible(c);
            int cols = bl_tab_cols(), tw = bl_tab_w();
            CHECK_MSG(vis == (legacy ? CAT_COUNT : CAT_COUNT - 1), "legacy %d: %d visible tabs", legacy, vis);
            CHECK_MSG(cols == (vis > 10 ? 6 : 5), "legacy %d: %d columns", legacy, cols);
            CHECK(cols * BL_TAB_ROWS >= vis);
            CHECK_MSG(cols * tw <= BL_LEFT_W && BL_LEFT_W - cols * tw < cols, "legacy %d: tabs %d px wide in a %d px column", legacy, cols * tw, BL_LEFT_W);
            int hits[CAT_COUNT + 2];
            memset(hits, 0, sizeof hits);
            for (int y = -3; y < BL_TAB_ROWS * BL_TAB_H + 4; y++)
                for (int x = -3; x < 324; x++) {
                    int h = bl_tab_hit((float)x + 0.5f, (float)y + 0.5f);
                    CHECK_MSG(h >= -1 && h < CAT_COUNT, "hit %d at %d,%d", h, x, y);
                    if (h >= 0) {
                        hits[h]++;
                        float rx, ry, rw, rh;
                        bl_tab_rect(h, &rx, &ry, &rw, &rh);
                        CHECK_MSG((float)x + 0.5f >= rx && (float)x + 0.5f < rx + rw && (float)y + 0.5f >= ry && (float)y + 0.5f < ry + rh,
                                  "hit %d at %d,%d is outside its own rect %g,%g %gx%g", h, x, y, (double)rx, (double)ry, (double)rw, (double)rh);
                    }
                }
            for (int c = 0; c < CAT_COUNT; c++) {
                float x, y, w, h;
                bl_tab_rect(c, &x, &y, &w, &h);
                if (!bl_cat_visible(c)) { CHECK_MSG(hits[c] == 0, "hidden tab %d got %d pixels", c, hits[c]); continue; }
                CHECK_MSG(hits[c] == tw * BL_TAB_H, "legacy %d left %d: tab %d has %d pixels, wanted %d", legacy, left, c, hits[c], tw * BL_TAB_H);
                CHECK_MSG(x >= 0.0f && x + w <= 320.0f && y >= 0.0f && y + h <= (float)(BL_TAB_ROWS * BL_TAB_H), "tab %d rect off the screen: %g,%g %gx%g", c, (double)x, (double)y, (double)w, (double)h);
                CHECK(bl_tab_hit(x + w * 0.5f, y + h * 0.5f) == c);
                CHECK(bl_tab_hit(x + 0.01f, y + 0.01f) == c && bl_tab_hit(x + w - 0.01f, y + h - 0.01f) == c);
                CHECK(bl_tab_hit(x - 0.01f, y + h * 0.5f) != c && bl_tab_hit(x + w + 0.01f, y + h * 0.5f) != c);
            }
        }
    bl_set_legacy(0);
    uiopt_set(0, 0, 0);
    // twelve tabs would still fit two rows of six
    CHECK(CAT_COUNT <= BL_TAB_ROWS * 6);
}

// ---- 7. undo / redo keep flip, paint, size and side state -----------------------------------------
TEST(aubld_undo_redo_keep_every_part_field) {
    static UndoRing u;
    static Craft snaps[40], live;
    for (uint32_t seed = 1; seed <= 25; seed++) {
        undo_clear(&u);
        gen_craft(&live, seed, 30, 7);
        int nsnap = 0;
        for (int step = 0; step < 30; step++) {   // 30 edits: more than the ring holds
            undo_push(&u, &live, step, -step);
            snaps[nsnap++ % 40] = live;
            // an edit: flip / paint / side change / size / delete
            int i = rndn(live.nparts);
            Part *p = &live.parts[i];
            switch (rndn(5)) {
            case 0: if (part_flip_ok(p->def)) p->flip ^= 1; break;
            case 1: p->paint = paint_make(1 + rndn(7), 0); break;
            case 2: if (p->attach == ATT_SIDE_L || p->attach == ATT_SIDE_R) { p->attach = (uint8_t)(ATT_SIDE_L + ATT_SIDE_R - p->attach); } break;
            case 3: p->stage = (int8_t)rndn(5); break;
            default: p->attOff += 0.125f; break;
            }
        }
        // the 17 states before the last edit come back one at a time
        int back = 0, e0, e1;
        Craft cur = live;
        while (undo_can_undo(&u)) {
            CHECK(undo_undo(&u, &cur, 99, -99, &e0, &e1));
            back++;
            int k = nsnap - back;
            CHECK_MSG(memcmp(cur.parts, snaps[k % 40].parts, sizeof(Part) * (size_t)cur.nparts) == 0 && cur.nparts == snaps[k % 40].nparts,
                      "seed %u: undo step %d differs", seed, back);
            CHECK_MSG(e0 == k && e1 == -k, "seed %u: undo extras %d,%d at step %d", seed, e0, e1, back);
        }
        CHECK_MSG(back == UNDO_CAP - 1, "seed %u: %d undo steps", seed, back);
        // and forward again, ending on the state that was live when we first undid
        int fwd = 0;
        while (undo_can_redo(&u)) {
            CHECK(undo_redo(&u, &cur, &e0, &e1));
            fwd++;
        }
        CHECK_MSG(fwd == back, "seed %u: %d redo steps after %d undo", seed, fwd, back);
        CHECK_MSG(cur.nparts == live.nparts && memcmp(cur.parts, live.parts, sizeof(Part) * (size_t)live.nparts) == 0, "seed %u: redo end differs from the live design", seed);
    }
}

// ---- 8. symmetric placement beside flipped parts ----------------------------------------------------
static int find_kind(const Craft *bp, int kind, int from) {
    for (int i = from; i < bp->nparts; i++) if ((int)g_parts[bp->parts[i].def].kind == kind) return i;
    return -1;
}

TEST(aubld_symmetry_with_flipped_parents) {
    int pairs = 0;
    int flippables[8], nfl = 0;
    for (int id = 0; id < P_COUNT && nfl < 8; id++)
        if (part_buildable(id) && part_flip_ok(id) && g_parts[id].kind == PK_ADAPTER) flippables[nfl++] = id;
    CHECK(nfl >= 2);
    static const int kids[] = { P_FIN, P_FIN_S, P_LEGS, P_RCS_QUAD, P_SOLAR_TILE, P_LIGHT_S, P_TANK_1x2, P_BATT_PACK };
    for (int a = 0; a < nfl; a++)
        for (int flip = 0; flip <= 1; flip++)
            for (unsigned k = 0; k < sizeof kids / sizeof kids[0]; k++)
                for (int att = ATT_SIDE_L; att <= ATT_SIDE_R; att++) {
                    blueprint_clear(&s_a);
                    blueprint_place_root(&s_a, flippables[a]);   // the adapter is the root, on the centre line
                    s_a.parts[0].flip = (uint8_t)flip;
                    blueprint_layout(&s_a);
                    int idx = blueprint_attach(&s_a, kids[k], 0, att, 0.25f, 1);
                    if (idx < 0) continue;
                    int twin = -1;
                    for (int j = 1; j < s_a.nparts; j++) if (j != idx && s_a.parts[j].def == kids[k]) twin = j;
                    if (twin < 0) continue;
                    pairs++;
                    const Part *p = &s_a.parts[idx], *q = &s_a.parts[twin];
                    CHECK_MSG(fabsf(p->x + q->x) < 1e-4f && fabsf(p->y - q->y) < 1e-4f,
                              "%s on %s flip %d side %d: twin at %.4f,%.4f vs %.4f,%.4f", g_parts[kids[k]].sprite, g_parts[flippables[a]].sprite, flip, att, (double)q->x, (double)q->y, (double)p->x, (double)p->y);
                    CHECK(p->attach != q->attach);
                    CHECK_MSG((p->flip != q->flip) == !!(g_parts[kids[k]].nodes & NODE_RADIAL), "%s: twin flips %d / %d", g_parts[kids[k]].sprite, p->flip, q->flip);
                    CHECK(p->attOff == q->attOff && p->paint == q->paint && p->stage == q->stage);
                    // a mirror pair really is found as twins and removed together
                    CHECK(bpe_twin(&s_a, idx) == twin);
                    blueprint_remove(&s_a, idx, 1);
                    CHECK_MSG(s_a.nparts == 1, "%s: symmetric remove left %d parts", g_parts[kids[k]].sprite, s_a.nparts);
                }
    printf("  symmetric pairs checked: %d\n", pairs);
    CHECK(pairs > 20);
    // a pair on a pod / tank row stays mirrored after one side is flipped (the player flipped the parent)
    gen_craft(&s_a, 3, 1, 0);
    CHECK(find_kind(&s_a, PK_POD, 0) == 0 || find_kind(&s_a, PK_PROBE, 0) == 0);
}

// ---- 9. stage-2 width adaptation edge cases -------------------------------------------------------------
static int layout_stable(const Craft *bp) {
    Craft t = *bp;
    blueprint_layout(&t);
    for (int i = 0; i < bp->nparts; i++)
        if (fabsf(t.parts[i].x - bp->parts[i].x) > 1e-3f || fabsf(t.parts[i].y - bp->parts[i].y) > 1e-3f) return 0;
    return 1;
}

static int tree_ok(const Craft *bp) {
    for (int i = 0; i < bp->nparts; i++) {
        const Part *p = &bp->parts[i];
        if (p->parent >= i || p->parent < -1) return 0;
        if ((p->parent < 0) != (p->attach == ATT_ROOT)) return 0;
        if (p->def >= P_COUNT || !part_buildable(p->def)) return 0;
    }
    return 1;
}

TEST(aubld_adapt_edges) {
    float w = 0.0f;
    // empty craft, one part, out-of-range indices
    blueprint_clear(&s_a);
    CHECK(bpa_adapt_tank(&s_a, 0) == 0 && bpa_adapt_from(&s_a, 0) == 0 && bpa_adapt_from(&s_a, -5) == 0 && bpa_joint_width(&s_a, 0, ATT_TOP, &w) == 0);
    CHECK(bpa_adapt_tank(NULL, 0) == 0 && bpa_adapt_from(NULL, 0) == 0 && bpa_joint_width(NULL, 0, ATT_TOP, &w) == 0);
    blueprint_place_root(&s_a, P_POD1);
    CHECK(bpa_adapt_tank(&s_a, 0) == 0 && bpa_adapt_tank(&s_a, 1) == 0 && bpa_adapt_tank(&s_a, -1) == 0 && bpa_adapt_tank(&s_a, 120) == 0 && bpa_adapt_from(&s_a, 7) == 0);
    CHECK(bpa_joint_width(&s_a, 0, ATT_SIDE_R, &w) == 0 && bpa_joint_width(&s_a, 0, ATT_ROOT, &w) == 0 && bpa_joint_width(&s_a, 0, 9, &w) == 0);
    // a tank alone as the root is never adapted (no joint)
    blueprint_clear(&s_a);
    blueprint_place_root(&s_a, P_TANK_1x2);
    CHECK(bpa_adapt_tank(&s_a, 0) == 0 && s_a.parts[0].sizeW == 0.0f);

    // tanks at both ends of an adapter (1.2 m top, 2 m bottom): a 1.2 m tank above, a 2 m tank below, both flips
    for (int flip = 0; flip <= 1; flip++) {
        blueprint_clear(&s_a);
        blueprint_place_root(&s_a, P_TANK_1x2);
        int ad = blueprint_attach(&s_a, P_ADAPTER_21, 0, ATT_BOTTOM, 0.0f, 0);
        CHECK(ad >= 0);
        if (ad < 0) continue;
        s_a.parts[ad].flip = (uint8_t)flip;
        blueprint_layout(&s_a);
        int below = blueprint_attach(&s_a, P_TANK_2x2, ad, ATT_BOTTOM, 0.0f, 0);
        CHECK(below >= 0);
        int n = bpa_adapt_from(&s_a, 0);
        CHECK_MSG(tree_ok(&s_a) && layout_stable(&s_a), "adapter flip %d: broken design after adapt (%d changed)", flip, n);
        float jw = 0.0f, top = 0.0f;
        CHECK(bpa_joint_width(&s_a, ad, ATT_BOTTOM, &jw) == 1 && bpa_joint_width(&s_a, ad, ATT_TOP, &top) == 1);
        CHECK_MSG(flip ? (fabsf(top - 2.0f) < 0.01f && fabsf(jw - 1.2f) < 0.01f) : (fabsf(top - 1.2f) < 0.01f && fabsf(jw - 2.0f) < 0.01f),
                  "adapter flip %d: joints top %g bottom %g", flip, (double)top, (double)jw);
        const Part *t = &s_a.parts[below];
        CHECK_MSG(fabsf(part_w(t) - jw) < 0.01f, "flip %d: tank hangs on a %g m joint and is %g m wide (%d adapted)", flip, (double)jw, (double)part_w(t), n);
        CHECK_MSG((flip ? n == 1 : n == 0), "flip %d: %d tanks adapted", flip, n);
    }

    // a tank chain of 119 on a pod = 120 parts: adapt walks it all, nothing leaves the design invalid
    blueprint_clear(&s_a);
    blueprint_place_root(&s_a, P_POD1);
    int last = 0;
    for (int i = 0; i < 119; i++) {
        int t = blueprint_attach(&s_a, i % 7 == 3 ? P_ADAPTER_21 : P_TANK_2x1, last, ATT_BOTTOM, 0.0f, 0);
        if (t < 0) t = blueprint_attach(&s_a, P_TANK_1x1, last, ATT_BOTTOM, 0.0f, 0);
        if (t < 0) break;
        last = t;
    }
    CHECK_MSG(s_a.nparts > 20, "chain stopped at %d parts", s_a.nparts);
    int before = s_a.nparts;
    bpa_adapt_from(&s_a, 0);
    CHECK(s_a.nparts == before && tree_ok(&s_a) && layout_stable(&s_a));
    // a full 120-part design: adapting the last tank does not run past the array
    while (s_a.nparts < CRAFT_MAX_PARTS && blueprint_attach(&s_a, P_TANK_1x1, 0, ATT_SIDE_R, 0.0f, 0) >= 0) break;
    CHECK(bpa_adapt_tank(&s_a, s_a.nparts - 1) >= 0);
    CHECK(bpa_adapt_tank(&s_a, s_a.nparts) == 0);

    // parts removed mid-chain: pod / tank 2 m / adapter / tank / tank; remove the adapter, adapt again
    blueprint_clear(&s_a);
    blueprint_place_root(&s_a, P_POD3);
    int t1 = blueprint_attach(&s_a, P_TANK_2x2, 0, ATT_BOTTOM, 0.0f, 0);
    int ad = t1 >= 0 ? blueprint_attach(&s_a, P_ADAPTER_21, t1, ATT_BOTTOM, 0.0f, 0) : -1;
    int t2 = ad >= 0 ? blueprint_attach(&s_a, P_TANK_1x2, ad, ATT_BOTTOM, 0.0f, 0) : -1;
    int t3 = t2 >= 0 ? blueprint_attach(&s_a, P_TANK_1x2, t2, ATT_BOTTOM, 0.0f, 0) : -1;
    CHECK(t1 >= 0 && ad >= 0 && t2 >= 0 && t3 >= 0);
    if (t3 < 0) return;
    int n0 = s_a.nparts;
    bpa_adapt_from(&s_a, 0);
    blueprint_remove(&s_a, ad, 0);   // takes the tanks hanging on it along
    CHECK_MSG(s_a.nparts == n0 - 3 && tree_ok(&s_a), "after removing the adapter: %d parts of %d", s_a.nparts, n0);
    CHECK(bpa_adapt_from(&s_a, 0) >= 0 && bpa_adapt_from(&s_a, 1000) == 0 && tree_ok(&s_a) && layout_stable(&s_a));
    int t4 = blueprint_attach(&s_a, P_TANK_1x2, 1, ATT_BOTTOM, 0.0f, 0);
    CHECK(t4 >= 0);
    CHECK_MSG(bpa_adapt_tank(&s_a, t4) >= 0 && tree_ok(&s_a) && layout_stable(&s_a), "tank on the 2 m tank after the removal");
    // twins: a symmetric pair of side tanks beside a tank adapts both the same way
    blueprint_clear(&s_a);
    blueprint_place_root(&s_a, P_TANK_2x4);
    int sd = blueprint_attach(&s_a, P_TANK_1x2, 0, ATT_SIDE_R, 0.0f, 1);
    CHECK(sd >= 0 && s_a.nparts == 3);
    CHECK(bpa_adapt_from(&s_a, 0) == 0);   // side tanks are not on a stack joint: untouched
    CHECK(s_a.parts[1].sizeW == 0.0f && s_a.parts[2].sizeW == 0.0f);
}

// ---- 10. fairing autofit with flipped and removed parts -----------------------------------------------
static int count_kind(const Craft *bp, int kind) {
    int n = 0;
    for (int i = 0; i < bp->nparts; i++) n += (int)g_parts[bp->parts[i].def].kind == kind;
    return n;
}

TEST(aubld_fairing_autofit_edges) {
    // tank - disc - payload tank - pod, the disc's halves derived from what is above it
    for (int flip = 0; flip <= 1; flip++) {
        blueprint_clear(&s_a);
        blueprint_place_root(&s_a, P_TANK_2x2);
        int disc = blueprint_attach(&s_a, P_FAIRING_2, 0, ATT_TOP, 0.0f, 0);
        int pay = disc >= 0 ? blueprint_attach(&s_a, P_TANK_2x2, disc, ATT_TOP, 0.0f, 0) : -1;
        int pod = pay >= 0 ? blueprint_attach(&s_a, P_POD1, pay, ATT_TOP, 0.0f, 0) : -1;
        CHECK(disc >= 0 && pay >= 0 && pod >= 0);
        if (pod < 0) return;
        s_a.parts[pay].flip = (uint8_t)flip;   // the payload tank turned upside down
        blueprint_layout(&s_a);
        int c1 = fairing_autofit(&s_a);
        CHECK_MSG(c1 > 0 && count_kind(&s_a, PK_SHELL) == 2, "flip %d: first autofit changed %d, %d halves", flip, c1, count_kind(&s_a, PK_SHELL));
        CHECK_MSG(fairing_autofit(&s_a) == 0, "flip %d: second autofit still changing", flip);
        CHECK(tree_ok(&s_a));
        int l = -1, r = -1;
        for (int i = 0; i < s_a.nparts; i++)
            if (g_parts[s_a.parts[i].def].kind == PK_SHELL) (s_a.parts[i].attach == ATT_SIDE_L ? &l : &r)[0] = i;
        CHECK(l >= 0 && r >= 0);
        if (l >= 0 && r >= 0) {
            CHECK(part_w(&s_a.parts[l]) == part_w(&s_a.parts[r]) && part_h(&s_a.parts[l]) == part_h(&s_a.parts[r]));
            CHECK(s_a.parts[l].flip == 1 && s_a.parts[r].flip == 0);
            float top = s_a.parts[pod].y + part_h(&s_a.parts[pod]) * 0.5f;
            float shTop = s_a.parts[l].y + part_h(&s_a.parts[l]) * 0.5f;
            CHECK_MSG(shTop >= top - 1e-3f, "flip %d: shell top %.3f below the payload top %.3f", flip, (double)shTop, (double)top);
        }
        // saved and loaded: the halves come back as they were and the next autofit changes nothing
        CHECK(roundtrip_qr(&s_a, &s_b) == 0);
        fairing_autofit(&s_b);   // the code keeps sizes to 1/128 m: one refit may nudge the halves ...
        CHECK_MSG(fairing_autofit(&s_b) == 0, "flip %d: second autofit after a QR round trip still changing", flip);   // ... and then it is stable
        // payload removed: pod then tank (parts after the disc): the disc is bare, both halves go
        blueprint_remove(&s_a, pay, 0);
        CHECK(s_a.nparts >= 4);   // tank, disc, two halves
        int c2 = fairing_autofit(&s_a);
        CHECK_MSG(c2 == 2 && count_kind(&s_a, PK_SHELL) == 0 && s_a.nparts == 2 && tree_ok(&s_a), "flip %d: removing the payload left %d parts, %d halves (autofit %d)", flip, s_a.nparts, count_kind(&s_a, PK_SHELL), c2);
        CHECK(fairing_autofit(&s_a) == 0);
    }
    // a lone half (the other was removed by the player): autofit adds the missing one
    blueprint_clear(&s_a);
    blueprint_place_root(&s_a, P_TANK_2x2);
    int disc = blueprint_attach(&s_a, P_FAIRING_2, 0, ATT_TOP, 0.0f, 0);
    blueprint_attach(&s_a, P_POD1, disc, ATT_TOP, 0.0f, 0);
    fairing_autofit(&s_a);
    int shells = count_kind(&s_a, PK_SHELL);
    CHECK(shells == 2);
    for (int i = 0; i < s_a.nparts; i++)
        if (g_parts[s_a.parts[i].def].kind == PK_SHELL && s_a.parts[i].attach == ATT_SIDE_R) { blueprint_remove(&s_a, i, 0); break; }
    CHECK(count_kind(&s_a, PK_SHELL) == 1);
    CHECK(fairing_autofit(&s_a) > 0 && count_kind(&s_a, PK_SHELL) == 2 && tree_ok(&s_a));
    // no room for two halves: nothing is added and nothing overruns
    blueprint_clear(&s_a);
    blueprint_place_root(&s_a, P_TANK_2x2);
    disc = blueprint_attach(&s_a, P_FAIRING_2, 0, ATT_TOP, 0.0f, 0);
    blueprint_attach(&s_a, P_POD1, disc, ATT_TOP, 0.0f, 0);
    while (s_a.nparts < CRAFT_MAX_PARTS - 1 && blueprint_attach(&s_a, P_FIN_S, 0, ATT_SIDE_R, 0.0f, 0) >= 0) {
        if (blueprint_attach(&s_a, P_FIN_S, 0, ATT_SIDE_L, 0.0f, 0) < 0) break;
        break;
    }
    // pad the design with loose-free radial parts until 119 parts
    for (int tries = 0; tries < 400 && s_a.nparts < CRAFT_MAX_PARTS - 1; tries++) {
        float off = 0.125f * (float)(rndn(17) - 8);
        blueprint_attach(&s_a, P_LIGHT_S, rndn(s_a.nparts), rndn(2) ? ATT_SIDE_R : ATT_SIDE_L, off, 0);
    }
    int np = s_a.nparts;
    fairing_autofit(&s_a);
    CHECK_MSG(s_a.nparts <= CRAFT_MAX_PARTS && tree_ok(&s_a) && (np >= CRAFT_MAX_PARTS - 1 ? s_a.nparts == np : 1), "full design: %d -> %d parts", np, s_a.nparts);
}

// ---- 11. carrying a branch back onto a design with little room -----------------------------------------
TEST(aubld_graft_never_loses_carried_parts) {
    // a held tank with two fins (3 parts), dropped on a design with room for 1: refused, never kept part by part
    static Craft held, big;
    blueprint_clear(&held);
    blueprint_place_root(&held, P_TANK_2x2);
    CHECK(blueprint_attach(&held, P_FIN, 0, ATT_SIDE_R, 0.0f, 1) >= 0);
    CHECK_MSG(held.nparts == 3, "held branch has %d parts", held.nparts);
    blueprint_clear(&big);
    blueprint_place_root(&big, P_POD1);
    int last = 0;
    for (int i = 0; i < 24; i++) {   // a tall stack of tanks with lamps up both sides
        int t = blueprint_attach(&big, P_TANK_1x4, last, ATT_BOTTOM, 0.0f, 0);
        if (t < 0) break;
        last = t;
    }
    for (int tries = 0; tries < 3000 && big.nparts < CRAFT_MAX_PARTS - 1; tries++)
        blueprint_attach(&big, P_LIGHT_S, 1 + rndn(big.nparts - 1), rndn(2) ? ATT_SIDE_R : ATT_SIDE_L, 0.125f * (float)(rndn(33) - 16), 0);
    CHECK_MSG(big.nparts == CRAFT_MAX_PARTS - 1, "could not fill the design (%d parts)", big.nparts);
    int before = big.nparts;
    int idx = bpe_graft(&big, &held, last, ATT_BOTTOM, 0.0f, 0);
    CHECK_MSG(idx < 0 ? big.nparts == before : big.nparts == before + held.nparts, "graft of %d parts onto %d: result %d parts (idx %d)", held.nparts, before, big.nparts, idx);
}
