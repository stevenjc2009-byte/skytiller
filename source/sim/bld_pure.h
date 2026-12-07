// bld_pure.h - small pure builder helpers kept out of source/game so the host tests can reach them
// (builder_undo.c and builder_edit.c call these).
#ifndef SKY_BLD_PURE_H
#define SKY_BLD_PURE_H

#include "craft.h"

// Hash of everything the builder's undo history is tied to: part kinds, links, stages, offsets,
// paint, flip and own size / fill. A design that differs in any of them is a different design.
unsigned bld_design_sig(const Craft *bp);

// FLIP on part i: toggles it, and a symmetry twin m (>= 0) is set to the SAME new state (up-down
// flip is the same direction on both sides), so the pair stays mirror-consistent even when it was
// uneven before (flipped one at a time with symmetry off).
void bld_flip_pair(Craft *bp, int i, int m);

#endif
