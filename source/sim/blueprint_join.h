// blueprint_join.h - designs with gaps. Deleting a middle part leaves the parts above and
// below where they are (blueprint_edit.h), so a design can hold several separate pieces: each
// piece is a tree with its own root (parent -1, ATT_ROOT, its own x,y). These helpers count
// the pieces, join pieces that touch again and keep them from sinking into each other.
// Pure C, host-tested in tests/test_builder_gap.c.
#ifndef SKY_BLUEPRINT_JOIN_H
#define SKY_BLUEPRINT_JOIN_H

#include "craft.h"

#define BPJ_TOL 0.04f   // m: ends this close count as touching

// Number of separate pieces. root (may be NULL, CRAFT_MAX_PARTS ints): each part's root part.
int bpj_pieces(const Craft *bp, int *root);

// Root of the main piece: the one with the first command part (part 0's piece if none).
int bpj_main(const Craft *bp);

// Make part r the root of its piece without moving anything (stack links are turned round).
// Returns 0 and changes nothing if a side link is in the way. Parts are NOT re-ordered.
int bpj_reroot(Craft *bp, int r);

// Put parents before children (otherwise index order). map (may be NULL): old -> new index.
void bpj_sort(Craft *bp, int *map);

// Join every pair of pieces that touch: a free bottom node against a free top node, or a side
// clamp's outer side against a booster. map (may be NULL): old -> new index.
// Returns the number of joins; 0 = nothing changed. Lay the design out again after a join.
int bpj_join(Craft *bp, int *map);

// Move loose pieces straight up or down until they no longer sink into other pieces (a tank
// next to the gap was made longer). Returns 1 if a piece moved.
int bpj_push(Craft *bp);

// Do the part boxes of a and b overlap (builder rule: more than 3 cm; fairing halves never)?
int bpj_overlap(const Part *a, const Part *b);

#endif
