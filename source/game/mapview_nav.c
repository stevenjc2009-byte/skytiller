// mapview_nav.c - the map's NAVIGATE TO panel: tap a body in the map's body list and the
// bottom screen shows the next transfer there (sim/transfer.h): time to the burn window,
// burn delta-v, direction and length, arrival, periapsis and capture delta-v. The top
// screen marks the burn point on the active craft's orbit and the path after the burn.
// With DEBUG MENU > AUTOPILOT ON it also offers FLY HERE AUTOMATICALLY (flight_ap.h).
// The planner runs a few small units a frame inside a time budget (no long frames).
#include <3ds.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "mapview_int.h"
#include "debugmenu.h"
#include "flight_ap.h"
#include "game.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../platform/input.h"
#include "../platform/log.h"
#include "../platform/timing.h"
#include "../sim/bodies.h"
#include "../sim/transfer.h"
#include "../ui/ui.h"

#define NAV_BUDGET 0.004      // s of planner work a frame at most
#define NAV_MAX_UNITS 12      // planner units a frame at most
#define NAV_PATH_N 64         // samples of the path after the burn
#define COL_BURN RGB(150, 235, 120)
#define ROW_Y(i) (38.0f + 11.0f * (float)(i))

static const float k_panel[4] = { 4.0f, 34.0f, 152.0f, 104.0f };   // replaces the orbit numbers
static const float k_fly[4] = { 162.0f, 37.0f, 152.0f, 44.0f };     // replaces the craft list

static struct {
    int open, target;
    int running, dirty, have;   // planner job running / plan again / plan holds a result
    int uid, soi, hadOrbit;     // craft and orbit the plan was made for
    double rp, ra;
    TransferJob job;
    TransferPlan plan;
    int flyReq1;                // 1 + body FLY HERE asked for (0 none), taken by flight.c
    int nPath;                  // path after the burn (relative to the SOI body)
    double pathKey, pathR;   // path built for this burn time and outer radius
    Vec2f path[NAV_PATH_N];
} s_nav;   // zero: closed

static void upper(char *d, int n, const char *s) {
    int i;
    for (i = 0; i < n - 1 && s[i]; i++) d[i] = (char)(s[i] >= 'a' && s[i] <= 'z' ? s[i] - 32 : s[i]);
    d[i] = '\0';
}

int mv_nav_open(void) { return s_nav.open; }
int mv_nav_target(void) { return s_nav.open ? s_nav.target : -1; }

void mv_nav_set(int body) {
    if (body < 0 || body >= BODY_COUNT) return;
    if (!s_nav.open || s_nav.target != body) {
        s_nav.have = 0;
        s_nav.running = 0;
        s_nav.nPath = 0;
    }
    s_nav.open = 1;
    s_nav.target = body;
    s_nav.dirty = 1;
    log_printf("nav: open target=%s", g_bodies[body].name);
}

void mv_nav_close(void) {
    if (s_nav.open) log_printf("nav: closed");
    s_nav.open = 0;
    s_nav.running = 0;
}

void mv_nav_dirty(void) { s_nav.dirty = 1; }

int mapview_fly_request(void) {
    int b = s_nav.flyReq1 - 1;
    s_nav.flyReq1 = 0;
    return b;
}

static int fly_offered(void) {
    return s_nav.open && g_game.settings.debugMenu && debugmenu_autopilot();
}

static int fly_ok(void) {
    return fly_offered() && (!s_nav.have || s_nav.plan.ok) && s_nav.target != BODY_SUN &&
           flight_ap_target() != s_nav.target;
}

int mv_nav_hit(int x, int y) {
    float fx = (float)x, fy = (float)y;
    if (!s_nav.open) return 0;
    if (fx >= k_panel[0] && fx < k_panel[0] + k_panel[2] && fy >= k_panel[1] && fy < k_panel[1] + k_panel[3])
        return 1;
    return fly_offered() && fx >= k_fly[0] && fx < k_fly[0] + k_fly[2] && fy >= k_fly[1] && fy < k_fly[1] + k_fly[3];
}

int mv_nav_fly_area(void) { return fly_offered(); }

// Has the craft, its SOI or its orbit changed since the plan, or has the window gone by?
static int plan_stale(const World *w) {
    const Craft *c = &w->crafts[w->active];
    Orbit o;
    int has = mv_orbit_of(w, w->active, &o) && !c->grounded && !c->parked;
    if (c->uid != s_nav.uid || c->soi != s_nav.soi || has != s_nav.hadOrbit) return 1;
    if (has && (fabs(o.rp - s_nav.rp) > 0.002 * s_nav.rp ||
                (isfinite(o.ra) != isfinite(s_nav.ra)) ||
                (isfinite(o.ra) && fabs(o.ra - s_nav.ra) > 0.002 * s_nav.ra)))
        return 1;
    return s_nav.have && s_nav.plan.ok && s_nav.plan.legKind != LEG_LOCAL &&   // LOCAL has no burn window
           w->time > s_nav.plan.tStart + s_nav.plan.burnTime + 5.0;
}

static void begin_plan(const World *w) {
    const Craft *c = &w->crafts[w->active];
    Orbit o;
    s_nav.uid = c->uid;
    s_nav.soi = c->soi;
    s_nav.hadOrbit = mv_orbit_of(w, w->active, &o) && !c->grounded && !c->parked;
    s_nav.rp = s_nav.hadOrbit ? o.rp : 0.0;
    s_nav.ra = s_nav.hadOrbit ? o.ra : 0.0;
    s_nav.dirty = 0;
    if (transfer_begin(&s_nav.job, w, w->active, s_nav.target, 0.0)) {
        s_nav.running = 1;
    } else {   // refused at once: the reason is in job.plan.why
        s_nav.running = 0;
        s_nav.plan = s_nav.job.plan;
        s_nav.have = 1;
        s_nav.nPath = 0;
        log_printf("nav: refused target=%s why='%s'", g_bodies[s_nav.target].name, s_nav.plan.why);
    }
}

static void finish_plan(const World *w) {
    const TransferPlan *p;
    s_nav.plan = s_nav.job.plan;
    s_nav.have = 1;
    s_nav.running = 0;
    s_nav.nPath = 0;
    s_nav.pathKey = -1.0;
    p = &s_nav.plan;
    if (p->ok)
        log_printf("nav: plan target=%s leg=%s burn_in=%.0f dv=%.1f pro=%d heading=%.3f burn_time=%.1f "
                   "arrive_in=%.0f pe_alt=%.0f capture=%.1f total=%.0f have=%.0f enc=%d launch=%d short=%d",
                   g_bodies[p->target].name, g_bodies[p->legTarget].name, p->tStart - w->time, p->dv,
                   p->prograde, p->burnHeading, p->burnTime, p->tArrive - w->time, p->altArrive,
                   p->dvCapture, p->dvTotal, p->dvHave, p->encounter, p->needsLaunch, p->shortDv);
    else
        log_printf("nav: no plan target=%s why='%s'", g_bodies[s_nav.target].name, p->why);
}

void mv_nav_update(World *w) {
    double t0;
    int units = 0;
    if (!s_nav.open) return;
    if (input_pressed(KEY_B)) { mv_nav_close(); return; }
    if (!mv_craft_ok(w, w->active)) { s_nav.have = 0; s_nav.running = 0; return; }
    if (fly_ok() && ui_tap(k_fly[0], k_fly[1], k_fly[2], k_fly[3])) {
        s_nav.flyReq1 = s_nav.target + 1;
        log_printf("nav: fly here target=%s", g_bodies[s_nav.target].name);
    }
    if (!s_nav.running && (s_nav.dirty || !s_nav.have || plan_stale(w))) begin_plan(w);
    else if (s_nav.running && !s_nav.dirty && s_nav.have && plan_stale(w)) s_nav.dirty = 1;
    t0 = timing_seconds();
    while (s_nav.running && units < NAV_MAX_UNITS && timing_seconds() - t0 < NAV_BUDGET) {
        units++;
        if (transfer_step(&s_nav.job, 1)) finish_plan(w);
    }
}

// ---------- bottom screen ----------

static void row(int i, const char *label, uint32_t lcol, uint32_t vcol, const char *val) {
    font_draw(10.0f, ROW_Y(i), 1.0f, lcol, 0, label);
    font_draw(150.0f, ROW_Y(i), 1.0f, vcol, FONT_RIGHT, val);
}

static void fmt_dv(char *b, int n, double dv) {
    if (!isfinite(dv)) snprintf(b, (size_t)n, "---");
    else if (dv < 9999.5) snprintf(b, (size_t)n, "%.0f M/S", dv);
    else snprintf(b, (size_t)n, "%.1f KM/S", dv / 1000.0);
}

// Small arrow: the craft's nose at rotation rot (0 = up the screen, + = counter-clockwise).
static void arrow(float x, float y, double rot, uint32_t col) {
    float dx = -sinf((float)rot), dy = -cosf((float)rot);
    draw_line(x - dx * 4.0f, y - dy * 4.0f, x + dx * 2.0f, y + dy * 2.0f, 1.0f, col);
    draw_tri(x + dx * 5.0f, y + dy * 5.0f, x + dx * 1.0f - dy * 3.0f, y + dy * 1.0f + dx * 3.0f,
             x + dx * 1.0f + dy * 3.0f, y + dy * 1.0f - dx * 3.0f, col);
}

void mv_nav_draw_bottom(const World *w) {
    const TransferPlan *p = &s_nav.plan;
    char b[40], nm[16], lab[24];
    double t = w->time;
    upper(nm, (int)sizeof nm, g_bodies[s_nav.target].name);
    ui_panel(k_panel[0], k_panel[1], k_panel[2], k_panel[3]);
    row(0, "NAVIGATE TO", UI_ACCENT, UI_ACCENT, nm);
    if (!s_nav.have) {
        font_draw(80.0f, ROW_Y(4), 1.0f, UI_DIM, FONT_CENTER, "WORKING OUT THE ROUTE");
    } else if (!p->ok) {
        char l1[40], l2[40];
        const char *s = p->why;
        int len = (int)strlen(s), cut = len;
        if (len > 23) { for (cut = 23; cut > 0 && s[cut] != ' '; cut--) {} if (cut == 0) cut = 23; }
        snprintf(l1, sizeof l1, "%.*s", cut, s);
        snprintf(l2, sizeof l2, "%s", s[cut] == ' ' ? s + cut + 1 : s + cut);
        font_draw(80.0f, ROW_Y(3), 1.0f, UI_DIM, FONT_CENTER, "NO ROUTE");
        font_draw(80.0f, ROW_Y(4) + 2.0f, 1.0f, UI_BAD, FONT_CENTER, l1);
        if (l2[0]) font_draw(80.0f, ROW_Y(5) + 2.0f, 1.0f, UI_BAD, FONT_CENTER, l2);
    } else if (p->legKind == LEG_LOCAL && !p->needsLaunch) {   // no burn to show: 0 m/s rows read wrong
        snprintf(b, sizeof b, "ORBITING %s", nm);
        font_draw(80.0f, ROW_Y(3), 1.0f, UI_GOOD, FONT_CENTER, "ALREADY THERE");
        font_draw(80.0f, ROW_Y(4) + 2.0f, 1.0f, UI_TEXT, FONT_CENTER, b);
    } else {
        double tb = p->tStart - t;
        uint32_t soon = tb < 60.0 ? UI_ACCENT : UI_TEXT, dvc = p->shortDv ? UI_BAD : UI_TEXT;
        if (tb < 0.0 && t < p->tStart + p->burnTime) snprintf(b, sizeof b, "NOW");
        else mv_fmt_time(b, sizeof b, tb);
        row(1, p->needsLaunch ? "WINDOW IN" : "BURN IN", UI_DIM, soon, b);
        fmt_dv(b, sizeof b, p->dv);
        row(2, "BURN", UI_DIM, dvc, b);
        row(3, "DIRECTION", UI_DIM, UI_TEXT, p->prograde > 0 ? "PROGRADE" : "RETROGRADE");
        arrow(150.0f - font_width(p->prograde > 0 ? "PROGRADE" : "RETROGRADE", 1.0f, 0) - 9.0f,
              ROW_Y(3) + 4.0f, p->burnHeading, COL_BURN);
        if (isfinite(p->burnTime)) mv_fmt_time(b, sizeof b, p->burnTime); else snprintf(b, sizeof b, "NO FUEL");
        row(4, "BURN TIME", UI_DIM, isfinite(p->burnTime) ? UI_TEXT : UI_BAD, b);
        mv_fmt_time(b, sizeof b, p->tArrive - t);
        row(5, p->legKind == LEG_PARENT ? "LEAVE SOI IN" : "ARRIVE IN", UI_DIM, p->encounter ? UI_TEXT : UI_DIM, b);
        upper(nm, (int)sizeof nm, g_bodies[p->legTarget].name);
        snprintf(lab, sizeof lab, "PE AT %s", nm);
        mv_fmt_dist(b, sizeof b, p->altArrive);
        row(6, lab, UI_DIM, p->altArrive < 0.0 ? UI_BAD : UI_TEXT, b);
        fmt_dv(b, sizeof b, p->dvCapture);
        row(7, "CAPTURE", UI_DIM, dvc, b);
        if (p->dvTotal < 9999.5 && p->dvHave < 9999.5) snprintf(b, sizeof b, "%.0f/%.0f", p->dvTotal, p->dvHave);
        else snprintf(b, sizeof b, "%.1fK/%.1fK", p->dvTotal / 1000.0, p->dvHave / 1000.0);
        row(8, "DV NEED/HAVE", UI_DIM, p->shortDv ? UI_BAD : UI_GOOD, b);
    }
    if (s_nav.running && s_nav.have && fmod(timing_seconds(), 1.0) < 0.5)
        draw_rect(147.0f, 36.0f, 3.0f, 3.0f, UI_DIM);   // blinking dot: a fresh plan is on its way
}

void mv_nav_draw_fly(void) {
    if (fly_offered()) {
        int on = flight_ap_target() == s_nav.target, ok = fly_ok();
        ui_button(k_fly[0], k_fly[1], k_fly[2], k_fly[3], -1, NULL, (on ? UI_ON : 0) | (ok || on ? 0 : UI_DISABLED));
        font_draw(k_fly[0] + k_fly[2] * 0.5f, k_fly[1] + 7.0f, 1.0f, ok || on ? UI_ACCENT : UI_DIM,
                  FONT_CENTER | FONT_BIG, on ? "AUTOPILOT" : "FLY HERE");
        font_draw(k_fly[0] + k_fly[2] * 0.5f, k_fly[1] + 27.0f, 1.0f, ok || on ? UI_TEXT : UI_DIM, FONT_CENTER,
                  on ? "FLYING THERE" : "AUTOMATICALLY");
    }
}

// ---------- top screen ----------

// Path after the burn (cached per plan): the craft's orbit at tBurn plus the burn's dv.
static void build_path(const Orbit *o, double maxR) {
    const TransferPlan *p = &s_nav.plan;
    Vec2d r, v, pts[2 * NAV_PATH_N];
    Orbit after;
    double soi = g_bodies[o->body].soi;
    int i, n, first = 0;
    s_nav.pathKey = p->tBurn;
    s_nav.pathR = maxR;
    if (maxR > soi) maxR = soi;   // only as far as the screen shows: dense dashes near the body
    s_nav.nPath = 0;
    orbit_state_at(o, p->tBurn, &r, &v);
    v = v2d_add(v, p->dvVec);
    if (orbit_from_state(&after, o->body, g_bodies[o->body].gm, r, v, p->tBurn) != 0) return;
    // a path that leaves the SOI is sampled periapsis-centred from the SOI back in to the SOI
    // out again: when the burn is outbound (at or past periapsis) only the outgoing half is
    // where the craft will go - the incoming half drew loose dashes across the map
    if (isfinite(after.ra) && after.ra <= maxR) {
        n = orbit_sample(&after, pts, NAV_PATH_N, maxR);
    } else {
        n = orbit_sample(&after, pts, 2 * NAV_PATH_N, maxR);
        // a prograde burn is the new periapsis (r.v ~ 0, either sign): outgoing half only
        if (p->prograde || r.x * v.x + r.y * v.y >= 0.0) first = n / 2;
        if (n - first > NAV_PATH_N) {   // inbound: keep every other sample
            for (i = 0; 2 * i < n; i++) pts[i] = pts[2 * i];
            n = (n + 1) / 2;
        }
    }
    for (i = first; i < n; i++) s_nav.path[s_nav.nPath++] = v2f((float)pts[i].x, (float)pts[i].y);
}

void mv_nav_draw_top(const World *w, const Vec2f *bp, float sc) {
    const TransferPlan *p = &s_nav.plan;
    Orbit o;
    Vec2d r, v;
    Vec2f q, c;
    float tr, dx, dy, d;
    int i;
    if (!s_nav.open) return;
    // ring round the target
    c = bp[s_nav.target];
    tr = (float)(g_bodies[s_nav.target].radius * (double)sc) + 5.0f;
    if (tr < 7.0f) tr = 7.0f;
    if (c.x > -tr && c.x < 400.0f + tr && c.y > -tr && c.y < 240.0f + tr)
        for (i = 0; i < 24; i++) {   // dashed circle
            float a0 = (float)i * 0.2618f, a1 = a0 + 0.17f;
            if (i % 2) continue;
            draw_line(c.x + cosf(a0) * tr, c.y + sinf(a0) * tr, c.x + cosf(a1) * tr, c.y + sinf(a1) * tr, 1.0f, COL_BURN);
            draw_line(c.x + cosf(a0 + 3.1416f) * tr, c.y + sinf(a0 + 3.1416f) * tr,
                      c.x + cosf(a1 + 3.1416f) * tr, c.y + sinf(a1 + 3.1416f) * tr, 1.0f, COL_BURN);
        }
    if (!s_nav.have || !p->ok || p->needsLaunch || p->legKind == LEG_LOCAL || !mv_craft_ok(w, w->active)) return;
    if (!mv_orbit_of(w, w->active, &o) || o.body != w->crafts[w->active].soi) return;
    c = bp[o.body];
    {   // farthest screen corner from the body, in metres (+10%)
        float fx = c.x < 200.0f ? 400.0f - c.x : c.x, fy = c.y < 120.0f ? 240.0f - c.y : c.y;
        double vr = 1.1 * (double)hypotf(fx, fy) / (double)sc;
        if (s_nav.pathKey != p->tBurn || vr > 1.25 * s_nav.pathR || vr < 0.8 * s_nav.pathR) build_path(&o, vr);
    }
    for (i = 0; i + 1 < s_nav.nPath; i += 2) {   // dashed: a planned path, not a real one
        float x1 = c.x + s_nav.path[i].x * sc, y1 = c.y - s_nav.path[i].y * sc;
        float x2 = c.x + s_nav.path[i + 1].x * sc, y2 = c.y - s_nav.path[i + 1].y * sc;
        if ((x1 < -4.0f && x2 < -4.0f) || (x1 > 404.0f && x2 > 404.0f) || (y1 < -4.0f && y2 < -4.0f) ||
            (y1 > 244.0f && y2 > 244.0f))
            continue;
        draw_line(x1, y1, x2, y2, 1.0f, RGBA(150, 235, 120, 170));
    }
    orbit_state_at(&o, p->tBurn, &r, &v);
    q = v2f(c.x + (float)r.x * sc, c.y - (float)r.y * sc);
    if (q.x < -10.0f || q.x > 410.0f || q.y < -10.0f || q.y > 250.0f) return;
    dx = (float)p->dvVec.x; dy = (float)-p->dvVec.y;
    d = hypotf(dx, dy);
    if (d > 0.0f) { dx /= d; dy /= d; }
    draw_circle(q.x, q.y, 4.0f, RGBA(0, 0, 0, 180));
    draw_circle(q.x, q.y, 3.0f, COL_BURN);
    draw_line(q.x, q.y, q.x + dx * 11.0f, q.y + dy * 11.0f, 1.0f, COL_BURN);
    draw_tri(q.x + dx * 14.0f, q.y + dy * 14.0f, q.x + dx * 9.0f - dy * 3.0f, q.y + dy * 9.0f + dx * 3.0f,
             q.x + dx * 9.0f + dy * 3.0f, q.y + dy * 9.0f - dx * 3.0f, COL_BURN);
    // Behind the burn arrow first; if a body or craft label is there, try above, below, left, right.
    if (!mv_label(q.x - dx * 9.0f, q.y - dy * 9.0f - 4.0f, COL_BURN, FONT_CENTER, "BURN") &&
        !mv_label(q.x, q.y - 18.0f, COL_BURN, FONT_CENTER, "BURN") &&
        !mv_label(q.x, q.y + 11.0f, COL_BURN, FONT_CENTER, "BURN") &&
        !mv_label(q.x - 18.0f, q.y - 4.0f, COL_BURN, FONT_RIGHT, "BURN"))
        mv_label(q.x + 18.0f, q.y - 4.0f, COL_BURN, 0, "BURN");
}
