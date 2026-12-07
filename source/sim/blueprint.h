// blueprint.h - building a craft from parts (builder logic, host-testable).
// A blueprint is just a Craft whose parts have local positions; state fields unused.
#ifndef SKY_BLUEPRINT_H
#define SKY_BLUEPRINT_H

#include <stddef.h>
#include "craft.h"
#include "world.h"

// Empty craft with no parts.
void blueprint_clear(Craft *bp);

// Place the first part (root) at local (0,0). Returns index or -1.
int blueprint_place_root(Craft *bp, int def);

// Half-width (m) of part `pdef`'s body at local height `off` above its centre: linear
// between botW (bottom) and topW (top); a 0 / unset topW or botW counts as w. Side parts
// sit against this surface (placement and the builder ghost share it).
float blueprint_surface_hw(int pdef, float off);
// Widest surface half-width along a side part of height h centred at `off`: the part's
// root sits clear of the parent over its whole length (a fin on a tapered pod never sinks in).
float blueprint_side_hw(int pdef, float off, float h);
// The same for a placed part P: a resized tank is a plain cylinder of its own width.
float blueprint_part_side_hw(const Part *P, float off, float h);
// Half-width of parent P where a side part `def` at height `off` touches it (legs: at the hinge hub).
float blueprint_side_hw_for(const Part *P, int def, float off);
// Side offset a landing leg really gets on parent P (its hinge hub stays on P); other parts: `off`.
float blueprint_leg_off(int def, const Part *P, float off);

// Candidate attach point for placing `def` near local point (px,py) (builder cursor,
// metres). Searches free nodes of existing parts within `radius` metres.
// On success fills parent, attach (ATT_*), offset (for radial: local y of the
// attach point on the parent's side, relative to the parent centre) and returns 1.
int blueprint_find_attach(const Craft *bp, int def, float px, float py, float radius,
                          int *parent, int *attach, float *offset);

// Why a TANK has no place on the side of the body near (px,py), or NULL when that is not the reason.
// A tank hangs on the side of a tank / adapter / gas / mono / ore body, never on a command pod or probe;
// the builder shows this text when a dropped tank finds no node beside a pod.
const char *blueprint_side_refusal(const Craft *bp, int def, float px, float py, float radius);

// Attach `def` to parent at the given node. If `symmetry` and the attach is
// radial (SIDE_L/R), also attaches a mirrored twin on the opposite side.
// Returns index of the (first) new part or -1 (no room / overlapping / invalid).
// New parts get stage -1; call blueprint_autostage afterwards.
int blueprint_attach(Craft *bp, int def, int parent, int attach, float offset, int symmetry);

// Place / search with this part's own size (a resized tank being carried) instead of the
// catalogue size; NULL = catalogue again. Set it right around the call.
void blueprint_place_like(const Part *p);
float blueprint_new_w(int def);   // size the part being placed has
float blueprint_new_h(int def);

// Remove part i and everything attached below it in the tree (children, recursively),
// and its symmetry twin's subtree when `symmetry`. Root removal clears everything.
void blueprint_remove(Craft *bp, int i, int symmetry);

// Index of the topmost part whose rectangle contains (px,py), or -1.
int blueprint_pick(const Craft *bp, float px, float py);

// Same, but a miss falls back to the closest part within `slop` metres of the point.
int blueprint_pick_slop(const Craft *bp, float px, float py, float slop);
// Forgiving touch pick (blueprint_pick.c): each part counts as at least 2*minHalf m wide and tall,
// the smallest box under the point wins (a lamp on a tank beats the tank), shell halves last.
int blueprint_pick_min(const Craft *bp, float px, float py, float minHalf);

// Hand-staged design: give every unstaged stageable part (stage -1) one new stage placed
// before the first stage holding a parachute (after everything if no parachute), shifting
// the chute stages up. Existing stages keep their order.
void blueprint_stage_new(Craft *bp);

// Recompute every part's local x,y from the tree (parents first; roots stay where they are) — call after edits.
void blueprint_layout(Craft *bp);
// Re-stack a flying craft's parts on their nodes after part sizes changed (old saves, e.g. the
// 2026-12-02 taller engines). Roots stay put, then everything shifts so the lowest point stays
// where it was; mass/com refreshed, parked anchor kept. Returns 1 if anything moved.
int craft_relayout(Craft *c);

// Assign stages automatically: bottom-most engines fire first, then each decoupler
// above them with the engines above it, parachutes last; legs and fairings get their own
// stage after the engines above them. Matches what a player expects by default.
void blueprint_autostage(Craft *bp);

// Move part i to another stage (creates/compacts stage numbers).
void blueprint_set_stage(Craft *bp, int i, int stage);

// Validate for launch. Returns 1 if OK, else 0 and writes a short reason into msg
// (e.g. "NEEDS A COMMAND POD", "NO PARTS", "PARTS NOT CONNECTED").
int blueprint_validate(const Craft *bp, char *msg, int msgLen);

// Save / load as a small text file. Return 0 on success.
int blueprint_save(const Craft *bp, const char *path);
int blueprint_load(Craft *bp, const char *path);
// The same text for a writer of its own (the builder's background save): file version of this
// design (3 when it is in several pieces) and one part's line, snprintf style.
int blueprint_text_ver(const Craft *bp);
int blueprint_part_line(char *buf, size_t cap, const Part *p, int ver);

// Turn a blueprint into a live craft standing on the Earth launch pad at time t
// (fuel full, temps ambient, crew = sum of seats, throttle 0, sas on).
void blueprint_spawn(const Craft *bp, Craft *out, double t, int uid, int pad);   // pad 0 = the first launch pad, 1 = the multiplayer one

#endif
