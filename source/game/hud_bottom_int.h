// hud_bottom_int.h - shared by the bottom-screen flight HUD files: hud_bottom.c (layout,
// touch, drawing), hud_systems.c (SYSTEMS tab list), hud_icons.c (line-art icons),
// hud_gauges.c (resource gauges).
#ifndef SKY_HUD_BOTTOM_INT_H
#define SKY_HUD_BOTTOM_INT_H

#include <stdint.h>
#include "flight.h"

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

// SAS hold mode picture (about 18 x 18 around cx, cy); dim = greyed out.
void hud_mode_icon(int mode, float cx, float cy, int dim);
// Four-way RCS puffer picture.
void hud_rcs_icon(float cx, float cy, uint32_t col);

// Gauge panel at gx, gy (272 x 42 expected).
void hud_draw_gauges(const Craft *c, float gx, float gy, float gw, float gh);

#endif
