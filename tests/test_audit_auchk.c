// test_audit_auchk.c - findings of the static-analysis sweep (-auchk, 2026-12-07): gcc -Wall/-Wextra/-O3 flow
// warnings, -fanalyzer, cppcheck, and a -fsanitize=undefined (trap) build of the whole suite.
// Most of the sweep was noise; these are the real ones.
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "t.h"
#include "sim/craft.h"
#include "sim/debris_class.h"
#include "sim/parts.h"

// ---- part_size_normalise(): net_craft_read and the world loader call it BEFORE they check p->def < P_COUNT,
// so it indexed g_parts[] with a def of up to 255 (a remote player's bytes). A bad def must be left alone.
TEST(auchk_part_size_normalise_ignores_bad_def) {
    Part p;
    int def;
    for (def = P_COUNT; def < 256; def += 17) {
        memset(&p, 0, sizeof p);
        p.def = (uint8_t)def;
        p.sizeW = 9.0f;
        p.sizeH = 9.0f;
        part_size_normalise(&p);
        CHECK_MSG(p.sizeW == 9.0f && p.sizeH == 9.0f, "def %d: size changed to %g x %g", def, (double)p.sizeW, (double)p.sizeH);
    }
    // known-good input: a real tank is still clamped
    memset(&p, 0, sizeof p);
    p.def = P_TANK_1x1;
    p.sizeW = 9.0f;
    p.sizeH = 20.0f;
    part_size_normalise(&p);
    CHECK(p.sizeW == 3.0f && p.sizeH == TANK_LEN_MAX);
}

// ---- debris_classify(): docked() / has_gear() looped to c->nparts before the nparts > CRAFT_MAX_PARTS guard, so a
// craft with a bad count read parts[] past its end. Here the bytes just past parts[] (they belong to the next Craft
// fields) look like a live docked part; the classifier must say UNSURE (KEEP_ODD), not DOCKED.
typedef struct { Craft c; char slack[4096]; } AuChkBig;

TEST(auchk_debris_classify_never_reads_past_parts) {
    static AuChkBig b;
    Craft *c = &b.c;
    unsigned char *past = (unsigned char *)c->parts + (size_t)CRAFT_MAX_PARTS * sizeof(Part);
    DebrisCtx x = { 0, 0 };
    int i;
    memset(&b, 0, sizeof b);
    c->alive = 1;
    c->kind = CRAFT_ROCKET;
    c->uid = 4243;
    for (i = 0; i < CRAFT_MAX_PARTS; i++) {
        c->parts[i].def = (uint8_t)(i == 0 ? P_POD1 : P_TANK_1x1);
        c->parts[i].parent = (int8_t)(i - 1);
        c->parts[i].attach = i ? ATT_BOTTOM : ATT_ROOT;
        c->parts[i].stage = -1;
    }
    c->nparts = CRAFT_MAX_PARTS;
    CHECK(debris_classify(c, &x) == DC_KEEP_INTACT);             // known-good: exactly the limit is a normal ship
    past[offsetof(Part, dockWith)] = 1;                          // the "part" at index CRAFT_MAX_PARTS: alive, docked
    c->nparts = CRAFT_MAX_PARTS + 1;
    CHECK_MSG(debris_classify(c, &x) == DC_KEEP_ODD, "bad count read a part past the array: why %d", (int)debris_classify(c, &x));
}
