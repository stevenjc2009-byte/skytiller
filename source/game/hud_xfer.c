// hud_xfer.c - TRANSFER FUEL submenu, touch and drawing (hud_xfer.h). Everything it decides is in
// sim/dock_xfer.c; this file only reads taps (mirrored for the left hand) and draws the four buttons.
#include <stdio.h>
#include "hud_xfer.h"
#include "../core/uiopt.h"
#include "../gfx/font.h"
#include "../sim/dock_fuel.h"
#include "../sim/dock_xfer.h"
#include "../ui/ui.h"

#define XFER_PANEL_X 94.0f   // SYSTEMS tab area, x 94..316
#define XFER_PANEL_W 222.0f

static int s_open;

void hud_xfer_open(void) { s_open = 1; }
void hud_xfer_close(void) { s_open = 0; }

static int rect_tap(const XferRect *r) { return ui_tap(uiopt_mx(r->x, r->w), r->y, r->w, r->h); }

int hud_xfer_update(Craft *c) {
    int b;
    if (!s_open) return 0;
    if (!c || !dock_xfer_available(c)) { s_open = 0; return 0; }
    for (b = 0; b < XFER_BTN_N; b++) {
        XferRect r = dock_xfer_rect(b);
        if (!rect_tap(&r)) continue;
        if (flight_act_xfer(b)) s_open = 0;
        break;
    }
    return 1;
}

int hud_xfer_draw(const Craft *c) {
    static const char *const name[2] = { "CURRENT -> DOCKED", "DOCKED -> CURRENT" };
    float px = uiopt_mx(XFER_PANEL_X, XFER_PANEL_W);
    char hdr[40];
    int b;
    if (!s_open || !c || !dock_xfer_available(c)) return 0;
    font_draw(px, 138.0f, 1.0f, UI_ACCENT, FONT_LEFT, "TRANSFER FUEL");
    dock_xfer_header(c, hdr, (int)sizeof hdr);
    font_draw(px + XFER_PANEL_W, 138.0f, 1.0f, UI_DIM, FONT_RIGHT, hdr);
    for (b = 0; b < XFER_BTN_N; b++) {
        XferRect r = dock_xfer_rect(b);
        float x = uiopt_mx(r.x, r.w);
        if (b == XFER_BTN_STOP) {
            ui_button(x, r.y, r.w, r.h, -1, "STOP", c->fuelMove != FMOVE_OFF ? 0 : UI_DISABLED);
        } else if (b == XFER_BTN_BACK) {
            ui_button(x, r.y, r.w, r.h, -1, "BACK", 0);
        } else {
            char st[32];
            int lit, refused;
            uint32_t col;
            dock_xfer_status(c, b, g_game.world.net.player, st, (int)sizeof st, &lit, &refused);
            col = lit ? UI_ACCENT : refused ? UI_DIM : UI_TEXT;
            ui_button(x, r.y, r.w, r.h, -1, NULL, lit ? UI_ON : refused ? UI_DISABLED : 0);
            font_draw(x + r.w * 0.5f, r.y + 9.0f, 1.0f, col, FONT_CENTER, name[b]);
            font_draw(x + r.w * 0.5f, r.y + 23.0f, 1.0f, lit ? UI_ACCENT : UI_DIM, FONT_CENTER, st);
        }
    }
    return 1;
}
