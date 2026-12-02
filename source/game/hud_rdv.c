// hud_rdv.c - rendezvous readout (GAME-3): when another craft is within DOCK_RANGE (2 km), a
// small panel under the stage panel shows its name, the distance (port to port when both
// crafts have a free docking port, else centre to centre) and the relative speed, with
// CLOSING / OPENING. The target is the craft the camera is watching, else the nearest one.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "flight.h"
#include "../gfx/font.h"
#include "../sim/dock.h"
#include "../ui/ui.h"

static int rdv_target(const World *w) {
    int ci = flight_cam_index();
    if (ci >= 0 && ci != w->active && w->crafts[ci].alive && w->crafts[ci].kind != CRAFT_DEBRIS) return ci;
    return world_nearest_craft(w);
}

#define RDV_FACES 8

// Free docking faces of c in world coordinates (at most RDV_FACES).
static int faces(const Craft *c, Vec2d *out) {
    Vec2f t, n;
    int i, k = 0;
    for (i = 0; i < c->nparts && k < RDV_FACES; i++)
        if (dock_face(c, i, &t, &n)) out[k++] = craft_local_to_world(c, t);
    return k;
}

// Nearest pair of free docking faces; 0 if either craft has none.
static int port_gap(const Craft *a, const Craft *b, double *gap) {
    Vec2d fa[RDV_FACES], fb[RDV_FACES];
    int na = faces(a, fa), nb = na ? faces(b, fb) : 0, i, j;
    if (!na || !nb) return 0;
    *gap = 1e300;
    for (i = 0; i < na; i++)
        for (j = 0; j < nb; j++) {
            double d = v2d_len(v2d_sub(fb[j], fa[i]));
            if (d < *gap) *gap = d;
        }
    return 1;
}

static void rdv_row(float y, const char *label, uint32_t col, const char *value) {
    font_draw(10.0f, y, 1.0f, UI_DIM, FONT_LEFT, label);
    font_draw(134.0f, y, 1.0f, col, FONT_RIGHT, value);
}

void hud_draw_rendezvous(const World *w) {
    const Craft *a = &w->crafts[w->active], *b;
    char buf[24], nm[20];
    double dist, gap, rate, rv;
    Vec2d d, v;
    int ti, i, ports;
    if (a->kind != CRAFT_ROCKET || a->grounded || a->parked) return;
    ti = rdv_target(w);
    if (ti < 0) return;
    b = &w->crafts[ti];
    d = v2d_sub(b->pos, a->pos);
    dist = v2d_len(d);
    if (dist > DOCK_RANGE || b->soi != a->soi) return;
    v = v2d_sub(b->vel, a->vel);
    rv = v2d_len(v);
    rate = dist > 1e-6 ? v2d_dot(d, v) / dist : 0.0;   // < 0: closing
    ports = port_gap(a, b, &gap);
    ui_panel(4.0f, 110.0f, 136.0f, 40.0f);
    for (i = 0; b->name[i] && i < (int)sizeof nm - 1; i++)
        nm[i] = (b->name[i] >= 'a' && b->name[i] <= 'z') ? (char)(b->name[i] - 32) : b->name[i];
    nm[i] = 0;
    font_draw(10.0f, 114.0f, 1.0f, UI_DIM, FONT_LEFT, "TARGET");
    font_draw(134.0f, 114.0f, 1.0f, UI_TEXT, FONT_RIGHT, nm[0] ? nm : "CRAFT");
    if (ports) dist = gap;
    if (dist < 100.0) snprintf(buf, sizeof buf, "%.1f m", dist);
    else snprintf(buf, sizeof buf, "%.0f m", dist);
    rdv_row(126.0f, ports ? "PORT GAP" : "DISTANCE", UI_TEXT, buf);
    if (rv < 100.0) snprintf(buf, sizeof buf, "%.2f m/s", rv);
    else snprintf(buf, sizeof buf, "%.0f m/s", rv);
    rdv_row(138.0f, rate < 0.0 ? "CLOSING" : "OPENING",
            rate < 0.0 && rv > DOCK_SPEED && dist < 50.0 ? UI_BAD : UI_TEXT, buf);
}
