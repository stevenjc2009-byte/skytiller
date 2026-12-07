// part_flip.h - the builder's FLIP button (2026-12-07): it turns a STACK part upside down (a vertical
// mirror). Before that, FLIP was a left-right mirror that only changed the art of a stack part; a
// side (radial) part still uses Part.flip as the side it sits on (L/R) and keeps doing so.
//
// Which parts may be flipped: both stack ends present, not a side part, not a fairing half, and a kind
// whose flip is only a look + the taper (tanks, adapters, batteries...). Parts with a front (engines,
// pods, cones, heat shields, chutes, docks...) refuse: the sim would not follow the art.
// A vertically flipped adapter has the geometry of the matching FLARE part (the FLARE parts are the
// same shapes, now only in the LEGACY tab): blueprint_part_side_hw mirrors the side-surface offset.
//
// COMPAT (res_cat_report section 5, Option A): data written before the bump holds LEFT-RIGHT flips
// on stack parts, which mean nothing now. flip_legacy_clear() says when a loader must clear them.
// It is OFF until the lead does the format bump (FLIP_VERT_LIVE), see the list below.
#ifndef SKY_PART_FLIP_H
#define SKY_PART_FLIP_H

#include "craft.h"

// 1 when the builder may flip part `def` upside down.
int part_flip_ok(int def);
// Toast for a refused flip (builder button / menu), NULL when the part may flip.
const char *part_flip_refusal(int def);
// 1 when part p is turned upside down: Part.flip set on a part that may flip. A flip bit on any other
// stack part (an old left-right mirror) means nothing.
int part_vflip(const Part *p);

// ---- format compat: the lead switches this on together with the version bumps ----
// 1. FLIP_VERT_LIVE -> 1 (below).      2. text save version 4 -> 5 (blueprint_io.c: write + accept 1..5).
// 3. QR format -> 6 (format 5 was taken by patterned paint), written whenever a part is flipped (old reader refuses it); QR < 6 is read as legacy.
// 4. WSFMT_VERSION 9 -> 10 (worldsave_fmt.h).   5. NET_PROTO_VER 3 -> 4 (net_proto.h; no old net data can arrive after that).
// DONE 2026-12-07 (lead): all five are in.
#define FLIP_VERT_LIVE 1
#define FLIP_VERT_FIRST_TEXT 5
#define FLIP_VERT_FIRST_QR 6
#define FLIP_VERT_FIRST_WSFMT 10
typedef enum { FLIPSRC_TEXT, FLIPSRC_QR, FLIPSRC_WORLD } FlipSrc;

// 1 when data of that version predates the vertical flip (ignores the FLIP_VERT_LIVE switch).
int flip_data_is_old(FlipSrc src, int version);
// 1 when a loader must clear the stack-part flips of data of that version (live switch AND old data).
int flip_legacy_clear(FlipSrc src, int version);
// Clears Part.flip on a stack part (radial / shell flips are the side: kept). Returns 1 when it cleared one.
int flip_clear_part(Part *p);
// The same on every part of a craft. Returns how many were cleared.
int flip_clear_stack(Craft *c);
// 1 when any part of the craft is turned upside down (writers then use the new text / QR version).
int craft_has_vflip(const Craft *c);
// Test hook: the live switch at run time (default FLIP_VERT_LIVE).
void flip_set_live(int on);

#endif
