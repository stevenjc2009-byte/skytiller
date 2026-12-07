// hud_bottom_int.h - shared by the bottom-screen flight HUD files: hud_bottom.c (layout,
// touch, drawing), hud_systems.c (SYSTEMS tab list), hud_icons.c (line-art icons),
// hud_gauges.c (resource gauges).
#ifndef SKY_HUD_BOTTOM_INT_H
#define SKY_HUD_BOTTOM_INT_H

#include <stdint.h>
#include "flight.h"
#include "../sim/resources.h"

typedef struct {
    PartKind kind;
    const char *name;   // button label + toast name
    int icon;           // SPR_UI_* or -1 = the part's own picture
} HudSysDef;

typedef struct {
    const HudSysDef *d;
    int def;            // a part of that kind (its picture)
} HudSysItem;

#define HUD_SYS_MAX 8   // SYSTEMS tab slots (4 x 2)

// Switchable part groups this craft carries, in button order. Returns how many (<= HUD_SYS_MAX).
int hud_sys_list(const Craft *c, HudSysItem *out);
// 0 off, 1 on / deployed, 2 chute armed (waiting for air), 3 chute open
int hud_sys_state(const Craft *c, PartKind kind);
void hud_sys_press(const HudSysItem *it);
void hud_sys_fuel_label(const Craft *c, char *buf, int n);   // FUEL: "FUEL 40%", "IN 40%", "OUT 40%"

// Where a button is (x, y, w, h): the tutorial points at them.
enum { HR_SLIDER, HR_STAGE, HR_PROGRADE, HR_RETRO, HR_WARP_UP, HR_WARP_DOWN, HR_CONTROL };
void hud_bottom_rect(int which, float out[4]);

// SAS hold mode picture (about 18 x 18 around cx, cy); dim = greyed out.
void hud_mode_icon(int mode, float cx, float cy, int dim);
// Four-way RCS puffer picture.
void hud_rcs_icon(float cx, float cy, uint32_t col);

// Gauge panel at gx, gy (272 x 42 expected).
// Jetpack fuel or the burning stage's fuel, 0..1; -1 = no engine.
float hud_fuel_frac(const Craft *c);
// res_totals(c) worked out once per draw frame and shared by the top screen and the gauges.
void hud_res_totals(const Craft *c, ResTotals *t);
void hud_draw_gauges(const Craft *c, float gx, float gy, float gw, float gh);

#endif
