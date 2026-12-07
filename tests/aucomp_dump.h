// aucomp_dump.h - a loaded design / world as text lines, for test_compat_aucomp.c AND for the generator
// build/aucomp_old/gen_old.c, which is built against the 0.3.1 sources (git 3a035c8): so only fields that
// 0.3.1 already had belong here. Builds on compat020_dump.h (the fields 0.2.0 had) and adds the ones of
// 0.2.1..0.3.1: paint, teleported, drive, pad, saveName and the goals of every body.
#ifndef SKY_AUCOMP_DUMP_H
#define SKY_AUCOMP_DUMP_H

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "compat020_dump.h"
#pragma GCC diagnostic pop

#define AC_UNUSED __attribute__((unused))

AC_UNUSED static void ac_craft(C020Out *o, const char *t, const Craft *c) {
    c020_craft(o, t, c);
    c020_line(o, "%s extra tele %d drive %.9g %d", t, c->teleported, (double)c->driveM, c->driveBody);
    for (int i = 0; i < c->nparts; i++) c020_line(o, "%s p%d paint %d", t, i, c->parts[i].paint);
}

AC_UNUSED static void ac_world(C020Out *o, const World *w, const Craft *bp) {
    c020_line(o, "w time %.17g active %d flags %d warp %d nextUid %d pad %d name [%s]", w->time, w->active,
              w->nflags, w->warpIndex, w->nextUid, w->pad, w->saveName);
    for (int i = 0; i < BODY_COUNT; i++) c020_line(o, "w goals %d %u", i, (unsigned)w->goals[i]);
    for (int i = 0; i < w->nflags; i++)
        c020_line(o, "flag %d %d %.17g [%s]", i, w->flags[i].body, w->flags[i].ang, w->flags[i].label);
    for (int i = 0; i < WORLD_MAX_CRAFTS; i++) {
        char t[8];
        snprintf(t, sizeof t, "c%d", i);
        if (w->crafts[i].alive) ac_craft(o, t, &w->crafts[i]);
    }
    ac_craft(o, "bp", bp);
}

#endif
