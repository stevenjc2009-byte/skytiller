// fairing.h - fairings. A flat disc (PK_FAIRING, Fairing Size 1/2/3) stacks under the payload like a
// decoupler; two shell halves (PK_SHELL, P_FAIRING_SHELL) sit on its left and right side, each with
// its own size (Part.sizeW = half width, sizeH = height). Staging a half pushes it sideways off the
// craft as debris. Parts inside two intact halves are shielded.
// Since 2026-12-07 the player only places the disc: fairing_autofit (run by the builder after every
// edit) adds the two halves and fits them to the stack above, every time. Nothing new is saved: the
// halves are ordinary parts, so old designs (hand-placed halves), QR codes and netplay are unchanged.
#ifndef SKY_FAIRING_H
#define SKY_FAIRING_H

#include "craft.h"

#define FAIRING_WIDE 1.6f   // a part up to this x the disc width is wrapped (the shell widens to it)

// Height a shell needs to cover the stack above base `base` (+ room for the nose), 0 = nothing on it.
float fairing_fit_height(const Craft *c, int base);
// What a disc has to wrap: shell height (stack above + nose) and *fullW = widest part met (>= disc).
// 0 when nothing is on the disc. Walks the stack upward only (a disc on TOP of the payload wraps nothing).
float fairing_fit(const Craft *c, int base, float *fullW);
// Derives the shell of every intact disc: adds a missing half and sets both halves to fairing_fit's
// size. New halves get the other half's stage, or -1. A disc with nothing above it loses its halves
// (payload removed = shell removed; the disc stays). Returns how many things changed (0 = already
// fitted, so it is cheap to call every frame). Not for flight (parts move).
int fairing_autofit(Craft *c);
// Builder placement of a half on base `base` at ATT_SIDE_L / ATT_SIDE_R: 1 + its centre and flip
// when that side of the base is free.
int fairing_shell_slot(const Craft *c, int base, int attach, float *x, float *y, int *flip);
// Puts half s on its base (its parent): inner edge on the base centre line, bottom on the base top.
void fairing_shell_pos(const Craft *c, Part *s);
// The other half on the same base, -1 if none.
int fairing_twin(const Craft *c, int shell);
// A newly placed half takes its twin's size, else the base width and the fitted height.
void fairing_shell_new(Craft *c, int shell);
// Sets shell `shell` and its twin to full width fullW (base width .. 1.6x) and height h.
void fairing_size_shell(Craft *c, int shell, float fullW, float h);
// Recomputes PS_SHIELDED for parts inside two intact halves (called by craft_update_shielding).
void fairing_shield(Craft *c);
// Adds a left and a right half of height h on base `base` (stage `stage`). Returns 1 if added.
int fairing_add_shells(Craft *c, int base, float h, int stage);
// Old saves / designs (before 2026-12-02): a fairing part carried its own shell (Part.aux = height,
// PS_HALF = a flying half). Turns them into base + two halves (fit: size the shell to the payload,
// for designs that never stored a height). Returns how many parts changed.
int fairing_upgrade(Craft *c, int fit);

#endif
