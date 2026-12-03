// undo.c - undo / redo ring for the builder (see undo.h).
#include <string.h>
#include "undo.h"

static UndoSnap *at(UndoRing *u, int i) { return &u->snap[(u->base + i) % UNDO_CAP]; }

void undo_clear(UndoRing *u) { u->base = u->n = u->cur = u->pn = u->pcur = 0; }

static void store(UndoRing *u, const Craft *live, int ex0, int ex1) {
    if (u->n == UNDO_CAP) {   // full: the oldest goes
        u->base = (u->base + 1) % UNDO_CAP;
        u->n--;
        if (u->cur > 0) u->cur--;
    }
    UndoSnap *s = at(u, u->n++);
    s->nparts = live->nparts;
    memcpy(s->parts, live->parts, sizeof(Part) * (size_t)live->nparts);
    s->ex0 = ex0;
    s->ex1 = ex1;
}

static int same(const UndoSnap *s, const Craft *live, int ex0, int ex1) {
    return s->nparts == live->nparts && s->ex0 == ex0 && s->ex1 == ex1 &&
           memcmp(s->parts, live->parts, sizeof(Part) * (size_t)live->nparts) == 0;
}

int undo_push(UndoRing *u, const Craft *live, int ex0, int ex1) {
    u->pn = u->n;
    u->pcur = u->cur;
    if (u->cur < u->n) {
        u->n = u->cur + 1;   // S[cur] is the live design: it becomes the "before" state
    } else {
        if (u->n > 0 && same(at(u, u->n - 1), live, ex0, ex1)) return 0;
        store(u, live, ex0, ex1);
    }
    u->cur = u->n;
    return 1;
}

void undo_discard_last(UndoRing *u) {
    if (u->cur != u->n || u->n <= 0) return;
    if (u->pcur < u->pn) {   // the push stored nothing, it only cut the redo states off
        u->n = u->pn;
        u->cur = u->pcur;
        u->pn = u->pcur = 0;
    } else u->cur = --u->n;
}

int undo_can_undo(const UndoRing *u) { return u->cur > 0; }
int undo_can_redo(const UndoRing *u) { return u->cur + 1 < u->n; }

static void restore(UndoRing *u, Craft *live, int i, int *ex0, int *ex1) {
    const UndoSnap *s = at(u, i);
    live->nparts = s->nparts;
    memcpy(live->parts, s->parts, sizeof(Part) * (size_t)s->nparts);
    *ex0 = s->ex0;
    *ex1 = s->ex1;
}

int undo_undo(UndoRing *u, Craft *live, int cur0, int cur1, int *ex0, int *ex1) {
    if (u->cur <= 0) return 0;
    if (u->cur == u->n) store(u, live, cur0, cur1);   // keep the live design for REDO
    u->cur--;
    restore(u, live, u->cur, ex0, ex1);
    return 1;
}

int undo_redo(UndoRing *u, Craft *live, int *ex0, int *ex1) {
    if (!undo_can_redo(u)) return 0;
    u->cur++;
    restore(u, live, u->cur, ex0, ex1);
    return 1;
}
