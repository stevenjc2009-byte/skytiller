// tutorial.c - guided first flight: launch, panel, arrows, SKIP (see tutorial.h).
#include <math.h>
#include <string.h>
#include "tutorial.h"
#include "tutor_step.h"
#include "flight.h"
#include "hud_bottom_int.h"
#include "../core/uiopt.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../platform/log.h"
#include "../sim/blueprint.h"
#include "../ui/ui.h"

// Panel on the left of the top screen, between the autopilot panel and the throttle strip.
#define PX 3.0f
#define PY 139.0f
#define PW 126.0f
// SKIP stands on the third column of the gauges (LEFT-HANDED: the gauges move, it moves with them).
#define SX (uiopt_left() ? 186.0f : 226.0f)
#define SY 90.0f
#define SW 90.0f
#define SH 42.0f

static Tutor s_tu;
static float s_t;

int tutorial_launch(void) {
    static Craft edited;   // the builder's design stays as the player left it
    char msg[48], name[sizeof g_game.bpName];
    int rc, pad, site, slot;
    if (g_game.online) return -1;
    edited = g_game.blueprint;
    memcpy(name, g_game.bpName, sizeof name);
    rc = tutor_rocket(&g_game.blueprint);
    pad = g_game.launchPad;
    site = g_game.launchSite;
    slot = g_game.launchSlot;
    g_game.launchPad = 0;   // the tutorial always starts on pad 1 (site 1)
    g_game.launchSite = 1;
    g_game.launchSlot = 0;
    if (rc == 0) rc = game_launch(msg, (int)sizeof msg);
    g_game.launchPad = pad;
    g_game.launchSite = site;
    g_game.launchSlot = slot;
    g_game.blueprint = edited;
    memcpy(g_game.bpName, name, sizeof name);
    if (rc != 0) return rc;
    tutor_start(&s_tu, &g_game.world);
    s_t = 0.0f;
    log_printf("tutorial: start");
    return 0;
}

void tutorial_stop(void) { s_tu.on = 0; }

static int shown(void) { return s_tu.on && s_tu.step != TS_HIDDEN && !g_fl.paused && !g_fl.mapOpen && !g_game.online && flight_active_ok(); }

void tutorial_step(float dt) {
    TutorStep was = s_tu.step;
    if (!s_tu.on) return;
    s_t += dt;
    if (shown() && ui_tap(SX, SY, SW, SH)) {
        tutorial_stop();
        flight_msg("TUTORIAL ENDED", UI_TEXT);
        log_printf("tutorial: skipped");
        return;
    }
    tutor_update(&s_tu, &g_game.world, dt);
    if (s_tu.step != was) log_printf("tutorial: step %d arrow %d", (int)s_tu.step, (int)s_tu.arrow);
    if (!s_tu.on) log_printf("tutorial: finished");
}

static uint32_t blink(void) {   // accent, pulsing
    return RGBA(255, 168, 64, 155 + (int)(100.0f * fabsf(sinf(s_t * 4.0f))));
}

// Arrow with its tip at (x, y) looking along (dx, dy) (one of the four directions), bobbing.
static void arrow(float x, float y, float dx, float dy) {
    float b = 2.0f - 2.0f * sinf(s_t * 6.0f), nx = -dy, ny = dx;
    x -= dx * b;
    y -= dy * b;
    float hx = x - dx * 8.0f, hy = y - dy * 8.0f;
    draw_tri(x + dx * 1.5f, y + dy * 1.5f, hx + nx * 8.5f, hy + ny * 8.5f, hx - nx * 8.5f, hy - ny * 8.5f, COL_BLACK);
    draw_line(hx, hy, hx - dx * 7.0f, hy - dy * 7.0f, 6.0f, COL_BLACK);
    draw_tri(x, y, hx + nx * 6.5f, hy + ny * 6.5f, hx - nx * 6.5f, hy - ny * 6.5f, UI_ACCENT);
    draw_line(hx, hy, hx - dx * 6.0f, hy - dy * 6.0f, 4.0f, UI_ACCENT);
}

void tutorial_draw_top(void) {
    const char *title;
    char line[TUTOR_LINES][TUTOR_LINE_LEN];
    int n = shown() ? tutor_text(&s_tu, &title, line) : 0, i, left;
    if (n == 0) return;
    draw_panel(PX, PY, PW, 22.0f + 12.0f * (float)n, RGBA(14, 18, 26, 215), UI_ACCENT);
    font_draw(PX + 6.0f, PY + 6.0f, 1.0f, UI_ACCENT, FONT_LEFT, title);
    for (i = 0; i < n; i++)
        font_draw(PX + 6.0f, PY + 20.0f + 12.0f * (float)i, 1.0f, UI_TEXT, FONT_LEFT, line[i]);
    if (s_tu.arrow != TA_PAD_RIGHT && s_tu.arrow != TA_PAD_LEFT) return;
    left = (s_tu.arrow == TA_PAD_LEFT) != (g_game.settings.invertRotate != 0);   // the way to push the pad
    draw_circle(PX + PW + 20.0f, PY + 20.0f, 13.0f, RGBA(14, 18, 26, 215));
    draw_circle(PX + PW + 20.0f, PY + 20.0f, 8.0f, RGB(96, 104, 114));
    arrow(PX + PW + 20.0f + (left ? -12.0f : 12.0f), PY + 20.0f, left ? -1.0f : 1.0f, 0.0f);
}

void tutorial_draw_bottom(void) {
    float r[4], cx;
    int warp = s_tu.arrow == TA_WARP_UP || s_tu.arrow == TA_WARP_DOWN;
    if (!shown()) return;
    draw_rect(SX, SY, SW, SH, RGB(20, 23, 28));
    ui_button(SX + 1.0f, SY + 1.0f, SW - 2.0f, SH - 2.0f, -1, "SKIP TUTORIAL", 0);
    if (s_tu.arrow == TA_NONE || s_tu.arrow == TA_PAD_RIGHT || s_tu.arrow == TA_PAD_LEFT) return;
    hud_bottom_rect(warp && g_fl.bottomTab ? HR_CONTROL :
                    s_tu.arrow == TA_SLIDER_UP || s_tu.arrow == TA_SLIDER_DOWN ? HR_SLIDER :
                    s_tu.arrow == TA_STAGE ? HR_STAGE : s_tu.arrow == TA_PROGRADE ? HR_PROGRADE :
                    s_tu.arrow == TA_RETRO ? HR_RETRO : s_tu.arrow == TA_WARP_UP ? HR_WARP_UP : HR_WARP_DOWN, r);
    draw_rect_outline(r[0] - 1.0f, r[1] - 1.0f, r[2] + 2.0f, r[3] + 2.0f, 3.0f, blink());
    cx = r[0] + r[2] * 0.5f;
    switch (s_tu.arrow) {   // each in a spot that covers no label
    case TA_SLIDER_UP: arrow(cx, r[1] + r[3] * 0.5f - 12.0f, 0.0f, -1.0f); break;
    case TA_SLIDER_DOWN: arrow(cx, r[1] + r[3] * 0.5f + 12.0f, 0.0f, 1.0f); break;
    case TA_STAGE: arrow(r[0] + 90.2f, r[1] + r[3] + 2.0f, 0.0f, -1.0f); break;
    case TA_PROGRADE: case TA_RETRO: arrow(cx, r[1] - 1.0f, 0.0f, 1.0f); break;
    case TA_WARP_UP: case TA_WARP_DOWN:
        if (g_fl.bottomTab)   // the way back to the warp buttons; right-handed: at the tab's edge, off the POWER label
            arrow(uiopt_left() ? cx : r[0] + r[2] - 3.0f, r[1] - 1.0f, 0.0f, 1.0f);
        else if ((s_tu.arrow == TA_WARP_UP) != uiopt_left()) arrow(r[0] - 2.0f, r[1] + 41.0f, 1.0f, 0.0f);   // from outside the pair
        else arrow(r[0] + r[2] + 2.0f, r[1] + 41.0f, -1.0f, 0.0f);
        break;
    default: break;
    }
}
