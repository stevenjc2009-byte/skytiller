// hud_stage.c - flight HUD readout of the current stage: delta-v left, thrust-to-weight and
// burn time, from the same maths as the builder's stage stats (craft_stats.c) run on the
// live craft (its fuel now, this body's gravity at this height). A few times a second only:
// the maths copies the craft.
#include <stdio.h>
#include "flight.h"
#include "flight_fmt.h"
#include "mapview_fmt.h"
#include "../gfx/font.h"
#include "../sim/atmo.h"
#include "../sim/bodies.h"
#include "../ui/ui.h"
#include "game.h"

#define STAGE_REFRESH 6u   // frames between recomputes (5 Hz at 30 fps)

static void stage_row(float y, const char *label, uint32_t col, const char *value) {
    font_draw(10.0f, y, 1.0f, UI_DIM, FONT_LEFT, label);
    font_draw(134.0f, y, 1.0f, col, FONT_RIGHT, value);
}

void hud_draw_stage_panel(const Craft *c, double radius) {
    static LiveStats s_st;
    static int s_ok = 0, s_nextStage = -1, s_craft = -1;
    static uint32_t s_frame = 0;
    char buf[24];
    if (c->kind != CRAFT_ROCKET) return;
    if (g_fl.frames - s_frame >= STAGE_REFRESH || g_fl.frames < s_frame ||
        s_nextStage != c->nextStage || s_craft != g_game.world.active) {
        const Body *b = &g_bodies[c->soi];
        double g = radius > 1.0 ? b->gm / (radius * radius) : 9.81;
        float air = 0.0f;
        if (b->atmoHeight > 0.0 && b->rho0 > 0.0 && !c->onRails)
            air = (float)(atmo_density(c->soi, (double)c->altitude) / b->rho0);
        s_ok = craft_live_stats(c, (float)g, air, &s_st);
        s_frame = g_fl.frames;
        s_nextStage = c->nextStage;
        s_craft = g_game.world.active;
    }
    ui_panel(4.0f, 64.0f, 136.0f, 42.0f);
    if (!s_ok) {   // no engine of this stage has propellant
        stage_row(68.0f, "DELTA-V", UI_DIM, "---");
        stage_row(80.0f, "TWR", UI_DIM, "---");
        stage_row(92.0f, "BURN", UI_DIM, "---");
        return;
    }
    ffmt_speed(buf, (int)sizeof buf, (double)s_st.dv, 0);
    stage_row(68.0f, "DELTA-V", UI_TEXT, buf);
    snprintf(buf, sizeof buf, "%.2f", (double)s_st.twr);
    stage_row(80.0f, "TWR", s_st.twr < 1.0f && c->grounded ? UI_BAD : UI_TEXT, buf);
    mv_fmt_time(buf, (int)sizeof buf, (double)s_st.burnTime);
    stage_row(92.0f, "BURN", UI_TEXT, buf);
}
