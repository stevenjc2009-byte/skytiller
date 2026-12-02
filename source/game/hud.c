// hud.c - top-screen flight HUD: the rocket view stays clear; small dark translucent
// panels in the corners (altitude/speeds, craft/stage/SAS mode/RCS/warp/G/heat, a slim
// throttle strip, Ap/Pe/orbital speed), an attitude dial at the bottom centre with the
// SAS target marker, a low-power warning, and the event message lines. Buttons and the
// fuel / mono / power / ore gauges are on the bottom screen (hud_bottom.c).
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "flight.h"
#include "flight_fmt.h"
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

static void row(float x, float y, const char *label, const char *value) {
    font_draw(x, y, 1.0f, UI_DIM, FONT_LEFT, label);
    font_draw(x + 124.0f, y, 1.0f, UI_TEXT, FONT_RIGHT, value);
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
    const float cx = 200.0f, cy = 210.0f, R = 20.0f;
    float a, sp;
    double tgt;
    int i;
    Vec2f p, q;
    ui_panel(172.0f, 184.0f, 56.0f, 52.0f);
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
        p = dial_pt(cx, cy, va, R - 5.0f);
        draw_rect_outline(p.x - 3.0f, p.y - 3.0f, 6.0f, 6.0f, 1.0f, UI_GOOD);
        p = dial_pt(cx, cy, va + PI_F, R - 5.0f);
        draw_line(p.x - 3.0f, p.y - 3.0f, p.x + 3.0f, p.y + 3.0f, 1.0f, UI_BAD);
        draw_line(p.x - 3.0f, p.y + 3.0f, p.x + 3.0f, p.y - 3.0f, 1.0f, UI_BAD);
    }
    tgt = res_sas_target(c, g_game.world.time);
    if (!isnan(tgt)) {  // SAS target: small cyan wedge just outside the ring, pointing in
        Vec2f l, rr;
        a = (float)tgt - g_fl.cam.rot;
        p = dial_pt(cx, cy, a, R + 1.0f);
        l = dial_pt(cx, cy, a + 0.2f, R + 6.5f);
        rr = dial_pt(cx, cy, a - 0.2f, R + 6.5f);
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
    double rl = v2d_len(r), alt;
    double vs = v2d_dot(v, v2d_scale(r, 1.0 / rl));
    double hs = (v.y * r.x - v.x * r.y) / rl;
    alt = c->onRails ? rl - g_bodies[c->soi].radius : (double)c->altitude;
    if (alt < 0.0) alt = 0.0;
    ui_panel(4.0f, 4.0f, 136.0f, 56.0f);
    font_draw(10.0f, 8.0f, 1.0f, UI_DIM, FONT_LEFT, "ALTITUDE");
    upper(nm, (int)sizeof nm, g_bodies[c->soi].name);
    font_draw(134.0f, 8.0f, 1.0f, UI_DIM, FONT_RIGHT, nm);
    ffmt_dist(buf, (int)sizeof buf, alt);
    font_draw(10.0f, 18.0f, 1.0f, UI_TEXT, FONT_BIG, buf);
    ffmt_speed(buf, (int)sizeof buf, vs, 1);
    row(10.0f, 38.0f, "V/S", buf);
    ffmt_speed(buf, (int)sizeof buf, fabs(hs), 0);
    row(10.0f, 48.0f, "H/S", buf);
}

static void panel_craft(const Craft *c, float heat) {
    const World *w = &g_game.world;
    char buf[32], nm[20];
    int ns = craft_max_stage(c) + 1;
    int tw = 0;   // chars of the right-hand text on the name row ("STAGE 3/4" = 9 -> x 336..390)
    ui_panel(260.0f, 4.0f, 136.0f, 56.0f);
    if (c->kind == CRAFT_ROCKET) {  // next stage to fire, counting up like the event lines
        if (c->nextStage < ns) snprintf(buf, sizeof buf, "STAGE %d/%d", c->nextStage + 1, ns);
        else snprintf(buf, sizeof buf, "NO STAGES");
        tw = (int)strlen(buf);
        font_draw(390.0f, 8.0f, 1.0f, c->nextStage < ns ? UI_TEXT : UI_DIM, FONT_RIGHT, buf);
    } else if (c->kind == CRAFT_ASTRONAUT) {
        tw = 3;
        font_draw(390.0f, 8.0f, 1.0f, UI_TEXT, FONT_RIGHT, "EVA");
    }
    // Name from x=266, right text ends at 390 (6 px/char): keep a 6 px gap between them.
    int maxc = (390 - 266 - 6) / 6 - tw;
    wsfmt_display_name(nm, (int)sizeof nm, c->name, "CRAFT");
    if (maxc < 1) maxc = 1;
    if ((int)strlen(nm) > maxc) nm[maxc] = 0;
    font_draw(266.0f, 8.0f, 1.0f, UI_ACCENT, FONT_LEFT, nm);
    if (c->sas) snprintf(buf, sizeof buf, "SAS %s", flight_sas_name(c->sasMode, 1));
    font_draw(266.0f, 20.0f, 1.0f, !c->sas ? UI_DIM : res_powered(c) ? UI_GOOD : UI_BAD, FONT_LEFT,
              c->sas ? buf : "SAS OFF");
    ffmt_warp(buf, (int)sizeof buf, w->warpIndex);
    font_draw(390.0f, 20.0f, 1.0f, w->warpIndex ? UI_ACCENT : UI_DIM, FONT_RIGHT,
              w->warpIndex ? buf : "1x");
    snprintf(buf, sizeof buf, "%.1f G", (double)g_fl.gforce);
    font_draw(266.0f, 32.0f, 1.0f, g_fl.gforce > 6.0f ? UI_BAD : UI_TEXT, FONT_LEFT, buf);
    if (c->rcsOn) font_draw(319.0f, 32.0f, 1.0f, UI_GOOD, FONT_CENTER, "RCS");
    snprintf(buf, sizeof buf, "HEAT %d%%", (int)(clampf(heat, 0.0f, 1.0f) * 100.0f + 0.5f));
    font_draw(390.0f, 32.0f, 1.0f, heat > 0.6f ? UI_BAD : UI_DIM, FONT_RIGHT, buf);
    ui_bar(266.0f, 45.0f, 124.0f, 6.0f, heat, heat > 0.6f ? UI_BAD : UI_ACCENT);
}

// Slim throttle strip; stage fuel, jetpack fuel and the other gauges are on the bottom screen.
static void panel_thrust(const Craft *c) {
    char buf[24];
    ui_panel(4.0f, 210.0f, 136.0f, 26.0f);
    if (c->kind == CRAFT_ASTRONAUT) {
        font_draw(10.0f, 214.0f, 1.0f, UI_DIM, FONT_LEFT, "JETPACK");
        font_draw(134.0f, 214.0f, 1.0f, UI_TEXT, FONT_RIGHT, c->throttle > 0.0f ? "ON" : "OFF");
    } else {
        snprintf(buf, sizeof buf, "%d%%", (int)(c->throttle * 100.0f + 0.5f));
        row(10.0f, 214.0f, "THROTTLE", buf);
    }
    ui_bar(10.0f, 225.0f, 124.0f, 6.0f, c->throttle, UI_ACCENT);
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
            font_draw(200.0f, 172.0f, 1.0f, UI_BAD, FONT_CENTER | FONT_SHADOW,
                      res_can_steer(c) ? "NO POWER" : "NO POWER - CAN'T STEER");
    } else if (t.ec < 0.1f * t.ecMax) {
        font_draw(200.0f, 172.0f, 1.0f, UI_ACCENT, FONT_CENTER | FONT_SHADOW, "LOW POWER");
    }
}

static void panel_orbit(const Craft *c, Vec2d r, Vec2d v) {
    char buf[24];
    const Orbit *o = &c->orbit;
    double R = g_bodies[c->soi].radius;
    if (c->grounded || c->parked) ui_panel(260.0f, 184.0f, 136.0f, 52.0f);   // landed: no orbit rows
    else ui_panel(260.0f, 160.0f, 136.0f, 76.0f);
    if (c->grounded || c->parked) {
        font_draw(328.0f, 196.0f, 1.0f, UI_GOOD, FONT_CENTER, c->kind == CRAFT_ASTRONAUT ?
                  (c->floating ? "SWIMMING" : "ON THE SURFACE") : (c->floating ? "SPLASHED DOWN" : "LANDED"));
    } else {
        Orbit tmp;
        if (!c->onRails) {  // fresh numbers every frame while flying under physics
            orbit_from_state(&tmp, c->soi, g_bodies[c->soi].gm, r, v, g_game.world.time);
            o = &tmp;
        }
        // a straight-up hop is a bound radial path (e = 1, finite ra): not an escape
        if (!isfinite(o->ra)) snprintf(buf, sizeof buf, "ESCAPE");
        else ffmt_dist(buf, (int)sizeof buf, o->ra > R ? o->ra - R : 0.0);
        row(266.0f, 189.0f, "APOAPSIS", buf);
        {   // time to apoapsis / periapsis (the map's maths): "---" when there is none or it
            // would be below the surface, so it reads blank on an escape, a dive or a pad
            double ta = orbit_time_to_apoapsis(o, g_game.world.time);
            double tp = o->rp < R ? -1.0 : orbit_time_to_periapsis(o, g_game.world.time);
            mv_fmt_time(buf, (int)sizeof buf, ta);
            row(266.0f, 165.0f, "TO AP", buf);
            mv_fmt_time(buf, (int)sizeof buf, tp);
            row(266.0f, 177.0f, "TO PE", buf);
        }
        if (o->rp < R) font_draw(390.0f, 201.0f, 1.0f, UI_BAD, FONT_RIGHT, "SURFACE");
        else {
            ffmt_dist(buf, (int)sizeof buf, o->rp - R);
            row(266.0f, 201.0f, "PERIAPSIS", buf);
        }
        if (o->rp < R) font_draw(266.0f, 201.0f, 1.0f, UI_DIM, FONT_LEFT, "PERIAPSIS");
    }
    ffmt_speed(buf, (int)sizeof buf, v2d_len(v), 0);
    row(266.0f, 222.0f, "ORBIT V", buf);
}

// Flight messages sit in the gap between the two top panels (x 140-260), above
// the craft (the fit zoom puts its nose near y 64), wrapped at spaces to fit.
#define MSG_GAP_W 116.0f

void hud_draw_messages(void) {
    int i;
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
            size_t n = strlen(s), cut = n;
            memcpy(line, s, n + 1);
            while (font_width(line, 1.0f, 0) > MSG_GAP_W) {  // drop the last word
                char *sp = strrchr(line, ' ');
                if (!sp) break;  // one long word: draw it as it is
                *sp = '\0';
                cut = (size_t)(sp - line);
            }
            {   // dim backing: readable over a white craft or a bright sky, fades with the text
                float lw = font_width(line, 1.0f, 0);
                draw_rect(200.0f - lw * 0.5f - 3.0f, y - 1.5f, lw + 6.0f, 11.0f,
                          RGBA(5, 8, 14, (int)(a * 170.0f)));
            }
            font_draw(200.0f, y, 1.0f, col, FONT_CENTER | FONT_SHADOW, line);
            y += 11.0f;
            s += cut;
            while (*s == ' ') s++;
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
    hud_draw_stage_panel(c, v2d_len(r));
    hud_draw_rendezvous(w);
    panel_orbit(c, r, v);
    draw_dial(c, v);
    power_warning(c);
    hud_draw_messages();
    if (c->soi == BODY_SUN && heat <= 0.85f && v2d_len(r) < heat_sun_warn_radius() && (g_fl.frames / 30u) % 2u == 0u)
        font_draw(200.0f, 160.0f, 1.0f, UI_ACCENT, FONT_CENTER | FONT_SHADOW, "TOO CLOSE TO THE SUN");
    if (heat > 0.85f && (g_fl.frames / 15u) % 2u == 0u)
        font_draw(200.0f, 160.0f, 1.0f, UI_BAD, FONT_CENTER | FONT_BIG | FONT_SHADOW, "OVERHEATING");
}
