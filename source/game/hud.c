// hud.c - top-screen flight HUD: the rocket view stays clear; small dark translucent
// panels in the corners (ALTITUDE + SPEED, craft name/SAS mode/RCS/warp/G/heat, a slim
// throttle strip, apoapsis / periapsis with times), an attitude dial at the bottom centre with the
// SAS target marker, a low-power warning, and the event message lines. Buttons and the
// fuel / mono / power / ore gauges are on the bottom screen (hud_bottom.c).
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "flight.h"
#include "flight_fmt.h"
#include "hud_aoa.h"
#include "hud_extra.h"
#include "hud_nums.h"
#include "hud_layout.h"
#include "builder_logic.h"
#include "worldsave_fmt.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../gfx/gfx.h"
#include "../sim/bodies.h"
#include "../sim/heat.h"
#include "../sim/resources.h"
#include "../sim/simint.h"
#include "../platform/timing.h"
#include "game.h"
#include "mapview_fmt.h"
#include "../ui/ui.h"

#define PI_F 3.14159265f

static void upper(char *dst, int n, const char *s) {
    int i;
    for (i = 0; s[i] && i < n - 1; i++)
        dst[i] = (s[i] >= 'a' && s[i] <= 'z') ? (char)(s[i] - 32) : s[i];
    dst[i] = 0;
}

// Hottest part as a fraction of its limit (0..1+).
static float heat_frac(const Craft *c) {
    float m = 0.0f;
    int i;
    for (i = 0; i < c->nparts; i++) {
        float lim = g_parts[c->parts[i].def].maxTemp, f;
        if (lim <= 0.0f) continue;
        f = (c->parts[i].temp - 290.0f) / (lim - 290.0f);
        if (f > m) m = f;
    }
    return m;
}

// Small screen-space marker on the dial at angle a (rad, 0 = up, CCW positive).
static Vec2f dial_pt(float cx, float cy, float a, float r) {
    return v2f(cx - sinf(a) * r, cy - cosf(a) * r);
}

static void draw_dial(const Craft *c, Vec2d vrel) {
    const float cx = (float)HUD_DIAL_CX, cy = (float)HUD_DIAL_CY, R = (float)HUD_DIAL_R;
    float a, sp;
    double tgt;
    int i;
    Vec2f p, q;
    ui_panel((float)HUD_DIAL_X, (float)HUD_DIAL_Y, (float)HUD_DIAL_W, (float)HUD_DIAL_H);
    for (i = 0; i < 8; i++) {  // sky upper half, ground lower half (horizon stays level)
        float a0 = PI_F * 0.5f - (float)i * PI_F / 8.0f, a1 = a0 - PI_F / 8.0f;
        p = dial_pt(cx, cy, a0, R);
        q = dial_pt(cx, cy, a1, R);
        draw_tri(cx, cy, p.x, p.y, q.x, q.y, RGBA(52, 92, 150, 200));
        p = dial_pt(cx, cy, a0 + PI_F, R);
        q = dial_pt(cx, cy, a1 + PI_F, R);
        draw_tri(cx, cy, p.x, p.y, q.x, q.y, RGBA(110, 78, 48, 200));
    }
    for (i = 0; i < 16; i++) {
        p = dial_pt(cx, cy, (float)i * PI_F / 8.0f, R);
        q = dial_pt(cx, cy, (float)(i + 1) * PI_F / 8.0f, R);
        draw_line(p.x, p.y, q.x, q.y, 1.0f, RGBA(255, 255, 255, 120));
    }
    sp = (float)v2d_len(vrel);
    if (sp > 1.0f) {  // prograde: small square; retrograde: X
        float va = (float)atan2(-vrel.x, vrel.y) - g_fl.cam.rot;
        p = dial_pt(cx, cy, va, R - 4.0f);
        draw_rect_outline(p.x - 3.0f, p.y - 3.0f, 6.0f, 6.0f, 1.0f, UI_GOOD);
        p = dial_pt(cx, cy, va + PI_F, R - 4.0f);
        draw_line(p.x - 3.0f, p.y - 3.0f, p.x + 3.0f, p.y + 3.0f, 1.0f, UI_BAD);
        draw_line(p.x - 3.0f, p.y + 3.0f, p.x + 3.0f, p.y - 3.0f, 1.0f, UI_BAD);
    }
    tgt = res_sas_target(c, g_game.world.time);
    if (!isnan(tgt)) {  // SAS target: small cyan wedge just outside the ring, pointing in
        Vec2f l, rr;
        a = (float)tgt - g_fl.cam.rot;
        p = dial_pt(cx, cy, a, R + 1.0f);
        l = dial_pt(cx, cy, a + 0.2f, R + 6.0f);
        rr = dial_pt(cx, cy, a - 0.2f, R + 6.0f);
        draw_tri(p.x, p.y, l.x, l.y, rr.x, rr.y, RGBA(120, 220, 255, 255));
    }
    a = (float)c->rot - g_fl.cam.rot;  // nose
    p = dial_pt(cx, cy, a, R - 2.0f);
    q = dial_pt(cx, cy, a + PI_F, 6.0f);
    draw_line(q.x, q.y, p.x, p.y, 2.0f, UI_ACCENT);
    draw_rect(cx - 1.0f, cy - 1.0f, 3.0f, 3.0f, UI_TEXT);
}

static void panel_alt(const Craft *c, Vec2d r, Vec2d v) {
    char buf[24], nm[16];
    double alt, sp;   // the same rule at 1x and in warp: no jump (BUG-ALT)
    const Body *b = &g_bodies[c->soi];
    const float x = (float)HUD_LX + (float)HUD_PAD, xr = (float)(HUD_LX + HUD_LW - HUD_PAD);
    alt = ffmt_hud_alt_at(c->soi, r);
    ui_panel((float)HUD_LX, (float)HUD_ALT_Y, (float)HUD_LW, (float)HUD_ALT_H);
    // bigger text: the two small labels move up a pixel, clear of the big numbers under them
    const float up = (float)(font_small_h() - FONT_SMALL_H) * 0.5f;
    font_draw(x, 6.0f - up, 1.0f, UI_DIM, FONT_LEFT, "ALTITUDE");
    upper(nm, (int)sizeof nm, b->name);
    font_draw(xr, 6.0f - up, 1.0f, UI_DIM, FONT_RIGHT, nm);
    ffmt_dist(buf, (int)sizeof buf, alt);
    font_draw(x, 14.0f, 1.0f, UI_TEXT, FONT_BIG, buf);
    sp = ffmt_hud_speed(v2d_len(v), alt, b->atmoHeight, c->grounded || c->parked, NULL);
    font_draw(x, 33.0f - up, 1.0f, UI_DIM, FONT_LEFT, "SPEED");
    ffmt_speed_big(buf, (int)sizeof buf, sp);
    font_draw(x, 41.0f, 1.0f, UI_TEXT, FONT_BIG, buf);
    if (!c->grounded && !c->parked && !c->floating) {   // rising or sinking, right of the SPEED label
        double rl = v2d_len(r);
        int dir = hudn_vert(rl > 0.0 ? v2d_dot(r, v) / rl : 0.0, buf, (int)sizeof buf);
        if (dir) {
            const float ax = xr - font_width(buf, 1.0f, 0) - 9.0f, tip = dir > 0 ? 33.0f : 40.0f;
            const float base = dir > 0 ? 40.0f : 33.0f;
            const uint32_t col = dir > 0 ? UI_GOOD : UI_ACCENT;
            draw_tri(ax, tip, ax - 3.5f, base, ax + 3.5f, base, col);
            font_draw(xr, 33.0f - up, 1.0f, col, FONT_RIGHT, buf);
        }
    }
}

static void panel_craft(const Craft *c, float heat) {
    const World *w = &g_game.world;
    char buf[32], nm[20];
    const float x = (float)HUD_RX + (float)HUD_PAD, xr = (float)(HUD_RX + HUD_RW - HUD_PAD);
    const float y = (float)HUD_CRAFT_Y;
    int tw = c->kind == CRAFT_ASTRONAUT ? 3 : 0;   // chars of the right-hand text on the name row
    int maxc = (HUD_RW - 2 * HUD_PAD - 6) / 6 - tw;   // keep a 6 px gap between them
    const float h = (float)(c->kind == CRAFT_ASTRONAUT ? HUD_EVA_H : HUD_CRAFT_H);
    ui_panel((float)HUD_RX, y, (float)HUD_RW, h);
    if (c->kind == CRAFT_ASTRONAUT) font_draw(xr, y + 4.0f, 1.0f, UI_TEXT, FONT_RIGHT, "EVA");
    wsfmt_display_name(nm, (int)sizeof nm, c->name, "CRAFT");
    if (maxc < 1) maxc = 1;
    if ((int)strlen(nm) > maxc) nm[maxc] = 0;
    font_draw(x, y + 4.0f, 1.0f, UI_ACCENT, FONT_LEFT, nm);
    if (c->sas) snprintf(buf, sizeof buf, "SAS %s", flight_sas_name(c->sasMode, 1));
    font_draw(x, y + 14.0f, 1.0f, !c->sas ? UI_DIM : res_powered(c) ? UI_GOOD : UI_BAD, FONT_LEFT,
              c->sas ? buf : "SAS OFF");
    ffmt_warp(buf, (int)sizeof buf, w->warpIndex);
    font_draw(xr, y + 14.0f, 1.0f, w->warpIndex ? UI_ACCENT : UI_DIM, FONT_RIGHT,
              w->warpIndex ? buf + 5 : "1x");   // "50x" without the "WARP " prefix
    snprintf(buf, sizeof buf, "%.1f G", (double)g_fl.gforce);
    font_draw(x, y + 24.0f, 1.0f, g_fl.gforce > 6.0f ? UI_BAD : UI_TEXT, FONT_LEFT, buf);
    if (c->rcsOn) font_draw(x + 44.0f, y + 24.0f, 1.0f, UI_GOOD, FONT_LEFT, "RCS");
    snprintf(buf, sizeof buf, "HEAT %d%%", (int)(clampf(heat, 0.0f, 1.0f) * 100.0f + 0.5f));
    font_draw(xr, y + 24.0f, 1.0f, heat > 0.6f ? UI_BAD : UI_DIM, FONT_RIGHT, buf);
    if (c->kind != CRAFT_ASTRONAUT) {   // can the lit engines lift it here, and what is left in the tanks
        double twr = hudn_twr(w, c);
        hudn_twr_text(twr, buf, (int)sizeof buf);
        font_draw(x, y + 34.0f, 1.0f, twr < 0.0 ? UI_DIM : twr < 1.0 ? UI_BAD : UI_TEXT, FONT_LEFT, buf);
        hudn_dv_text(hud_extra_dv(w), buf, (int)sizeof buf);
        font_draw(xr, y + 34.0f, 1.0f, UI_TEXT, FONT_RIGHT, buf);
    }
    ui_bar(x, y + h - 9.0f, xr - x, 5.0f, heat, heat > 0.6f ? UI_BAD : UI_ACCENT);
}

// Slim throttle strip; stage fuel, jetpack fuel and the other gauges are on the bottom screen.
static void panel_thrust(const Craft *c) {
    char buf[24];
    const float x = (float)HUD_LX + (float)HUD_PAD, y = (float)HUD_THR_Y, w = (float)(HUD_LW - 2 * HUD_PAD);
    ui_panel((float)HUD_LX, y, (float)HUD_LW, (float)HUD_THR_H);
    if (c->kind == CRAFT_ASTRONAUT) {
        font_draw(x, y + 4.0f, 1.0f, UI_DIM, FONT_LEFT, "JETPACK");
        font_draw(x + w, y + 4.0f, 1.0f, UI_TEXT, FONT_RIGHT, c->throttle > 0.0f ? "ON" : "OFF");
    } else {
        snprintf(buf, sizeof buf, "%d%%", (int)(c->throttle * 100.0f + 0.5f));
        font_draw(x, y + 4.0f, 1.0f, UI_DIM, FONT_LEFT, "THROTTLE");
        font_draw(x + w, y + 4.0f, 1.0f, UI_TEXT, FONT_RIGHT, buf);
    }
    ui_bar(x, y + 14.0f, w, 5.0f, c->throttle, UI_ACCENT);
}

// Small power warning above the dial: steady LOW POWER under 10 %, flashing NO POWER when
// empty (and CAN'T STEER when that leaves a probe with no control). Only crafts that store power.
static void power_warning(const Craft *c) {
    ResTotals t;
    if (c->kind != CRAFT_ROCKET) return;
    res_totals(c, &t);
    if (t.ecMax <= 0.0f) return;
    if (t.ec < 0.5f) {
        if ((g_fl.frames / 20u) % 2u == 0u)
            font_draw((float)HUD_MSG_CX, (float)HUD_WARN_Y, 1.0f, UI_BAD, FONT_CENTER | FONT_SHADOW,
                      res_can_steer(c) ? "NO POWER" : "NO POWER - CAN'T STEER");
    } else if (t.ec < 0.1f * t.ecMax) {
        font_draw((float)HUD_MSG_CX, (float)HUD_WARN_Y, 1.0f, UI_ACCENT, FONT_CENTER | FONT_SHADOW, "LOW POWER");
    }
}

// Angle of attack of a plane in the air; flashes red when the wings stall.
static void panel_aoa(const Craft *c, Vec2d r, Vec2d v) {
    const float cx = (float)HUD_AOA_X + HUD_AOA_W * 0.5f, y = (float)HUD_AOA_Y;
    char buf[16];
    double deg;
    int stall;
    if (!hud_aoa(c, r, v, &deg, &stall)) return;
    ui_panel((float)HUD_AOA_X, y, (float)HUD_AOA_W, (float)HUD_AOA_H);
    const float top = y + 3.0f - (float)(font_small_h() - FONT_SMALL_H) * 0.5f;   // 1 px more gap for bigger text
    if (stall && (g_fl.frames / 15u) % 2u == 0u)
        font_draw(cx, top, 1.0f, UI_BAD, FONT_CENTER, "STALL");
    else if (!stall) font_draw(cx, top, 1.0f, UI_DIM, FONT_CENTER, "AOA");
    snprintf(buf, sizeof buf, "%d DEG", (int)(deg + 0.5));
    font_draw(cx, y + 12.0f, 1.0f, stall ? UI_BAD : UI_TEXT, FONT_CENTER, buf);
}

static void orb_row(float y, const char *label, uint32_t col, const char *value) {
    const float x = (float)HUD_RX + (float)HUD_PAD;
    font_draw(x, y, 1.0f, UI_DIM, FONT_LEFT, label);
    font_draw((float)(HUD_RX + HUD_RW - HUD_PAD), y, 1.0f, col, FONT_RIGHT, value);
}

// APOAPSIS / PERIAPSIS heights with the time to each (the map's maths). Landed: one line.
static void panel_orbit(const Craft *c, Vec2d r, Vec2d v) {
    char buf[24];
    const Orbit *o = &c->orbit;
    double R = g_bodies[c->soi].radius;
    float y = (float)HUD_ORB_Y + 5.0f;
    if (c->grounded || c->parked) {
        ui_panel((float)HUD_RX, (float)HUD_LAND_Y, (float)HUD_RW, (float)HUD_LAND_H);
        font_draw((float)HUD_RX + HUD_RW * 0.5f, (float)HUD_LAND_Y + 6.0f, 1.0f, UI_GOOD, FONT_CENTER,
                  c->kind == CRAFT_ASTRONAUT ? (c->floating ? "SWIMMING" : "ON THE SURFACE")
                                             : (c->floating ? "SPLASHED DOWN" : "LANDED"));
        return;
    }
    ui_panel((float)HUD_RX, (float)HUD_ORB_Y, (float)HUD_RW, (float)HUD_ORB_H);
    {
        Orbit tmp;
        double ta, tp;
        if (!c->onRails) {  // fresh numbers every frame while flying under physics
            orbit_from_state(&tmp, c->soi, g_bodies[c->soi].gm, r, v, g_game.world.time);
            o = &tmp;
        }
        // a straight-up hop is a bound radial path (e = 1, finite ra): not an escape
        if (!isfinite(o->ra)) snprintf(buf, sizeof buf, "ESCAPE");
        else ffmt_dist(buf, (int)sizeof buf, o->ra > R ? o->ra - R : 0.0);
        orb_row(y, "APOAPSIS", UI_TEXT, buf);
        // "---" when there is none or it would be below the surface
        ta = orbit_time_to_apoapsis(o, g_game.world.time);
        tp = o->rp < R ? -1.0 : orbit_time_to_periapsis(o, g_game.world.time);
        mv_fmt_time(buf, (int)sizeof buf, ta);
        orb_row(y + HUD_ROW, "TO AP", UI_TEXT, buf);
        if (o->rp < R) orb_row(y + 2.0f * HUD_ROW, "PERIAPSIS", UI_BAD, "SURFACE");
        else {
            ffmt_dist(buf, (int)sizeof buf, o->rp - R);
            orb_row(y + 2.0f * HUD_ROW, "PERIAPSIS", UI_TEXT, buf);
        }
        mv_fmt_time(buf, (int)sizeof buf, tp);
        orb_row(y + 3.0f * HUD_ROW, "TO PE", UI_TEXT, buf);
    }
}

// Flight messages sit in the gap between the two top panels (HUD_GAP_X..), above
// the craft (the fit zoom puts its nose near y 64), wrapped at spaces to fit.
#define MSG_GAP_W ((float)HUD_MSG_W)

static float msg_width(const char *t, int n) {
    char b[48];
    if (n > (int)sizeof b - 1) n = (int)sizeof b - 1;
    memcpy(b, t, (size_t)n);
    b[n] = '\0';
    return font_width(b, 1.0f, 0);
}

void hud_draw_messages(void) {
    int i;
    float cx = g_fl.mapOpen ? (float)MAP_MSG_CX : (float)HUD_MSG_CX;
    float y = g_game.settings.showFps ? 8.0f + timing_overlay_h() : 8.0f;   // below the fps box (and its LIM line)
    for (i = 0; i < FLIGHT_MSGS; i++) {
        const FlightMsg *m = &g_fl.msg[i];
        const char *s = m->text;
        uint32_t col;
        float a;
        if (m->t <= 0.0f) continue;
        a = m->t < 0.5f ? m->t * 2.0f : 1.0f;
        col = (m->col & 0x00FFFFFFu) | ((uint32_t)(a * 255.0f) << 24);
        while (*s) {
            char line[sizeof m->text];
            const char *rest;
            size_t cut = (size_t)bl_wrap_fn(s, MSG_GAP_W, msg_width, &rest);   // a last line is never one word alone
            memcpy(line, s, cut);
            line[cut] = '\0';
            {   // dim backing: readable over a white craft or a bright sky, fades with the text
                float lw = font_width(line, 1.0f, 0);
                draw_rect(cx - lw * 0.5f - 3.0f, y - 1.5f, lw + 6.0f, 11.0f,
                          RGBA(5, 8, 14, (int)(a * 170.0f)));
            }
            font_draw(cx, y, 1.0f, col, FONT_CENTER | FONT_SHADOW, line);
            y += 11.0f;
            s = rest;
        }
    }
}

void hud_draw_top(void) {
    const World *w = &g_game.world;
    const Craft *c;
    Vec2d r, v;
    float heat;
    if (!flight_active_ok()) {
        hud_draw_messages();
        return;
    }
    c = &w->crafts[w->active];
    heat = heat_frac(c);
    r = v2d_sub(c->pos, body_pos(c->soi, w->time));
    v = v2d_sub(c->vel, body_vel(c->soi, w->time));
    panel_alt(c, r, v);
    panel_craft(c, heat);
    panel_thrust(c);
    hud_draw_rendezvous(w);
    panel_orbit(c, r, v);
    panel_aoa(c, r, v);
    draw_dial(c, v);
    power_warning(c);
    hud_extra_draw(w);
    hud_draw_messages();
    if (c->soi == BODY_SUN && heat <= 0.85f && v2d_len(r) < heat_sun_warn_radius() && (g_fl.frames / 30u) % 2u == 0u)
        font_draw((float)HUD_MSG_CX, 160.0f, 1.0f, UI_ACCENT, FONT_CENTER | FONT_SHADOW, "TOO CLOSE TO THE SUN");
    if (heat > 0.85f && (g_fl.frames / 15u) % 2u == 0u)
        font_draw((float)HUD_MSG_CX, 160.0f, 1.0f, UI_BAD, FONT_CENTER | FONT_BIG | FONT_SHADOW, "OVERHEATING");
}
