// mapview_ship.c - tap on a ship of yours on the map (ASK-3): a small pop-up beside it with
// its name, CONTROL SHIP, which takes control of it, and KEEP / UNKEEP (debris_class.h): a KEEP craft
// is never swept away by the debug menu's CLEAR ALL DEBRIS. A piece of debris of mine (nothing to fly)
// gets the pop-up too, with KEEP alone, so a station without a pod can be marked. Another player's craft
// (a ship or debris) gets KEEP alone as well: it is asked of his console (netsync_keep, mapview_shipbtn.h).
#include <math.h>
#include <stdio.h>
#include "mapview_int.h"
#include "mapview_shipbtn.h"
#include "flight.h"
#include "flight_ap.h"
#include "netgame.h"
#include "netplay.h"
#include "worldsave_fmt.h"
#include "../gfx/draw.h"
#include "../platform/log.h"
#include "../sim/debris_class.h"
#include "../sim/world_take.h"
#include "../ui/ui.h"

#define PW MVSB_PW
#define DEBRIS_TAP_PX 9.0f     // a piece of debris must be tapped closely: orbit lines run beside it
#define TAP_PX 14.0f          // finger radius of an icon
#define REACH_MAX 50.0f       // ... of a ship drawn at its real size

static int s_uid = -1;        // the ship the pop-up is for

int mv_ship_open(void) { return s_uid >= 0; }
void mv_ship_close(void) { s_uid = -1; }

static int ship_ok(const World *w, int i) { return mv_craft_ok(w, i) && mvsb_ok(w, i); }
// Buttons: CONTROL (a ship, an astronaut) and KEEP (a ship, debris; an astronaut is never swept away).
static int has_control(const World *w, int i) { return mvsb_has_control(w, i); }
static int has_keep(const World *w, int i) { return mvsb_has_keep(w, i); }
static float pop_h(const World *w, int i) { return mvsb_height(w, i); }
static float keep_y(const World *w, int i) { return mvsb_keep_y(w, i); }

static int ship_index(const World *w) {
    int i;
    if (s_uid < 0) return -1;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w->crafts[i].uid == s_uid && ship_ok(w, i)) return i;
    return -1;
}

static int ship_box(const World *w, const MvFrame *f, Vec2f *box, Vec2f *pt, int *idx) {
    *idx = ship_index(w);
    if (*idx < 0) return 0;
    *pt = camera_to_screen(&f->cam, w->crafts[*idx].pos);
    *box = mvg_popup_at(pt->x, pt->y, PW, pop_h(w, *idx), MV_W, MV_BAR_Y - 3.0f);
    return mv_on_screen(*pt, 20.0f);
}

int mv_ship_hit(const World *w, int x, int y) {
    MvFrame f;
    Vec2f b, p;
    int i;
    if (s_uid < 0 || !w) return 0;
    mv_frame(&f, w);
    return ship_box(w, &f, &b, &p, &i) && (float)x >= b.x && (float)x < b.x + PW && (float)y >= b.y && (float)y < b.y + pop_h(w, i);
}

int mv_ship_tap(const World *w, int x, int y) {
    MvFrame f;
    float best = 1e9f;
    int i, pick = -1;
    mv_frame(&f, w);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        Vec2f p;
        float d, r;
        if (!ship_ok(w, i)) continue;
        p = camera_to_screen(&f.cam, w->crafts[i].pos);
        if (!mv_on_screen(p, 0.0f)) continue;
        r = clampf(w->crafts[i].halfExtent * f.sc, w->crafts[i].kind != CRAFT_DEBRIS ? TAP_PX : DEBRIS_TAP_PX, REACH_MAX);
        d = hypotf((float)x - p.x, (float)y - p.y);
        if (d <= r && d < best) { best = d; pick = i; }
    }
    if (pick < 0) return 0;
    s_uid = w->crafts[pick].uid;
    log_printf("map: ship pop-up '%s' d=%.1f", w->crafts[pick].name, (double)best);
    return 1;
}

static void take(World *w, int i) {
    char nm[24], b[40];
    flight_ap_stop(0);
    mv_warp_stop(w, NULL);
    if (!netplay_fly(w, i)) return;
    if (g_map.follow >= 0) mv_follow_craft(w, i);
    mv_select_craft(w, i);
    wsfmt_display_name(nm, (int)sizeof nm, w->crafts[i].name, "CRAFT");
    snprintf(b, sizeof b, "SWITCHED TO %s", nm);
    flight_msg_drop("CRASHED");   // another craft is flown now
    flight_msg(b, UI_GOOD);
    log_printf("map: control craft %d '%s'", i, w->crafts[i].name);
}

// Another player's craft: asked of his console; the change shows with that craft's next CRAFT.
static void keep_ask(World *w, int i) {
    Craft *c = &w->crafts[i];
    NetSync *s = netgame_sync();
    char nm[24], b[40];
    int on = !craft_kept(c);
    wsfmt_display_name(nm, (int)sizeof nm, c->name, "CRAFT");
    if (!s || !netsync_keep(s, (uint32_t)c->uid, on)) {
        flight_msg("KEEP: NO CONNECTION", UI_BAD);
        return;
    }
    snprintf(b, sizeof b, on ? "KEEP ASKED: %.16s" : "KEEP OFF ASKED: %.12s", nm);
    flight_msg(b, UI_ACCENT);
    log_printf("map: keep %s asked of craft %d '%s' (player %d)", on ? "on" : "off", i, c->name, c->remote);
}

static void keep_toggle(World *w, int i) {
    Craft *c = &w->crafts[i];
    char nm[24], b[40];
    if (c->remote) { keep_ask(w, i); return; }
    craft_set_kept(c, !craft_kept(c));
    wsfmt_display_name(nm, (int)sizeof nm, c->name, "CRAFT");
    snprintf(b, sizeof b, craft_kept(c) ? "KEEP: %.20s" : "KEEP OFF: %.16s", nm);
    flight_msg(b, craft_kept(c) ? UI_GOOD : UI_ACCENT);
    log_printf("map: keep %s craft %d '%s'", craft_kept(c) ? "on" : "off", i, c->name);
}

void mv_ship_update(World *w, int own) {
    MvFrame f;
    Vec2f b, p;
    int i;
    if (s_uid < 0) return;
    mv_frame(&f, w);
    if (!ship_box(w, &f, &b, &p, &i)) { s_uid = -1; return; }
    if (own && has_control(w, i) && ui_tap(b.x + MVSB_BTN_DX, b.y + MVSB_CONTROL_Y, PW - 2.0f * MVSB_BTN_DX, MVSB_BTN_H)) {
        take(w, i);
        s_uid = -1;
    } else if (own && has_keep(w, i) && ui_tap(b.x + MVSB_BTN_DX, b.y + keep_y(w, i), PW - 2.0f * MVSB_BTN_DX, MVSB_BTN_H)) {
        keep_toggle(w, i);
    }
}

void mv_ship_draw(const MvFrame *f) {
    Vec2f b, p;
    char nm[24];
    int i;
    if (!ship_box(f->w, f, &b, &p, &i)) return;
    mv_ring((double)p.x, (double)p.y, 9.0, UI_ACCENT);
    draw_panel(b.x, b.y, PW, pop_h(f->w, i), RGBA(18, 22, 30, 245), UI_ACCENT);
    wsfmt_display_name(nm, (int)sizeof nm, f->w->crafts[i].name, "CRAFT");
    font_draw(b.x + PW * 0.5f, b.y + 5.0f, 1.0f, UI_TEXT, FONT_CENTER, nm);
    if (has_control(f->w, i))
        ui_button(b.x + MVSB_BTN_DX, b.y + MVSB_CONTROL_Y, PW - 2.0f * MVSB_BTN_DX, MVSB_BTN_H, -1,
                  f->w->crafts[i].kind == CRAFT_ASTRONAUT ? "CONTROL" : "CONTROL SHIP", 0);
    if (has_keep(f->w, i))
        ui_button(b.x + MVSB_BTN_DX, b.y + keep_y(f->w, i), PW - 2.0f * MVSB_BTN_DX, MVSB_BTN_H, -1,
                  craft_kept(&f->w->crafts[i]) ? "UNKEEP" : "KEEP", craft_kept(&f->w->crafts[i]) ? UI_ON : 0);
}
