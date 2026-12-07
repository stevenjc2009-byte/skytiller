// dock_xfer.h - the TRANSFER FUEL submenu of the flight HUD SYSTEMS tab, as plain data: where its
// four buttons are, what a tap on each does, and the words on them. The drawing and touch reading
// live in game/hud_xfer.c; this part has no screen in it, so the host tests run it. Host-compilable.
//   CURRENT -> DOCKED   fuel out of this ship (the half holding part 0) into the docked ship(s)
//   DOCKED -> CURRENT   fuel out of the docked ship(s) into this ship
//   STOP                switch the move off          BACK   close the submenu (a move keeps going)
// Tapping the way that is already running stops it. See dock_fuel.h for the rules and rates.
#ifndef SKY_DOCK_XFER_H
#define SKY_DOCK_XFER_H

#include "craft.h"

enum { XFER_BTN_OUT, XFER_BTN_IN, XFER_BTN_STOP, XFER_BTN_BACK, XFER_BTN_N };

typedef struct { float x, y, w, h; } XferRect;   // bottom screen (320 x 240), right-handed layout

XferRect dock_xfer_rect(int btn);
// Button under a touch point, or -1.
int dock_xfer_hit(float x, float y);
// Header line over the buttons: "THIS 85%  DOCKED 20%".
void dock_xfer_header(const Craft *c, char *buf, int n);
// Second line of a way button. *lit = 1 while that way runs, *refused = 1 when it cannot start now.
void dock_xfer_status(const Craft *c, int btn, int player, char *buf, int n, int *lit, int *refused);
// A tap on a button. Returns 1 when the submenu should close (BACK). *why = a refusal to show.
int dock_xfer_press(Craft *c, int btn, int player, const char **why);
// The submenu exists only while c holds a docked pair with tanks on both sides.
int dock_xfer_available(const Craft *c);

#endif
