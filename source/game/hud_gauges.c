// hud_gauges.c - resource gauges of the bottom-screen flight HUD: stage fuel (jetpack fuel
// on EVA), liquid fuel, monopropellant, ore / gas, power with its flow, equipment heat. Numbers come from
// res_totals() (resources.h); a resource the craft does not carry shows "--". See hud_bottom.c.
#include <stdio.h>
#include <string.h>
#include "hud_bottom_int.h"
#include "hud_layout.h"
#include "hud_resgauge.h"
#include "flight_fmt.h"
#include "../gfx/font.h"
#include "../sim/heat.h"
#include "../sim/resources.h"
#include "../sim/simint.h"
#include "../ui/ui.h"

// One gauge: label left, value right on one line, bar under it. max <= 0: "--", empty bar.
static void gauge(float x, float y, float w, const char *label, double v, double max,
                  const char *text, uint32_t col) {
    float f = max > 0.0 ? (float)(v / max) : 0.0f;
    font_draw(x, y, 1.0f, UI_DIM, FONT_LEFT, label);
    font_draw(x + w, y, 1.0f, max > 0.0 ? UI_TEXT : UI_DIM, FONT_RIGHT, max > 0.0 ? text : "--");
    ui_bar(x, y + 10.0f, w, 5.0f, f, max > 0.0 && f < 0.15f ? UI_BAD : col);
}

// res_totals() once per frame for the HUD: the top screen (power warning) and the bottom screen (gauges)
// both want it. Keyed on the craft, the draw-frame counter and the world clock, so a new frame, a new
// craft or a stepped world always recomputes (g_fl.frames ticks after the bottom screen is drawn).
void hud_res_totals(const Craft *c, ResTotals *t) {
    static struct { const Craft *c; uint32_t frames; double time; ResTotals t; int ok; } s;
    if (!s.ok || s.c != c || s.frames != g_fl.frames || memcmp(&s.time, &g_game.world.time, sizeof s.time) != 0) {
        res_totals(c, &s.t);
        s.c = c;
        s.frames = g_fl.frames;
        s.time = g_game.world.time;
        s.ok = 1;
    }
    *t = s.t;
}

// Fuel left (0..1) of the stage that is burning now, else the next one to fire; -1 = none.
// tot = the craft's totals when the caller already has them (NULL: work them out here).
static float stage_fuel(const Craft *c, const ResTotals *tot) {
    int i, pass;
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < c->nparts; i++) {
            const Part *p = &c->parts[i];
            PartKind k = g_parts[p->def].kind;
            float f = 0.0f, cap = 0.0f;
            if (k != PK_ENGINE && k != PK_SRB) continue;
            if (pass == 0 && !(p->state & PS_ACTIVE)) continue;
            if (pass == 1 && p->stage != c->nextStage) continue;
            if (k == PK_SRB) { cap = g_parts[p->def].fuelMax; f = p->fuel; }
            else if (g_parts[p->def].ion) {   // ion engine: the craft-wide gas pool
                ResTotals g;
                if (!tot) { res_totals(c, &g); tot = &g; }
                f = tot->gas; cap = tot->gasMax;
            }
            else craft_fuel_group(c, i, &f, &cap);
            return cap > 0.0f ? f / cap : 0.0f;
        }
    }
    return -1.0f;
}

float hud_fuel_frac(const Craft *c) {
    return c->kind == CRAFT_ASTRONAUT ? c->evaFuel / EVA_FUEL_S : stage_fuel(c, NULL);
}

// HEAT: working-equipment heat only (heat_equip_frac): drills, refinery, fuel cells. "--" on a craft
// that has none. Not the hull's re-entry heating: that shows as a small bar on each hot part in flight.
static void heat_gauge(const Craft *c, float x, float y, float w) {
    char buf[8];
    float f = c ? heat_equip_frac(c) : 0.0f;
    int has = c && heat_has_equipment(c);
    font_draw(x, y, 1.0f, UI_DIM, FONT_LEFT, "HEAT");
    snprintf(buf, sizeof buf, "%d%%", (int)(f * 100.0f + 0.5f));
    font_draw(x + w, y, 1.0f, has ? (f > 0.6f ? UI_BAD : UI_TEXT) : UI_DIM, FONT_RIGHT, has ? buf : "--");
    ui_bar(x, y + 10.0f, w, 5.0f, has ? f : 0.0f, f > 0.6f ? UI_BAD : RGB(255, 150, 60));
}

// The last column of row 1 holds ONE of GAS / ORE (hud_resgauge.h: the one in use wins). A craft that carries both
// also gets the other as a 2 px strip under the bar (y0 + 16 .. 18; row 2 starts at y0 + 19), so neither is hidden.
// "In use" is read from the tanks themselves: gas going down = an ion engine burns, ore going up = a drill runs.
static void res_column(const Craft *c, const ResTotals *t, float x, float y, float w) {
    static struct { const Craft *c; uint32_t seen; float gas, ore; long burn, drill; } s;
    int hasGas = t->gasMax > 0.0f, hasOre = t->oreMax > 0.0f, pick, other;
    long now = (long)g_fl.frames;
    char buf[24];
    if (s.c != c || (long)s.seen + 1 < now || (long)s.seen > now) {   // another craft, or the HUD was off: no history
        s.c = c; s.gas = t->gas; s.ore = t->ore; s.burn = s.drill = -1;
    }
    if (s.seen != g_fl.frames) {   // once a frame (the HUD may draw twice)
        if (t->gas < s.gas - 1e-6f) s.burn = now;
        if (t->ore > s.ore + 1e-6f) s.drill = now;
        s.gas = t->gas; s.ore = t->ore;
        s.seen = g_fl.frames;
    }
    pick = hrg_pick(hasGas, hasOre, hrg_recent(now, s.burn, HRG_BURN_FRAMES), hrg_recent(now, s.drill, HRG_HOLD_FRAMES));
    if (pick == HRG_GAS) {
        ffmt_mass(buf, (int)sizeof buf, t->gas);
        gauge(x, y, w, "GAS", t->gas, t->gasMax, buf, RGB(150, 190, 255));
    } else if (pick == HRG_ORE) {
        ffmt_mass(buf, (int)sizeof buf, t->ore);
        gauge(x, y, w, "ORE", t->ore, t->oreMax, buf, RGB(196, 150, 100));
    }
    other = hasGas && hasOre ? (pick == HRG_GAS ? HRG_ORE : HRG_GAS) : HRG_NONE;
    if (other != HRG_NONE) {
        float f = other == HRG_GAS ? t->gas / t->gasMax : t->ore / t->oreMax;
        if (f < 0.0f) f = 0.0f;
        if (f > 1.0f) f = 1.0f;
        draw_rect(x, y + 16.0f, w, 2.0f, RGBA(255, 255, 255, 28));
        draw_rect(x, y + 16.0f, w * f, 2.0f, other == HRG_GAS ? RGB(150, 190, 255) : RGB(196, 150, 100));
    }
}

// Row 1: STAGE | FUEL | MONO | ORE-or-GAS (four columns). Row 2: POWER (left half) | HEAT (right half,
// under MONO and the last column). Pixel positions are the HUDG_* numbers in hud_layout.h (tested).
void hud_draw_gauges(const Craft *c, float gx, float gy, float gw, float gh) {
    const float w = (float)HUDG_COL_W, hw = (float)HUDG_HALF_W;
    const float x0 = gx + (float)HUDG_COL_X(0), x1 = gx + (float)HUDG_COL_X(1);
    const float x2 = gx + (float)HUDG_COL_X(2), x3 = gx + (float)HUDG_COL_X(3);
    const float y0 = gy + (float)HUDG_ROW1_Y, y1 = gy + (float)HUDG_ROW2_Y;
    const float px = gx + (float)HUDG_POWER_X, hx = gx + (float)HUDG_HEAT_X;
    ResTotals t;
    char buf[24], rate[16];
    double net;
    ui_panel(gx, gy, gw, gh);
    memset(&t, 0, sizeof t);
    if (c) hud_res_totals(c, &t);
    if (c && c->kind == CRAFT_ASTRONAUT) {
        float f = c->evaFuel / EVA_FUEL_S;
        snprintf(buf, sizeof buf, "%d%%", (int)(f * 100.0f + 0.5f));
        gauge(x0, y0, w, "JET", f, 1.0, buf, UI_GOOD);
    } else {
        float f = c ? stage_fuel(c, &t) : -1.0f;
        snprintf(buf, sizeof buf, "%d%%", (int)(f * 100.0f + 0.5f));
        gauge(x0, y0, w, "STAGE", f, f < 0.0f ? 0.0 : 1.0, buf, UI_GOOD);
    }
    ffmt_mass(buf, (int)sizeof buf, t.fuel);
    gauge(x1, y0, w, "FUEL", t.fuel, t.fuelMax, buf, RGB(232, 200, 96));
    ffmt_mass(buf, (int)sizeof buf, t.mono);
    gauge(x2, y0, w, "MONO", t.mono, t.monoMax, buf, RGB(196, 206, 232));
    res_column(c, &t, x3, y0, w);
    // POWER (half the row): amount + flow per second, arrow up (charging) / down (draining)
    net = (double)t.ecIn - (double)t.ecOut;
    snprintf(buf, sizeof buf, "%.0f", (double)t.ec);
    gauge(px, y1, hw, "POWER", t.ec, t.ecMax, "", RGB(110, 190, 255));
    if (t.ecMax > 0.0f) {
        float rw;
        uint32_t rc = net > 0.05 ? UI_GOOD : (net < -0.05 ? UI_BAD : UI_DIM);
        ffmt_ec_rate(rate, (int)sizeof rate, net);
        rw = font_width(rate, 1.0f, 0);
        font_draw(px + hw, y1, 1.0f, rc, FONT_RIGHT, rate);
        font_draw(px + hw - rw - 18.0f, y1, 1.0f, UI_TEXT, FONT_RIGHT, buf);
        if (net > 0.05) draw_tri(px + hw - rw - 11.0f, y1, px + hw - rw - 15.0f, y1 + 7.0f,
                                 px + hw - rw - 7.0f, y1 + 7.0f, rc);
        else if (net < -0.05) draw_tri(px + hw - rw - 11.0f, y1 + 7.0f, px + hw - rw - 15.0f, y1,
                                       px + hw - rw - 7.0f, y1, rc);
    }
    heat_gauge(c, hx, y1, hw);
}
