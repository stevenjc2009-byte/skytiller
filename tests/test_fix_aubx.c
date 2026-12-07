// test_fix_aubx.c - agent -aubx (2026-12-07): builder undo signature must see flip / size / fill,
// FLIP on a symmetric pair leaves the pair equal, part_profile_find(NULL) is "not found".
#include <string.h>
#include "t.h"
#include "sim/craft.h"
#include "sim/parts.h"
#include "sim/bld_pure.h"
#include "sim/part_profile.h"
#include "sim/blueprint_edit.h"

static void two_parts(Craft *c) {
    memset(c, 0, sizeof *c);
    c->nparts = 2;
    c->parts[0].def = P_TANK_1x2; c->parts[0].parent = -1;
    c->parts[1].def = P_TANK_1x2; c->parts[1].parent = 0; c->parts[1].attach = ATT_TOP;
}

TEST(aubx_design_sig_sees_flip_size_fill) {
    static Craft a, b;
    two_parts(&a);
    unsigned base = bld_design_sig(&a);
    b = a; b.parts[1].flip = 1;        CHECK(bld_design_sig(&b) != base);
    b = a; b.parts[1].sizeW = 0.8f;    CHECK(bld_design_sig(&b) != base);
    b = a; b.parts[1].sizeH = 1.5f;    CHECK(bld_design_sig(&b) != base);
    b = a; b.parts[1].emptyFrac = 0.4f; CHECK(bld_design_sig(&b) != base);
    b = a;                              CHECK(bld_design_sig(&b) == base);   // equal designs still equal
    b = a; b.parts[0].paint = 3;       CHECK(bld_design_sig(&b) != base);   // existing behaviour kept
}

TEST(aubx_flip_pair_stays_mirror_consistent) {
    static Craft c;
    two_parts(&c);
    // symmetric pair, even: both flip together
    bld_flip_pair(&c, 0, 1);
    CHECK(c.parts[0].flip == 1 && c.parts[1].flip == 1);
    // pair made uneven with symmetry off (only part 0 flipped), then FLIP with symmetry on
    c.parts[0].flip = 0; c.parts[1].flip = 1;
    bld_flip_pair(&c, 0, 1);
    CHECK_MSG(c.parts[0].flip == c.parts[1].flip, "pair flips %d / %d", c.parts[0].flip, c.parts[1].flip);
    bld_flip_pair(&c, 0, 1);
    CHECK(c.parts[0].flip == c.parts[1].flip);
    // no twin: only the primary
    c.parts[0].flip = 0; c.parts[1].flip = 1;
    bld_flip_pair(&c, 0, -1);
    CHECK(c.parts[0].flip == 1 && c.parts[1].flip == 1);
    bld_flip_pair(&c, 0, -1);
    CHECK(c.parts[0].flip == 0 && c.parts[1].flip == 1);
}

TEST(aubx_part_profile_find_null) {
    CHECK(part_profile_find(NULL) == NULL);
    CHECK(part_profile_find("no_such_sprite") == NULL);
    CHECK(part_profile_find("pod1") != NULL);
}
