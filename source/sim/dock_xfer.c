// dock_xfer.c - TRANSFER FUEL submenu data (see dock_xfer.h).
#include <stdio.h>
#include "dock_xfer.h"
#include "dock_fuel.h"

// The SYSTEMS tab area is x 94..316, y 136..236; the header text sits on y 136..150.
static const XferRect s_rect[XFER_BTN_N] = {
    { 94.0f, 152.0f, 154.0f, 40.0f },    // CURRENT -> DOCKED
    { 94.0f, 196.0f, 154.0f, 40.0f },    // DOCKED -> CURRENT
    { 252.0f, 152.0f, 64.0f, 40.0f },    // STOP
    { 252.0f, 196.0f, 64.0f, 40.0f },    // BACK
};

XferRect dock_xfer_rect(int btn) {
    XferRect none = { 0.0f, 0.0f, 0.0f, 0.0f };
    return btn >= 0 && btn < XFER_BTN_N ? s_rect[btn] : none;
}

int dock_xfer_hit(float x, float y) {
    int i;
    for (i = 0; i < XFER_BTN_N; i++) {
        const XferRect *r = &s_rect[i];
        if (x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h) return i;
    }
    return -1;
}

int dock_xfer_available(const Craft *c) {
    return c && c->kind == CRAFT_ROCKET && dock_fuel_sides(c, NULL);
}

void dock_xfer_header(const Craft *c, char *buf, int n) {
    snprintf(buf, (size_t)n, "THIS %d%%  DOCKED %d%%", dock_fuel_pct(c, 1), dock_fuel_pct(c, 2));
}

void dock_xfer_status(const Craft *c, int btn, int player, char *buf, int n, int *lit, int *refused) {
    int dir = btn == XFER_BTN_OUT ? FMOVE_OUT : FMOVE_IN;
    const char *why;
    *lit = *refused = 0;
    if (btn != XFER_BTN_OUT && btn != XFER_BTN_IN) { buf[0] = 0; return; }
    if (c->fuelMove == dir) {
        *lit = 1;
        snprintf(buf, (size_t)n, "MOVING  SOURCE %d%%", dock_fuel_pct(c, dir == FMOVE_OUT ? 1 : 2));
        return;
    }
    why = dock_fuel_why_not(c, dir, player);
    if (why) { *refused = 1; snprintf(buf, (size_t)n, "%s", why); return; }
    snprintf(buf, (size_t)n, "READY  SOURCE %d%%", dock_fuel_pct(c, dir == FMOVE_OUT ? 1 : 2));
}

int dock_xfer_press(Craft *c, int btn, int player, const char **why) {
    *why = NULL;
    if (btn == XFER_BTN_BACK) return 1;
    if (btn == XFER_BTN_STOP) { c->fuelMove = FMOVE_OFF; return 0; }
    if (btn == XFER_BTN_OUT) dock_fuel_tap(c, FMOVE_OUT, player, why);
    if (btn == XFER_BTN_IN) dock_fuel_tap(c, FMOVE_IN, player, why);
    return 0;
}
