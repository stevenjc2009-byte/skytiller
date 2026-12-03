// blueprint_edit.h - builder edits on a blueprint that move ONE part (not its subtree)
// and edit the stage list. Pure C, host-tested in tests/test_builder_edit.c.
//
// Detaching part P leaves everything else exactly where it is: a gap stays where P was.
//  - P's surface parts (fins, legs, side clamps and what hangs on them) and its fairing
//    halves come WITH it.
//  - Parts stacked on its top or bottom, and a booster on a side clamp P, stay behind: each
//    that was held by P becomes the root of its own loose piece (blueprint_join.h).
//  - A part that (with its surface parts) is the whole design cannot be detached.
#ifndef SKY_BLUEPRINT_EDIT_H
#define SKY_BLUEPRINT_EDIT_H

#include "craft.h"

// 1 if part i can be detached on its own (it would leave something behind).
int bpe_can_detach(const Craft *bp, int i);

// Detach part i as above. `held` (may be NULL) receives P as held->parts[0] (parent -1)
// plus the parts that had to come with it (parents remapped, parents before children).
// With `symmetry`, P's mirror twin (an off-centre part with a same-def mirror, as
// blueprint_remove picks it) is detached the same way and discarded.
// map (may be NULL, CRAFT_MAX_PARTS ints): old index -> new index, -1 = taken out.
// Returns the number of parts taken out of bp (0 = refused, bp unchanged).
int bpe_detach(Craft *bp, int i, int symmetry, Craft *held, int *map);

// The same for the whole loose piece part i belongs to: held->parts[0] is its end facing the
// main piece. With `symmetry` the mirrored loose piece goes too. Refuses (0) the main piece.
int bpe_detach_piece(Craft *bp, int i, int symmetry, Craft *held, int *map);

// Move the loose piece part i belongs to (with `symmetry` its mirrored piece too, mirrored).
// Returns the pieces moved; 0 = refused (the main piece, or it would sink into another piece).
int bpe_move_piece(Craft *bp, int i, float dx, float dy, int symmetry);

// Attach a held part (from bpe_detach) at a node of bp with blueprint_attach's rules
// (node check, overlap check with every part that comes along, symmetry twin), keeping its stage and flip; the parts
// that came with it follow under it (and under the twin, mirrored). Returns the new
// index of held->parts[0] or -1 (refused, bp unchanged).
int bpe_graft(Craft *bp, const Craft *held, int parent, int attach, float off, int symmetry);

// ---- stage list (stage numbers 0..n-1, 0 fires first; empty stages are allowed) ----
// Rows to show: max(n, highest used stage + 1).
int bpe_stage_rows(const Craft *bp, int n);
// Insert an empty stage at position `at` (clamped to 0..n): stages >= at move up one.
// Returns the new row count (n + 1).
int bpe_stage_insert(Craft *bp, int n, int at);
// Delete stage s: its parts become unstaged (-1), later stages move down one.
// Returns the new row count (n - 1; n if s is out of range).
int bpe_stage_delete(Craft *bp, int n, int s);
// Move stage `from` to position `to`; the stages between shift by one to make room.
void bpe_stage_move(Craft *bp, int from, int to);
// Toggle part i in stage s: not in s -> moved into s; in s -> unstaged (-1).
// Returns the part's new stage, or -2 if the part has no stage (not stageable).
int bpe_stage_toggle(Craft *bp, int i, int s);
// Stageable parts with no stage.
int bpe_unstaged(const Craft *bp);
// Give every unstaged stageable part with index >= from one new stage before the first
// parachute stage (after everything if none) - blueprint_stage_new for new parts only.
void bpe_stage_new_from(Craft *bp, int from);

// Mirror twin of part i for symmetry edits: an off-centre part with a same-def part at
// the mirrored position, else -1.
int bpe_twin(const Craft *bp, int i);

#endif
