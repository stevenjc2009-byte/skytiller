// mapview_ship.c - tap on a ship of yours on the map (ASK-3): a small pop-up beside it with
// its name and CONTROL SHIP, which takes control of it.
#include <math.h>
#include <stdio.h>
#include "mapview_int.h"
#include "flight.h"
#include "flight_ap.h"
#include "netplay.h"
#include "worldsave_fmt.h"
#include "../gfx/draw.h"
#include "../platform/log.h"
#include "../sim/world_take.h"
#include "../ui/ui.h"

#define PW 112.0f
#define PH 42.0f
#define TAP_PX 14.0f          // finger radius of an icon
#define REACH_MAX 50.0f       // ... of a ship drawn at its real size

static int s_uid = -1;        // the ship the pop-up is for

int mv_ship_open(void) { return s_uid >= 0; }
void mv_ship_close(void) { s_uid = -1; }

static int ship_index(const World *w) {
    int i;
    if (s_uid < 0) return -1;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w->crafts[i].uid == s_uid && mv_craft_ok(w, i) && world_can_take(w, i)) return i;
    return -1;
}

static int ship_box(const World *w, const MvFrame *f, Vec2f *box, Vec2f *pt, int *idx) {
    *idx = ship_index(w);
    if (*idx < 0) return 0;
    *pt = camera_to_screen(&f->cam, w->crafts[*idx].pos);
    *box = mvg_popup_at(pt->x, pt->y, PW, PH, MV_W, MV_BAR_Y - 3.0f);
    return mv_on_screen(*pt, 20.0f);
}

int mv_ship_hit(const World *w, int x, int y) {
    MvFrame f;
    Vec2f b, p;
    int i;
    if (s_uid < 0 || !w) return 0;
    mv_frame(&f, w);
    return ship_box(w, &f, &b, &p, &i) && (float)x >= b.x && (float)x < b.x + PW && (float)y >= b.y && (float)y < b.y + PH;
}

int mv_ship_tap(const World *w, int x, int y) {
    MvFrame f;
    float best = 1e9f;
    int i, pick = -1;
    mv_frame(&f, w);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        Vec2f p;
        float d, r;
        if (!mv_craft_ok(w, i) || !world_can_take(w, i)) continue;
        p = camera_to_screen(&f.cam, w->crafts[i].pos);
        if (!mv_on_screen(p, 0.0f)) continue;
        r = clampf(w->crafts[i].halfExtent * f.sc, TAP_PX, REACH_MAX);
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

void mv_ship_update(World *w, int own) {
    MvFrame f;
    Vec2f b, p;
    int i;
    if (s_uid < 0) return;
    mv_frame(&f, w);
    if (!ship_box(w, &f, &b, &p, &i)) { s_uid = -1; return; }
    if (own && ui_tap(b.x + 4.0f, b.y + 16.0f, PW - 8.0f, 22.0f)) {
        take(w, i);
        s_uid = -1;
    }
}

void mv_ship_draw(const MvFrame *f) {
    Vec2f b, p;
    char nm[24];
    int i;
    if (!ship_box(f->w, f, &b, &p, &i)) return;
    mv_ring((double)p.x, (double)p.y, 9.0, UI_ACCENT);
    draw_panel(b.x, b.y, PW, PH, RGBA(18, 22, 30, 245), UI_ACCENT);
    wsfmt_display_name(nm, (int)sizeof nm, f->w->crafts[i].name, "CRAFT");
    font_draw(b.x + PW * 0.5f, b.y + 5.0f, 1.0f, UI_TEXT, FONT_CENTER, nm);
    ui_button(b.x + 4.0f, b.y + 16.0f, PW - 8.0f, 22.0f, -1,
              f->w->crafts[i].kind == CRAFT_ASTRONAUT ? "CONTROL" : "CONTROL SHIP", 0);
}
