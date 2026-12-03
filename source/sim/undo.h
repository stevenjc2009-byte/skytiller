// undo.h - undo / redo history of whole-design snapshots for the rocket builder.
// A static ring of UNDO_CAP snapshots (no malloc); each holds the part array (+ two ints the
// caller wants kept, e.g. manual-stage flag and stage rows). Pure C, host-tested in tests/test_undo.c.
//
// Model: chronological list of states S[0..n-1] and a cursor `cur`. cur == n: the live design is
// newer than everything stored. cur < n: the live design equals S[cur].
#ifndef SKY_UNDO_H
#define SKY_UNDO_H

#include "craft.h"

#define UNDO_CAP 18   // snapshots held (= 17 undo steps when nothing was undone yet); 25 until the
                      // part limit went 64 -> 120 (2026-12-02): 18 keeps the ring under 128 KB

typedef struct {
    Part parts[CRAFT_MAX_PARTS];
    int nparts;
    int ex0, ex1;               // caller extras, handed back on undo / redo
} UndoSnap;

typedef struct {
    UndoSnap snap[UNDO_CAP];
    int base;                   // ring slot of S[0]
    int n, cur;
    int pn, pcur;               // n, cur before the last push (undo_discard_last puts them back)
} UndoRing;

void undo_clear(UndoRing *u);
// Call BEFORE an edit with the live design. Drops any redo states. Returns 1 if a snapshot was
// taken, 0 if it equals the one already on top (an edit that changed nothing).
int undo_push(UndoRing *u, const Craft *live, int ex0, int ex1);
// Forget the snapshot the last undo_push took (the edit turned out to change nothing): the REDO
// steps that push dropped come back too. Only straight after the push.
void undo_discard_last(UndoRing *u);
int undo_can_undo(const UndoRing *u);
int undo_can_redo(const UndoRing *u);
// Restore the previous / next design into `live` (parts + nparts only; the caller relayouts).
// Return 1 and fill *ex0 / *ex1, or 0 when there is nothing to do.
int undo_undo(UndoRing *u, Craft *live, int cur0, int cur1, int *ex0, int *ex1);
int undo_redo(UndoRing *u, Craft *live, int *ex0, int *ex1);

#endif
