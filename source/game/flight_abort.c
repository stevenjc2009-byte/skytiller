// flight_abort.c - the ABORT button (FLY-3): the first tap asks, a second one within three seconds
// fires the pod away (sim/abort.h). Greyed out, with the reason as a message, when nothing can.
#include <3ds.h>
#include "flight.h"
#include "flight_ap.h"
#include "netplay.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../platform/log.h"
#include "../sim/abort.h"
#include "../ui/ui.h"

#define ASK_MS 3000u    // the second tap has to come within this
#define MIN_MS 120u     // and not as a bounce of the same press

static u64 s_askT;      // when ABORT was tapped once, 0 = not asking

static int asking(void) { return s_askT != 0 && osGetTime() - s_askT < ASK_MS; }

void flight_act_abort(void) {
    World *w = &g_game.world;
    const Craft *c = flight_active_ok() ? &w->crafts[w->active] : NULL;
    const char *why = abort_why(c);
    int pc, chute = 0, i;
    if (!c) return;
    if (why) {
        s_askT = 0;
        flight_msg(why, UI_DIM);
        return;
    }
    if (!asking()) {
        s_askT = osGetTime();
        flight_msg("TAP ABORT AGAIN TO FIRE THE POD AWAY", UI_BAD);
        return;
    }
    if (osGetTime() - s_askT < MIN_MS) return;
    s_askT = 0;
    if (netplay_locked()) { netplay_set_warp(w, 0); return; }
    if (w->warpIndex > WORLD_PHYS_WARP_MAX) w->warpIndex = 0;   // like staging: no rails warp
    flight_ap_stop(0);
    pc = abort_fire(w, w->active);
    if (pc < 0) return;
    for (i = 0; i < w->crafts[pc].nparts; i++) chute |= g_parts[w->crafts[pc].parts[i].def].kind == PK_CHUTE;
    flight_msg_drop("TAP ABORT AGAIN TO FIRE THE POD AWAY");
    flight_msg(chute ? "ABORT - CHUTE ARMED" : "ABORT - NO CHUTE ON THE POD", UI_BAD);
    log_printf("flight: abort fired, pod craft %d t=%.1f", pc, w->time);
}

void flight_abort_draw(float x, float y, float w, float h) {
    const Craft *c = flight_active_ok() ? &g_game.world.crafts[g_game.world.active] : NULL;
    int ok = c && !abort_why(c), ask = ok && asking();
    uint32_t col = !ok ? UI_DIM : ask ? UI_TEXT : UI_BAD;
    ui_button(x, y, w, h, -1, NULL, ok ? 0 : UI_DISABLED);
    if (ask && (g_fl.frames / 10u) % 2u == 0u) draw_rect(x + 2.0f, y + 2.0f, w - 4.0f, h - 4.0f, RGBA(170, 30, 24, 230));
    if (ask) {
        font_draw(x + w * 0.5f, y + 10.0f, 1.0f, col, FONT_CENTER, "TAP");
        font_draw(x + w * 0.5f, y + 22.0f, 1.0f, col, FONT_CENTER, "AGAIN");
        return;
    }
    {   // a pod on an upward arrow
        float cx = x + w * 0.5f, t = y + 5.0f;
        draw_tri(cx, t, cx - 8.0f, t + 9.0f, cx + 8.0f, t + 9.0f, col);
        draw_rect(cx - 2.5f, t + 9.0f, 5.0f, 8.0f, col);
    }
    font_draw(x + w * 0.5f, y + 28.0f, 1.0f, col, FONT_CENTER, "ABORT");
}
