// builder_undo.c - undo / redo of builder edits (ring in sim/undo.c, UNDO_CAP snapshots, under 128 KB static).
// bld_undo_push() goes at the top of every edit; UNDO / REDO buttons + D-pad left / right call
// bld_undo() / bld_redo().
#include "builder.h"
#include "game.h"
#include "../sim/undo.h"

static UndoRing s_ring;
static unsigned s_seal;   // design hash when the builder was left (a different design on entry = new history)

static unsigned design_sig(const Craft *bp) {
    unsigned h = 2166136261u ^ (unsigned)bp->nparts;
    for (int i = 0; i < bp->nparts; i++) {
        const Part *p = &bp->parts[i];
        unsigned v[5] = { p->def, (unsigned)(p->parent + 1), p->attach, (unsigned)(p->stage + 1),
                          (unsigned)(int)(p->attOff * 1000.0f) };
        for (int k = 0; k < 5; k++) h = (h ^ v[k]) * 16777619u;
        if (p->paint) h = (h ^ p->paint) * 16777619u;
    }
    return h;
}

int bld_undo_push(void) {
    return undo_push(&s_ring, &g_game.blueprint, g_bld.manualStages, g_bld.nStages);
}
void bld_undo_discard(void) { undo_discard_last(&s_ring); }
void bld_undo_clear(void) { undo_clear(&s_ring); }
int bld_can_undo(void) { return undo_can_undo(&s_ring); }
int bld_can_redo(void) { return undo_can_redo(&s_ring); }

void bld_undo_seal(void) { s_seal = design_sig(&g_game.blueprint); }
void bld_undo_enter(void) {   // a design that is not the one left behind: its history is gone
    if (design_sig(&g_game.blueprint) != s_seal) undo_clear(&s_ring);
}

static void applied(int ex0, int ex1, const char *what) {
    g_bld.manualStages = ex0;
    g_bld.nStages = ex1;
    g_bld.sel = -1;
    g_bld.selStage = -1;
    g_bld.picked = -1;
    g_bld.ghostOn = 0;
    bld_after_edit();   // relayout + stats; the cameras keep their zoom and pan
    bld_toast(what, 0);
}

void bld_undo(void) {
    int e0, e1;
    if (undo_undo(&s_ring, &g_game.blueprint, g_bld.manualStages, g_bld.nStages, &e0, &e1))
        applied(e0, e1, "UNDONE");
    else bld_toast("NOTHING TO UNDO", 1);
}

void bld_redo(void) {
    int e0, e1;
    if (undo_redo(&s_ring, &g_game.blueprint, &e0, &e1)) applied(e0, e1, "REDONE");
    else bld_toast("NOTHING TO REDO", 1);
}
