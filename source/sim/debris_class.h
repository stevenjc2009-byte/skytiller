// debris_class.h - what counts as DEBRIS the player may sweep away (debug menu CLEAR ALL DEBRIS), and the
// KEEP mark that protects a craft (space station, satellite). Pure, host-compilable, no game includes.
// Not to be confused with debris.h (loose panel / antenna shards).
//
// debris_classify() answers with a reason. The first row that matches wins, top to bottom. When unsure: KEEP.
//
//   reason          result  row matches when
//   --------------  ------  ------------------------------------------------------------------------------
//   DC_NOT_A_CRAFT  keep    slot empty / not alive
//   DC_KEEP_REMOTE  keep    another player's craft (c->remote): only its owner's console may touch it
//   DC_KEEP_ACTIVE  keep    the craft flown now (ctx.active)
//   DC_KEEP_MARKED  keep    the player marked it KEEP (craft_kept)
//   DC_KEEP_EVA     keep    an astronaut walking or floating (CRAFT_ASTRONAUT)
//   DC_KEEP_PENDING keep    waiting to be split (needSplit): the sim has not finished with it
//   DC_KEEP_CREW    keep    crew aboard (c->crew > 0)
//   DC_KEEP_DOCKED  keep    joined to another ship (a docked part, or docked ships on it)
//   DC_KEEP_PAD     keep    at rest in the launch pad / runway zone (ctx.onPad) with landing gear (leg or
//                           wheel) still on it, not a wreck: a landed stage, not crash litter
//   DC_DEL_WRECK    DELETE  destroyedFlag: its last command part was lost
//   DC_DEL_FLAGGED  DELETE  kind CRAFT_DEBRIS (the sim made it debris), at least DEBRIS_FRAGMENT_PARTS parts
//   DC_DEL_FRAGMENT DELETE  kind CRAFT_DEBRIS with fewer than DEBRIS_FRAGMENT_PARTS parts (a split-off piece)
//   DC_DEL_NO_POD   DELETE  a ship (CRAFT_ROCKET) with no live pod or probe at all (sim should not make one)
//   DC_DEL_EMPTY    DELETE  alive with no parts
//   DC_KEEP_ODD     keep    has a pod or probe but the parts do not form one connected tree: unsure
//   DC_KEEP_INTACT  keep    has a live pod or probe and one connected structure: a ship, crewed or not
//
// Not deleted on purpose: an uncrewed ship with an intact pod, however damaged. "Half a ship that still has
// its pod" cannot be told from a small ship: the world stores no original part count, and a split always
// leaves connected pieces. The player marks those KEEP, or flies to them.
//
// Other code removes debris too: world_cull (30 km from the flown craft), world_evict_slot / drop_my_debris
// (world full), world_clear_debris. They only ever take kind CRAFT_DEBRIS, and they all spare the same craft:
// the KEEP mark (craft_kept), any craft with crew aboard (a crewed abandoned ship is never swept or evicted
// while someone is in it), and one still waiting to be split (needSplit). The ship-dropping pass of
// world_evict_slot (unmanned rocket, last resort) spares KEEP as well.
#ifndef SKY_DEBRIS_CLASS_H
#define SKY_DEBRIS_CLASS_H

#include "world.h"

#define DEBRIS_FRAGMENT_PARTS 4   // a debris craft with fewer parts than this is reported as a FRAGMENT

typedef enum {
    DC_NOT_A_CRAFT = 0,
    DC_KEEP_REMOTE, DC_KEEP_ACTIVE, DC_KEEP_MARKED, DC_KEEP_EVA, DC_KEEP_PENDING, DC_KEEP_CREW,
    DC_KEEP_DOCKED, DC_KEEP_PAD,
    DC_DEL_WRECK, DC_DEL_FLAGGED, DC_DEL_FRAGMENT, DC_DEL_NO_POD, DC_DEL_EMPTY,
    DC_KEEP_ODD, DC_KEEP_INTACT,
    DC_COUNT
} DebrisWhy;

typedef struct {
    int active;   // this craft is the one flown now
    int onPad;    // it rests in the launch pad / runway zone (the caller knows the ground, see dbg_on_pad)
} DebrisCtx;

// 1 = the craft carries the player's KEEP mark.
static inline int craft_kept(const Craft *c) { return c->keepUid != 0 && c->keepUid == c->uid; }
// Set / clear the mark.
static inline void craft_set_kept(Craft *c, int on) { c->keepUid = on ? c->uid : 0; }

DebrisWhy debris_classify(const Craft *c, const DebrisCtx *x);
// Same for slot i of w (the active craft is known from w).
DebrisWhy debris_classify_slot(const World *w, int i, int onPad);
// 1 = this reason means the craft may be removed.
int debris_is_junk(DebrisWhy why);
// Short upper-case reason for the screen (fits 20 characters).
const char *debris_why_text(DebrisWhy why);

#endif
