// ui.h - shared bottom-screen widgets so every scene looks the same
// (docs/art-style.md "UI": dark translucent panels, thin white icons).
// Split in two because input edges exist only in the first fixed step:
//   update(): ui_update() once per step, then ui_tap()/ui_touching() hit tests
//   draw():   ui_button()/ui_panel() draw only
#ifndef SKY_UI_H
#define SKY_UI_H

#include <stdbool.h>
#include <stdint.h>
#include "../gfx/draw.h"

#define UI_PANEL_FILL RGBA(28, 32, 38, 210)
#define UI_PANEL_EDGE RGBA(255, 255, 255, 46)
#define UI_TEXT       RGB(236, 238, 240)
#define UI_DIM        RGB(128, 134, 142)
#define UI_ACCENT     RGB(255, 168, 64)   // the one warm accent (active, selected)
#define UI_GOOD       RGB(120, 210, 130)
#define UI_BAD        RGB(235, 90, 80)

// ui_button flags
enum { UI_ON = 1, UI_DISABLED = 2, UI_ROW = 4 };   // UI_ROW: icon left, label beside it

void ui_update(void);
void ui_drop_touch(void);   // the finger down now presses nothing until it is lifted                                   // once per fixed step
bool ui_tap(float x, float y, float w, float h);        // released inside, pressed inside
bool ui_touching(float x, float y, float w, float h);   // held, started inside
int ui_touch_y(void);

void ui_panel(float x, float y, float w, float h);
// icon = SPR_UI_* index or -1; label may be NULL. Icon above label when both
// fit, else icon only. Pressed look while touched.
void ui_button(float x, float y, float w, float h, int icon, const char *label, int flags);
// Horizontal bar 0..1 (fuel, throttle, heat).
void ui_bar(float x, float y, float w, float h, float v, uint32_t col);

#endif
