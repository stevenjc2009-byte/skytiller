// mapview_shipbtn.h - which buttons the map's ship pop-up (mapview_ship.c) has for a craft, and where they
// sit inside it. Header-only: tests/test_ui4.c.
//   CONTROL SHIP  a craft of mine that can be flown next (world_can_take)
//   KEEP / UNKEEP any craft that is not an astronaut: mine at once, another player's asked of his console
//                 (netsync_keep). A foreign craft, and a piece of my own debris, get KEEP alone.
#ifndef SKY_MAPVIEW_SHIPBTN_H
#define SKY_MAPVIEW_SHIPBTN_H

#include "../sim/world.h"
#include "../sim/world_take.h"

#define MVSB_PW 112.0f
#define MVSB_PH 42.0f               // name + one button
#define MVSB_PH_KEEP 66.0f          // name + CONTROL SHIP + KEEP
#define MVSB_BTN_H 22.0f
#define MVSB_BTN_DX 4.0f            // button x inside the pop-up; its width is MVSB_PW - 2 * MVSB_BTN_DX
#define MVSB_CONTROL_Y 16.0f

// Another console flies it: KEEP is asked of that console.
static inline int mvsb_foreign(const World *w, int i) {
    const Craft *c = &w->crafts[i];
    return i != w->active && c->alive && c->remote && c->kind != CRAFT_ASTRONAUT;
}
// Own debris with nothing to fly: the pop-up offers KEEP only.
static inline int mvsb_own_debris(const World *w, int i) {
    const Craft *c = &w->crafts[i];
    return i != w->active && c->alive && !c->remote && c->kind == CRAFT_DEBRIS && !c->needSplit;
}
static inline int mvsb_ok(const World *w, int i) { return world_can_take(w, i) || mvsb_own_debris(w, i) || mvsb_foreign(w, i); }
static inline int mvsb_has_control(const World *w, int i) { return world_can_take(w, i); }
static inline int mvsb_has_keep(const World *w, int i) { return w->crafts[i].kind != CRAFT_ASTRONAUT; }
static inline float mvsb_height(const World *w, int i) {
    return mvsb_has_control(w, i) && mvsb_has_keep(w, i) ? MVSB_PH_KEEP : MVSB_PH;
}
static inline float mvsb_keep_y(const World *w, int i) { return mvsb_has_control(w, i) ? 40.0f : MVSB_CONTROL_Y; }

#endif
