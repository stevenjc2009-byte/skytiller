// hud_extra.c - see hud_extra.h.
#include <stdio.h>
#include "flight.h"
#include "flight_ap.h"
#include "hud_extra.h"
#include "hud_layout.h"
#include "hud_nums.h"
#include "mapview_int.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../sim/touchdown.h"
#include "../ui/ui.h"

#define DV_EVERY 30       // frames between delta-v sums (it plays through every stage)
#define TOO_FAST_Y 130.0f

static TouchdownWatch s_td;
static struct { int uid, serial; unsigned frame; double dv; } s_dv;

// The plan belongs to the craft being flown (not, say, to the ship an astronaut has left).
static int plan_here(const World *w) {
    const MvNode *n = &g_plan.n[0];
    return g_plan.count > 0 && n->has && n->serial == w->serial && mv_craft_ok(w, w->active) &&
           w->crafts[w->active].uid == n->uid;
}

void hud_extra_step(World *w) {
    // the map moves the plan along while it is open; with it closed that happens here, so a burn
    // flown by hand counts down and the next node takes its place
    if (plan_here(w)) {
        mv_orbit_tick();
        mv_node_update(w);
    }
    touchdown_watch(&s_td, w);
}

double hud_extra_dv(const World *w) {
    const Craft *c = &w->crafts[w->active];
    if (c->uid != s_dv.uid || w->serial != s_dv.serial || g_fl.frames - s_dv.frame >= DV_EVERY) {
        s_dv.uid = c->uid;
        s_dv.serial = w->serial;
        s_dv.frame = g_fl.frames;
        s_dv.dv = hudn_dv(c);
    }
    return s_dv.dv;
}

static void draw_burn(const World *w) {
    const MvNode *n = &g_plan.n[0];
    const float y = (float)HUD_AP_Y;
    char head[32], line[32];
    double wait;
    int no;
    if (flight_ap_status_shown() || !plan_here(w) || n->bad || !n->pr.ok || !(n->pr.dv > 0.05)) return;
    wait = hudn_burn_wait(n->t, n->burnTime, w->time);
    hudn_burn_text(wait, n->left, line, (int)sizeof line);
    no = mv_node_no(g_plan.count, g_plan.done, 0);
    if (no) snprintf(head, sizeof head, "PLANNED BURN %d", no);
    else snprintf(head, sizeof head, "PLANNED BURN");
    ui_panel((float)HUD_AP_X, y, (float)HUD_AP_W, 26.0f);
    font_draw((float)HUD_AP_X + 6.0f, y + 4.0f, 1.0f, UI_DIM, FONT_LEFT, head);
    font_draw((float)HUD_AP_X + 6.0f, y + 15.0f, 1.0f, wait > 0.0 ? UI_TEXT : UI_ACCENT, FONT_LEFT, line);
}

static void draw_too_fast(const World *w) {
    const Craft *c = &w->crafts[w->active];
    char buf[16];
    if (!s_td.on || s_td.uid != c->uid || s_td.serial != w->serial || c->grounded || c->parked) return;
    if ((g_fl.frames / 15u) % 2u == 0u)
        font_draw((float)HUD_MSG_CX, TOO_FAST_Y, 1.0f, UI_BAD, FONT_CENTER | FONT_BIG | FONT_SHADOW, "TOO FAST");
    snprintf(buf, sizeof buf, "IN %d S", touchdown_secs(&s_td, w->time));
    {   // dim backing, as the messages have: readable over a white craft
        const float lw = font_width(buf, 1.0f, 0);
        draw_rect((float)HUD_MSG_CX - lw * 0.5f - 3.0f, TOO_FAST_Y + 14.5f, lw + 6.0f, 11.0f, RGBA(5, 8, 14, 170));
    }
    font_draw((float)HUD_MSG_CX, TOO_FAST_Y + 16.0f, 1.0f, UI_BAD, FONT_CENTER | FONT_SHADOW, buf);
}

void hud_extra_draw(const World *w) {
    draw_burn(w);
    draw_too_fast(w);
}
