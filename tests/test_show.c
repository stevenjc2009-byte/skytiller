// test_show.c - the display crafts use every buildable part, and stacked parts match in width.
#include <math.h>
#include "t.h"
#include "sim/blueprint.h"
#include "sim/parts.h"
#include "game/demo.h"
#include "game/demo_show.c"

// Widest difference (m) between two stacked parts where they touch, over one craft.
static float worst_joint(const Craft *c, int *who) {
    float worst = 0.0f;
    for (int i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        const PartDef *d = &g_parts[p->def], *o, *up, *low;
        float a;
        if (p->parent < 0 || (p->attach != ATT_TOP && p->attach != ATT_BOTTOM)) continue;
        o = &g_parts[c->parts[p->parent].def];
        up = p->attach == ATT_TOP ? d : o;
        low = p->attach == ATT_TOP ? o : d;
        // A nozzle hides in its shroud: its engine's full width is what meets the part below.
        a = up->kind == PK_ENGINE || up->kind == PK_SRB ? up->w : up->botW;
        if (fabsf(a - low->topW) > worst) { worst = fabsf(a - low->topW); *who = i; }
    }
    return worst;
}

TEST(show_crafts_build) {
    static Craft bp;
    char msg[48];
    for (int i = 0; i < demo_show_count(); i++) {
        int bad = -1, rc;
        blueprint_clear(&bp);
        rc = demo_show_build(demo_show_name(i), &bp, &bad);
        CHECK_MSG(rc == 0, "%s row %d", demo_show_name(i), bad);
        blueprint_autostage(&bp);
        msg[0] = 0;
        CHECK_MSG(blueprint_validate(&bp, msg, (int)sizeof msg), "%s: %s", demo_show_name(i), msg);
    }
}

TEST(show_crafts_use_every_part) {
    static Craft bp;
    static int used[P_COUNT];
    for (int i = 0; i < demo_show_count(); i++) {
        blueprint_clear(&bp);
        demo_show_build(demo_show_name(i), &bp, NULL);
        for (int k = 0; k < bp.nparts; k++) used[bp.parts[k].def]++;
    }
    for (int d = 0; d < P_BUILDER_COUNT; d++)
        if (g_parts[d].cat != CAT_NONE && g_parts[d].cat != CAT_LEGACY)   // legacy parts need no display craft (lane-b2 2026-12-07)
            CHECK_MSG(used[d] > 0, "%s is in no display craft", g_parts[d].name);
}

TEST(show_crafts_joints_match) {
    static Craft bp;
    for (int i = 0; i < demo_show_count(); i++) {
        int who = 0;
        float w;
        blueprint_clear(&bp);
        demo_show_build(demo_show_name(i), &bp, NULL);
        w = worst_joint(&bp, &who);
        CHECK_MSG(w < 0.11f, "%s: %s is %g m off", demo_show_name(i), g_parts[bp.parts[who].def].name, (double)w);
    }
}
