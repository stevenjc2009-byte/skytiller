// hud_gauges.c - resource gauges of the bottom-screen flight HUD: stage fuel (jetpack fuel
// on EVA), liquid fuel, monopropellant, power with its flow, ore. Numbers come from
// res_totals() (resources.h); a resource the craft does not carry shows "--". See hud_bottom.c.
#include <stdio.h>
#include <string.h>
#include "hud_bottom_int.h"
#include "flight_fmt.h"
#include "../gfx/font.h"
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

// Fuel left (0..1) of the stage that is burning now, else the next one to fire; -1 = none.
static float stage_fuel(const Craft *c) {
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
                res_totals(c, &g);
                f = g.gas; cap = g.gasMax;
            }
            else craft_fuel_group(c, i, &f, &cap);
            return cap > 0.0f ? f / cap : 0.0f;
        }
    }
    return -1.0f;
}

float hud_fuel_frac(const Craft *c) {
    return c->kind == CRAFT_ASTRONAUT ? c->evaFuel / EVA_FUEL_S : stage_fuel(c);
}

void hud_draw_gauges(const Craft *c, float gx, float gy, float gw, float gh) {
    const float x0 = gx + 4.0f, x1 = x0 + 89.0f, x2 = x1 + 89.0f, w = 86.0f;
    const float y0 = gy + 4.0f, y1 = gy + 23.0f;
    ResTotals t;
    char buf[24], rate[16];
    double net;
    ui_panel(gx, gy, gw, gh);
    memset(&t, 0, sizeof t);
    if (c) res_totals(c, &t);
    if (c && c->kind == CRAFT_ASTRONAUT) {
        float f = c->evaFuel / EVA_FUEL_S;
        snprintf(buf, sizeof buf, "%d%%", (int)(f * 100.0f + 0.5f));
        gauge(x0, y0, w, "JET", f, 1.0, buf, UI_GOOD);
    } else {
        float f = c ? stage_fuel(c) : -1.0f;
        snprintf(buf, sizeof buf, "%d%%", (int)(f * 100.0f + 0.5f));
        gauge(x0, y0, w, "STAGE", f, f < 0.0f ? 0.0 : 1.0, buf, UI_GOOD);
    }
    ffmt_mass(buf, (int)sizeof buf, t.fuel);
    gauge(x1, y0, w, "FUEL", t.fuel, t.fuelMax, buf, RGB(232, 200, 96));
    ffmt_mass(buf, (int)sizeof buf, t.mono);
    gauge(x2, y0, w, "MONO", t.mono, t.monoMax, buf, RGB(196, 206, 232));
    // POWER spans two columns: amount + flow per second, arrow up (charging) / down (draining)
    net = (double)t.ecIn - (double)t.ecOut;
    snprintf(buf, sizeof buf, "%.0f", (double)t.ec);
    gauge(x0, y1, x1 + w - x0, "POWER", t.ec, t.ecMax, "", RGB(110, 190, 255));
    if (t.ecMax > 0.0f) {
        float rw;
        uint32_t rc = net > 0.05 ? UI_GOOD : (net < -0.05 ? UI_BAD : UI_DIM);
        ffmt_ec_rate(rate, (int)sizeof rate, net);
        rw = font_width(rate, 1.0f, 0);
        font_draw(x1 + w, y1, 1.0f, rc, FONT_RIGHT, rate);
        font_draw(x1 + w - rw - 18.0f, y1, 1.0f, UI_TEXT, FONT_RIGHT, buf);
        if (net > 0.05) draw_tri(x1 + w - rw - 11.0f, y1, x1 + w - rw - 15.0f, y1 + 7.0f,
                                 x1 + w - rw - 7.0f, y1 + 7.0f, rc);
        else if (net < -0.05) draw_tri(x1 + w - rw - 11.0f, y1 + 7.0f, x1 + w - rw - 15.0f, y1,
                                       x1 + w - rw - 7.0f, y1, rc);
    }
    if (t.gasMax > 0.0f) {   // ion gas takes the third slot of the second row (ore shows when no gas)
        ffmt_mass(buf, (int)sizeof buf, t.gas);
        gauge(x2, y1, w, "GAS", t.gas, t.gasMax, buf, RGB(150, 190, 255));
    } else if (t.oreMax > 0.0f) {
        ffmt_mass(buf, (int)sizeof buf, t.ore);
        gauge(x2, y1, w, "ORE", t.ore, t.oreMax, buf, RGB(196, 150, 100));
    }
}
