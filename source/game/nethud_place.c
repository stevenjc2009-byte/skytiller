// nethud_place.c - tag and edge-arrow placement, see nethud_place.h.
#include <math.h>
#include <stddef.h>
#include "nethud_place.h"

float nh_fade(double distM) {
    double t = (distM - NH_FADE_NEAR) / (NH_FADE_FAR - NH_FADE_NEAR);
    return t <= 0.0 ? 0.0f : t >= 1.0 ? 1.0f : (float)t;
}

static int rect_hit(const NhRect *r, float x0, float y0, float x1, float y1) {
    return x0 < r->x1 && x1 > r->x0 && y0 < r->y1 && y1 > r->y0;
}

static int circ_hit(const NhCircle *c, float x0, float y0, float x1, float y1) {
    float nx = c->x < x0 ? x0 : c->x > x1 ? x1 : c->x, ny = c->y < y0 ? y0 : c->y > y1 ? y1 : c->y;
    float dx = c->x - nx, dy = c->y - ny;
    return dx * dx + dy * dy < c->r * c->r;
}

// 1 = the box is on the screen and overlaps no HUD box and no craft disc.
static int free_box(float x0, float y0, float x1, float y1, const NhRect *av, int na, const NhCircle *ci, int nc,
                    float sw, float sh) {
    int i;
    if (x0 < 1.0f || y0 < 1.0f || x1 > sw - 1.0f || y1 > sh - 1.0f) return 0;
    for (i = 0; i < na; i++) if (rect_hit(&av[i], x0, y0, x1, y1)) return 0;
    for (i = 0; i < nc; i++) if (circ_hit(&ci[i], x0, y0, x1, y1)) return 0;
    return 1;
}

static int behind_hud(float px, float py, const NhRect *av, int na) {
    int i;
    for (i = 0; i < na; i++) if (px >= av[i].x0 && px <= av[i].x1 && py >= av[i].y0 && py <= av[i].y1) return 1;
    return 0;
}

static int place_tag(NhPlace *o, float px, float py, float r, float w, const NhRect *av, int na, const NhCircle *ci,
                     int nc, float sw, float sh) {
    const float h = NH_LABEL_H;
    float cx[4], cy[4];
    int k;
    cx[0] = px - w * 0.5f; cy[0] = py - r - 3.0f - h;           // above
    cx[1] = px - w * 0.5f; cy[1] = py + r + 3.0f;               // below
    cx[2] = px + r + 4.0f; cy[2] = py - h * 0.5f;               // right
    cx[3] = px - r - 4.0f - w; cy[3] = py - h * 0.5f;           // left
    for (k = 0; k < 4; k++) {
        float x = cx[k], y = cy[k];
        if (k < 2) {   // keep a centred label on the screen by sliding it sideways
            if (x < 2.0f) x = 2.0f;
            if (x + w > sw - 2.0f) x = sw - 2.0f - w;
        }
        if (!free_box(x, y, x + w, y + h, av, na, ci, nc, sw, sh)) continue;
        o->mode = NH_TAG; o->lx = x; o->ly = y; o->lw = w; o->lh = h;
        o->ax = px; o->ay = py; o->dx = 0.0f; o->dy = -1.0f;
        return 1;
    }
    return 0;
}

// Position s (px along the inset screen outline, clockwise from the top-left corner).
// edge: 0 top, 1 right, 2 bottom, 3 left.
static void perim(float s, float sw, float sh, float *x, float *y, int *edge) {
    const float m = NH_EDGE, W = sw - 2.0f * m, H = sh - 2.0f * m, P = 2.0f * (W + H);
    while (s < 0.0f) s += P;
    while (s >= P) s -= P;
    if (s < W) { *x = m + s; *y = m; *edge = 0; }
    else if (s < W + H) { *x = sw - m; *y = m + (s - W); *edge = 1; }
    else if (s < 2.0f * W + H) { *x = sw - m - (s - W - H); *y = sh - m; *edge = 2; }
    else { *x = m; *y = sh - m - (s - 2.0f * W - H); *edge = 3; }
}

// Where along the outline the line from the screen centre to (px, py) leaves the inset rectangle.
static float outline_pos(float px, float py, float sw, float sh) {
    const float m = NH_EDGE, W = sw - 2.0f * m, H = sh - 2.0f * m;
    float cx = sw * 0.5f, cy = sh * 0.5f, dx = px - cx, dy = py - cy, tx = 1e30f, ty = 1e30f, t;
    if (fabsf(dx) > 1e-6f) tx = (dx > 0.0f ? sw - m - cx : m - cx) / dx;
    if (fabsf(dy) > 1e-6f) ty = (dy > 0.0f ? sh - m - cy : m - cy) / dy;
    if (tx > 1e29f && ty > 1e29f) { dx = 0.0f; dy = -1.0f; ty = (m - cy) / dy; }
    t = tx < ty ? tx : ty;
    {
        float x = cx + dx * t, y = cy + dy * t;
        if (tx < ty) return dx > 0.0f ? W + (y - m) : 2.0f * W + H + (H - (y - m));   // right / left edge
        return dy > 0.0f ? W + H + (W - (x - m)) : (x - m);                           // bottom / top edge
    }
}

static void arrow_box(int edge, float tx, float ty, float w, float *x0, float *y0) {
    const float h = NH_LABEL_H;
    switch (edge) {
    case 0: *x0 = tx - w * 0.5f; *y0 = ty + 9.0f; break;          // top edge: label below the arrow
    case 1: *x0 = tx - 10.0f - w; *y0 = ty - h * 0.5f; break;     // right edge: label to its left
    case 2: *x0 = tx - w * 0.5f; *y0 = ty - 9.0f - h; break;      // bottom edge: label above
    default: *x0 = tx + 10.0f; *y0 = ty - h * 0.5f; break;        // left edge: label to its right
    }
    if (*x0 < 2.0f) *x0 = 2.0f;
    if (*x0 + w > 398.0f) *x0 = 398.0f - w;
}

// The arrow with its tip at (tx, ty), when nothing is in the way there.
static int try_arrow(NhPlace *o, float px, float py, float tx, float ty, int edge, float w, const NhRect *av, int na,
                     const NhCircle *ci, int nc, float sw, float sh) {
    float lx, ly, ux0, uy0, ux1, uy1, dx, dy, dl;
    arrow_box(edge, tx, ty, w, &lx, &ly);
    ux0 = (tx < lx ? tx : lx); ux1 = (tx > lx + w ? tx : lx + w);
    uy0 = (ty < ly ? ty : ly); uy1 = (ty > ly + NH_LABEL_H ? ty : ly + NH_LABEL_H);
    if (ux0 > tx - 6.0f) ux0 = tx - 6.0f;
    if (ux1 < tx + 6.0f) ux1 = tx + 6.0f;
    if (uy0 > ty - 6.0f) uy0 = ty - 6.0f;
    if (uy1 < ty + 6.0f) uy1 = ty + 6.0f;
    if (!free_box(ux0, uy0, ux1, uy1, av, na, ci, nc, sw + 2.0f, sh + 2.0f)) return 0;
    dx = px - tx; dy = py - ty;
    dl = sqrtf(dx * dx + dy * dy);
    if (dl < 1e-3f) { dx = 0.0f; dy = -1.0f; } else { dx /= dl; dy /= dl; }
    o->mode = NH_ARROW; o->lx = lx; o->ly = ly; o->lw = w; o->lh = NH_LABEL_H;
    o->ax = tx; o->ay = ty; o->dx = dx; o->dy = dy;
    return 1;
}

static int place_arrow(NhPlace *o, float px, float py, float w, const NhRect *av, int na, const NhCircle *ci, int nc,
                       float sw, float sh) {
    const float m = NH_EDGE, P = 2.0f * ((sw - 2.0f * m) + (sh - 2.0f * m));
    float s0 = outline_pos(px, py, sw, sh), step = 4.0f, tx, ty, y;
    int k, n = (int)(P / step), edge;
    perim(s0, sw, sh, &tx, &ty, &edge);
    if (edge == 0)        // straight up: below the message zone, not round the corner of the screen
        for (y = ty; y <= 72.0f; y += 2.0f)
            if (try_arrow(o, px, py, tx, y, 0, w, av, na, ci, nc, sw, sh)) return 1;
    for (k = 0; k <= n; k++) {
        float off = ((k & 1) ? 1.0f : -1.0f) * (float)((k + 1) / 2) * step;
        perim(s0 + off, sw, sh, &tx, &ty, &edge);
        if (try_arrow(o, px, py, tx, ty, edge, w, av, na, ci, nc, sw, sh)) return 1;
    }
    return 0;
}

void nh_place(NhPlace *o, float px, float py, float craftR, float labW, double distM, const NhRect *av, int na,
              const NhCircle *ci, int nc, float sw, float sh) {
    int shown = px >= 0.0f && px <= sw && py >= 0.0f && py <= sh && !behind_hud(px, py, av, na);
    o->mode = NH_NONE;
    o->alpha = 1.0f;
    if (!(px == px) || !(py == py)) return;   // NaN
    if (shown) {
        o->alpha = nh_fade(distM);
        if (o->alpha <= 0.0f) return;
        place_tag(o, px, py, craftR, labW, av, na, ci, nc, sw, sh);
        return;
    }
    if (distM > NH_ARROW_RANGE) return;
    place_arrow(o, px, py, labW, av, na, ci, nc, sw, sh);
}
