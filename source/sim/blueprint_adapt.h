// blueprint_adapt.h - SFS-style width match for a freshly attached catalogue tank (2026-12-07):
// a Tank 1x2 hung under a Tank 2x4 takes the 2 m class width of the joint it sits on, so a stack
// looks continuous. Pure sim, host-tested in tests/test_builder_stage2.c. No save-format change: the
// adapted width is an ordinary Part.sizeW. Length never changes; fuel and mass follow the volume.
#ifndef SKY_BLUEPRINT_ADAPT_H
#define SKY_BLUEPRINT_ADAPT_H

#include "craft.h"

// Width (m) of parent `parent`'s joint on the node an ATT_TOP / ATT_BOTTOM child hangs on (a resized
// tank: its own width; an upside-down part: its joints swapped). Returns 0 if the part has no such
// joint of known width (then nothing adapts).
int bpa_joint_width(const Craft *bp, int parent, int attach, float *w);

// Adapt part idx: only a fresh catalogue tank (sizeW == 0 and sizeH == 0) stacked on a TOP / BOTTOM
// node. Its width becomes the nearest class width (0.6 / 1.2 / 2 / 3 m) to the joint above or
// below it; length is kept and the fuel refilled to the new volume. A tank already the right width
// stays as it is (sizeW 0). Not done when the wider tank would sink into another part.
// Returns 1 if the part changed.
int bpa_adapt_tank(Craft *bp, int idx);

// Adapt every part with index >= from (the parts one blueprint_attach just added, twin included).
// Lays the design out again when something changed. Returns how many changed.
int bpa_adapt_from(Craft *bp, int from);

#endif
