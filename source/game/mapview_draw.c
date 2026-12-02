// mapview_draw.c - top screen of the orbital map.
// Draw order keeps state switches low: background, discs, rings, lines, icons, text.
#include <math.h>
#include <stdio.h>
#include "mapview_int.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../render/planettex.h"
#include "../sim/bodies.h"
#include "../ui/ui.h"

#define SW 400.0f
#define SH 240.0f
#define COL_ENC RGB(110, 235, 210)

static uint32_t shade(Rgb8 c, float k, int a) {
    float r = (float)c.r * k, g = (float)c.g * k, b = (float)c.b * k;
    return RGBA((int)clampf(r, 0.0f, 255.0f), (int)clampf(g, 0.0f, 255.0f),
                (int)clampf(b, 0.0f, 255.0f), a);
}

static int on_screen(Vec2f p, float m) { return p.x > -m && p.x < SW + m && p.y > -m && p.y < SH + m; }

// Circle outline from short chords; only the pieces on screen are drawn (the
// radius may be thousands of pixels, so a fixed chord count would look coarse).
void mv_ring(float cx, float cy, float r, uint32_t col) {
    int n, i;
    float c, s, x, y, px, py, d = hypotf(cx - 200.0f, cy - 120.0f);
    if (r < 3.0f || r > 6000.0f) return;
    if (d + 235.0f < r || fabsf(d - r) > 240.0f) return;   // encloses or misses the screen
    n = (int)(r * 0.9f);
    if (n < 24) n = 24;
    if (n > 360) n = 360;
    c = cosf(6.2831853f / (float)n); s = sinf(6.2831853f / (float)n);
    x = r; y = 0.0f; px = cx + x; py = cy;
    for (i = 0; i < n; i++) {
        float nx = x * c - y * s, ny = x * s + y * c, qx, qy;
        x = nx; y = ny; qx = cx + x; qy = cy + y;
        if (!((px < -4.0f && qx < -4.0f) || (px > SW + 4.0f && qx > SW + 4.0f) ||
              (py < -4.0f && qy < -4.0f) || (py > SH + 4.0f && qy > SH + 4.0f)))
            draw_line(px, py, qx, qy, 1.0f, col);
        px = qx; py = qy;
    }
}

// Orbit polyline from cached relative samples; origin = screen position of the body.
// Segments under the planet (r < minR) are skipped (suborbital paths).
void mv_poly(const Vec2f *pts, int n, int stride, float ox, float oy, float sc,
                 float minR2, uint32_t col) {
    int i = 0;
    while (i < n - 1) {
        int j = i + stride < n ? i + stride : n - 1;
        float x1 = ox + pts[i].x * sc, y1 = oy - pts[i].y * sc;
        float x2 = ox + pts[j].x * sc, y2 = oy - pts[j].y * sc;
        int outx = (x1 < -4.0f && x2 < -4.0f) || (x1 > SW + 4.0f && x2 > SW + 4.0f);
        int outy = (y1 < -4.0f && y2 < -4.0f) || (y1 > SH + 4.0f && y2 > SH + 4.0f);
        int under = pts[i].x * pts[i].x + pts[i].y * pts[i].y < minR2 &&
                    pts[j].x * pts[j].x + pts[j].y * pts[j].y < minR2;
        if (!outx && !outy && !under) draw_line(x1, y1, x2, y2, 1.0f, col);
        i = j;
    }
}

// Fixed pseudo-random star field (no parallax), drawn behind everything.
static void draw_stars(void) {
    uint32_t s = 0x9e3779b1u;
    int i;
    for (i = 0; i < 80; i++) {
        float x, y;
        int a, b;
        s = s * 1664525u + 1013904223u; x = (float)(s >> 16) * (SW / 65536.0f);
        s = s * 1664525u + 1013904223u; y = (float)(s >> 16) * (SH / 65536.0f);
        s = s * 1664525u + 1013904223u; a = 40 + (int)((s >> 16) % 90u); b = (int)((s >> 8) & 3u);
        draw_rect(x, y, 1.0f, 1.0f, RGBA(200 + b * 18, 210 + b * 12, 255, a));
        if ((i & 15) == 0) draw_rect(x - 1.0f, y, 3.0f, 1.0f, RGBA(180, 200, 255, 28));
    }
}

// Shaded disc: darker limb, soft highlight toward the Sun, atmosphere halo.
// (sx, sy) = unit vector toward the Sun in screen space.
static void draw_disc(int id, Vec2f p, float r, float sx, float sy) {
    const Body *b = &g_bodies[id];
    float rr = r < 2.0f ? 2.0f : r;
    if (id == BODY_SUN) {
        if (rr < 3.0f) rr = 3.0f;
        draw_circle(p.x, p.y, rr * 1.35f, RGBA(255, 190, 90, 40));
        draw_circle(p.x, p.y, rr * 1.12f, RGBA(255, 210, 120, 70));
        draw_circle(p.x, p.y, rr, shade(b->mapColor, 1.0f, 255));
        planettex_draw(id, p.x, p.y, rr, sx, sy, 0.0f, 1.0f);   // granulation + spots, no rim
        return;
    }
    if (b->atmoHeight > 0.0 && r > 4.0f) {
        float ah = (float)(b->atmoHeight / b->radius) * r;
        if (ah < 1.5f) ah = 1.5f;
        draw_circle(p.x, p.y, r + ah, shade(b->skyLow, 1.0f, 46));
        draw_circle(p.x, p.y, r + ah * 0.55f, shade(b->skyLow, 1.0f, 56));
    }
    // Face fully lit in one flat colour, then the body's texture fading out as the disc grows
    // and the soft rim shadow on the side away from the Sun. The map camera never rotates.
    draw_circle(p.x, p.y, rr, shade(b->mapColor, 1.0f, 255));
    planettex_draw(id, p.x, p.y, rr, sx, sy, 0.0f, 1.0f);
}

// Map labels: kept on screen and never drawn over an earlier label (call order
// = priority), so crowded views stay readable.
static struct { float x0, y0, x1, y1; } s_lab[48];
static int s_nlab;

// Body / craft name as the rest of the UI shows names: uppercase, '_' as a space.
// Units stay lowercase SI ("km", "Gm"), like the flight HUD.
static const char *name_up(const char *name) {
    static char up[40];
    int i;
    for (i = 0; i < 39 && name[i]; i++)
        up[i] = name[i] == '_' ? ' ' : name[i] >= 'a' && name[i] <= 'z' ? (char)(name[i] - 32) : name[i];
    up[i] = 0;
    return up;
}

int mv_label(float x, float y, uint32_t col, int flags, const char *s) {
    float w, half, x0;
    int i;
    w = font_width(s, 1.0f, flags);
    half = (flags & FONT_CENTER) ? w * 0.5f : (flags & FONT_RIGHT) ? w : 0.0f;
    if (x + w - half > SW - 2.0f) x = SW - 2.0f - w + half;
    if (x - half < 2.0f) x = 2.0f + half;
    if (y > SH - 10.0f) y = SH - 10.0f;   // whole 8 px line stays on screen
    if (y < 2.0f) y = 2.0f;
    x0 = x - half;
    for (i = 0; i < s_nlab; i++)
        if (x0 < s_lab[i].x1 + 2.0f && x0 + w > s_lab[i].x0 - 2.0f && y < s_lab[i].y1 + 1.0f && y + 8.0f > s_lab[i].y0 - 1.0f)
            return 0;
    if (s_nlab < 48) { s_lab[s_nlab].x0 = x0; s_lab[s_nlab].y0 = y; s_lab[s_nlab].x1 = x0 + w; s_lab[s_nlab].y1 = y + 8.0f; s_nlab++; }
    draw_rect(x0 - 1.0f, y - 1.0f, w + 3.0f, 9.0f, RGBA(5, 8, 14, 130));   // dim backing: readable over lines
    font_draw(x, y, 1.0f, col, flags | FONT_SHADOW, s);
    return 1;
}

// Keeps later labels off the active and selected craft icons (and the selected one's ring).
static void reserve_icon(const World *w, const Camera *cam, int ci, float half) {
    Vec2f p;
    if (!mv_craft_ok(w, ci)) return;
    p = camera_to_screen(cam, w->crafts[ci].pos);
    if (!on_screen(p, half) || s_nlab >= 48) return;
    s_lab[s_nlab].x0 = p.x - half; s_lab[s_nlab].y0 = p.y - half;
    s_lab[s_nlab].x1 = p.x + half; s_lab[s_nlab].y1 = p.y + half;
    s_nlab++;
}

// Which bodies the map shows: focus, its parent and moons, the Sun and planets.
// A moon squeezed onto its parent (< 5 px away) is hidden unless focused.
static int body_shown(int id, int focus, float sc) {
    const Body *b = &g_bodies[id];
    if (id == focus || id == BODY_SUN) return 1;
    if (b->parent == focus) return b->orbitRadius * (double)sc >= 5.0;
    // the focus body's parent: hidden when the focus sits on it (the focus's distance)
    if (id == g_bodies[focus].parent) return g_bodies[focus].orbitRadius * (double)sc >= 5.0;
    return b->parent == BODY_SUN;
}

void mapview_draw_top(const World *w) {
    MapState *m = &g_map;
    Camera cam;
    Vec2f bp[BODY_COUNT];
    char buf[48], buf2[24];
    double t = w->time;
    int i, focus = m->focus;
    const Craft *selc = mv_craft_ok(w, m->sel) ? &w->crafts[m->sel] : NULL;
    Orbit selo;
    int selHas = 0;
    const Encounter *enc = NULL;
    float sc = m->scale;

    s_nlab = 0;
    mv_camera(&cam, w, sc, 200.0f, 120.0f);
    draw_gradient_v(0.0f, 0.0f, SW, SH, RGB(4, 6, 12), RGB(10, 13, 24));
    draw_stars();
    for (i = 0; i < BODY_COUNT; i++) bp[i] = camera_to_screen(&cam, body_pos(i, t));

    // ---- discs
    for (i = 0; i < BODY_COUNT; i++) {
        float r = (float)(g_bodies[i].radius * (double)sc), sx, sy, d;
        Vec2d bw;
        if (!body_shown(i, focus, sc) || !on_screen(bp[i], r + 30.0f)) continue;
        bw = body_pos(i, t);
        sx = (float)(-bw.x); sy = (float)(bw.y);       // toward the Sun, y flipped for the screen
        d = hypotf(sx, sy);
        if (d > 0.0f) { sx /= d; sy /= d; } else { sx = sy = 0.0f; }
        draw_disc(i, bp[i], r, sx, sy);
    }
    // ---- rings: orbits of bodies around their parent, faint SOI circles
    for (i = 1; i < BODY_COUNT; i++) {
        const Body *b = &g_bodies[i];
        float rsoi = (float)(b->soi * (double)sc), rorb = (float)(b->orbitRadius * (double)sc);
        if (!body_shown(i, focus, sc)) continue;
        if (b->parent == focus || i == focus || b->parent == BODY_SUN)
            mv_ring(bp[b->parent].x, bp[b->parent].y, rorb, RGBA(150, 170, 200, 40));
        if (rsoi > 8.0f && rsoi < 2000.0f && rorb > 14.0f)
            mv_ring(bp[i].x, bp[i].y, rsoi, RGBA(110, 150, 200, 55));
    }

    // ---- craft orbits (<= MV_ORB_N segments each, thinned out when small)
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        Orbit o;
        const Vec2f *pts;
        int n, stride, isAct = i == w->active, isSel = i == m->sel;
        uint32_t col;
        float size, R;
        if (!mv_orbit_of(w, i, &o)) continue;
        if (isSel) { selo = o; selHas = 1; }
        {   // an open orbit runs out to the SOI edge, not 4x periapsis
            double soi = g_bodies[o.body].soi, ext = soi < 1e299 ? soi : 2.0e11;
            size = (float)((isfinite(o.ra) ? o.ra : ext) * (double)sc);
        }
        if (size < 2.5f) continue;
        n = mv_orbit_pts(i, c->uid, &o, &pts);
        if (n < 2) continue;
        stride = (int)((float)n / clampf(size * 0.8f, 24.0f, (float)n));
        // 22 debris orbits at full detail would eat the draw budget (HUD dropped): coarse
        if (c->kind == CRAFT_DEBRIS && !isSel && stride < n / 40) stride = n / 40;
        if (stride < 1) stride = 1;
        col = isAct ? RGBA(160, 205, 255, 235)
            : isSel ? RGBA(255, 190, 110, 210)
            : c->kind == CRAFT_DEBRIS ? RGBA(96, 98, 104, 120) : RGBA(150, 154, 162, 170);
        R = (float)g_bodies[o.body].radius;
        mv_poly(pts, n, stride, bp[o.body].x, bp[o.body].y, sc, R * R, col);
    }
    if (selc && selHas) enc = mv_encounter(w, m->sel, &selo);

    // ---- Ap / Pe of the selected craft
    if (selc && selHas) {
        double R = g_bodies[selo.body].radius;
        int k;
        Vec2f cp = camera_to_screen(&cam, selc->pos);   // the selected craft's icon
        for (k = 0; k < 2; k++) {
            Vec2d r;
            Vec2f p;
            float lx, ox, oy, dl;
            int fl = FONT_LEFT;
            if (k == 1 && (!isfinite(selo.ra) || selo.ra > g_bodies[selo.body].soi)) break;
            r = orbit_pos_at_true(&selo, k ? SKY_PI : 0.0);
            p = v2f(bp[selo.body].x + (float)r.x * sc, bp[selo.body].y - (float)r.y * sc);
            if (!on_screen(p, 0.0f)) continue;
            draw_rect(p.x - 1.5f, p.y - 1.5f, 3.0f, 3.0f, k ? RGB(150, 205, 255) : RGB(255, 170, 90));
            mv_fmt_dist(buf2, sizeof buf2, (k ? selo.ra : selo.rp) - R);
            snprintf(buf, sizeof buf, "%s %s", k ? "AP" : "PE", buf2);
            // push the label outward from the body, off the orbit line (the line is
            // perpendicular to this direction at an apsis)
            ox = p.x - bp[selo.body].x; oy = p.y - bp[selo.body].y;
            dl = hypotf(ox, oy);
            if (dl > 0.5f) { ox /= dl; oy /= dl; } else { ox = 1.0f; oy = 0.0f; }
            lx = p.x + ox * 7.0f;
            if (ox < -0.35f) fl = FONT_RIGHT; else if (ox < 0.35f) fl = FONT_CENTER;
            if (fabsf(p.x - cp.x) < 18.0f && fabsf(p.y - cp.y) < 14.0f) {
                lx = cp.x + (fl == FONT_RIGHT ? -11.0f : fl == FONT_LEFT ? 11.0f : 0.0f);   // clear the icon + ring (r 8)
                if (fl == FONT_CENTER) oy = oy < 0.0f ? -1.6f : 1.6f;
            }
            mv_label(lx, p.y - 4.0f + oy * 9.0f, k ? RGB(170, 215, 255) : RGB(255, 190, 130), fl, buf);
        }
    }

    // ---- encounter: entry marker, child at entry time, path inside its SOI
    if (enc) {
        int pb = selo.body, ch = enc->child;
        Vec2f pc = v2f(bp[pb].x + (float)enc->craftRel.x * sc, bp[pb].y - (float)enc->craftRel.y * sc);
        Vec2f cc = v2f(bp[pb].x + (float)enc->childRel.x * sc, bp[pb].y - (float)enc->childRel.y * sc);
        float rs = (float)(g_bodies[ch].soi * (double)sc), rc = (float)(g_bodies[ch].radius * (double)sc);
        float R = (float)g_bodies[ch].radius;
        if (rs > 5.0f) mv_ring(cc.x, cc.y, rs, RGBA(110, 235, 210, 130));
        if (enc->nInner > 1) mv_poly(enc->inner, enc->nInner, 1, cc.x, cc.y, sc, R * R, RGBA(110, 235, 210, 220));
        if (on_screen(cc, rc + 10.0f)) draw_circle(cc.x, cc.y, rc < 2.0f ? 2.0f : rc, shade(g_bodies[ch].mapColor, 0.7f, 150));
        if (on_screen(pc, 6.0f)) {
            draw_circle(pc.x, pc.y, 3.5f, COL_ENC);
            draw_circle(pc.x, pc.y, 1.8f, RGB(10, 40, 40));
        }
        if (on_screen(cc, 40.0f)) mv_label(cc.x, cc.y + (rc < 2.0f ? 2.0f : rc) + 3.0f, COL_ENC, FONT_CENTER, name_up(g_bodies[ch].name));
    }

    // ---- craft icons and flags
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        Vec2f p;
        float dx, dy;
        int isAct = i == w->active, isSel = i == m->sel;
        uint32_t col;
        if (!mv_craft_ok(w, i)) continue;
        p = camera_to_screen(&cam, c->pos);
        if (!on_screen(p, 8.0f)) continue;
        col = isAct ? RGB(235, 245, 255) : isSel ? RGB(255, 205, 130) : RGB(170, 174, 182);
        if (c->kind == CRAFT_DEBRIS) { draw_rect(p.x - 1.0f, p.y - 1.0f, 2.0f, 2.0f, RGB(120, 122, 128)); continue; }
        if (c->kind == CRAFT_ASTRONAUT) { draw_rect(p.x - 1.0f, p.y - 1.0f, 3.0f, 3.0f, col); continue; }
        dx = -sinf((float)c->rot); dy = -cosf((float)c->rot);   // nose direction on screen
        draw_tri(p.x + dx * 5.0f, p.y + dy * 5.0f,
                 p.x - dx * 3.0f - dy * 3.0f, p.y - dy * 3.0f + dx * 3.0f,
                 p.x - dx * 3.0f + dy * 3.0f, p.y - dy * 3.0f - dx * 3.0f, col);
        if (isSel) mv_ring(p.x, p.y, 8.0f, RGBA(255, 205, 130, 200));
    }
    for (i = 0; i < w->nflags; i++) {
        const Flag *f = &w->flags[i];
        Vec2d fw;
        Vec2f p;
        double R;
        if (f->body < 0 || f->body >= BODY_COUNT) continue;
        R = g_bodies[f->body].radius;
        if (R * (double)sc < 6.0) continue;
        fw = v2d_add(body_pos(f->body, t), v2d(cos(f->ang) * R, sin(f->ang) * R));
        p = camera_to_screen(&cam, fw);
        if (on_screen(p, 4.0f)) draw_rect(p.x - 1.0f, p.y - 1.0f, 3.0f, 3.0f, RGB(255, 236, 140));
    }

    // ---- craft names (selected first, then the active craft)
    for (i = 0; i < 2; i++) {
        int ci = i == 0 ? m->sel : w->active;
        Vec2f p;
        float ly;
        if (!mv_craft_ok(w, ci) || (i == 1 && ci == m->sel)) continue;
        p = camera_to_screen(&cam, w->crafts[ci].pos);
        ly = p.y - 17.0f < 2.0f ? p.y + 10.0f : p.y - 17.0f;   // no room above: name goes below
        if (on_screen(p, 0.0f))
            mv_label(p.x, ly, ci == w->active ? RGB(235, 245, 255) : RGB(255, 205, 130), FONT_CENTER,
                  name_up(w->crafts[ci].name));
    }

    // ---- body names (focus first)
    for (i = -1; i < BODY_COUNT; i++) {
        int id = i < 0 ? focus : i;
        float r, ah = 0.0f;
        if (i >= 0 && id == focus) continue;
        r = (float)(g_bodies[id].radius * (double)sc);
        if (!body_shown(id, focus, sc) || !on_screen(bp[id], 4.0f) || (enc && id == enc->child)) continue;
        if (g_bodies[id].atmoHeight > 0.0) ah = r * (float)(g_bodies[id].atmoHeight / g_bodies[id].radius);
        mv_label(bp[id].x, bp[id].y + (r < 2.0f ? 2.0f : r) + ah + 4.0f,
              id == focus ? RGB(215, 224, 238) : RGB(128, 140, 158), FONT_CENTER, name_up(g_bodies[id].name));
    }

    // after the names (they may sit on an icon when zoomed right out), before BURN and NODE
    reserve_icon(w, &cam, m->sel, 8.0f);
    if (w->active != m->sel) reserve_icon(w, &cam, w->active, 5.0f);
    mv_nav_draw_top(w, bp, sc);   // NAVIGATE TO: target ring, burn point, path after the burn
    mv_node_draw_top(w, bp, sc);  // maneuver node: burn point, orbit after it, SOI changes

    // ---- HUD: title, warp, encounter text, scale bar
    font_draw(8.0f, 7.0f, 1.0f, RGB(210, 220, 235), FONT_SHADOW, "MAP");
    font_draw(32.0f, 7.0f, 1.0f, RGB(130, 142, 160), FONT_SHADOW, name_up(g_bodies[focus].name));
    if (w->warpIndex > 0) {
        snprintf(buf, sizeof buf, "WARP x%g", (double)world_warp_levels[w->warpIndex]);
        font_draw(392.0f, 7.0f, 1.0f, UI_ACCENT, FONT_SHADOW | FONT_RIGHT, buf);
    }
    if (enc) {
        char *q;
        mv_fmt_time(buf2, sizeof buf2, enc->tEnter - t);
        snprintf(buf, sizeof buf, "ENCOUNTER %s IN %s", g_bodies[enc->child].name, buf2);
        for (q = buf; *q; q++) if (*q >= 'a' && *q <= 'z') *q = (char)(*q - 32);
        font_draw(200.0f, 20.0f, 1.0f, COL_ENC, FONT_SHADOW | FONT_CENTER, buf);
        if (enc->nInner > 1) {
            mv_fmt_dist(buf2, sizeof buf2, enc->peAlt);
            snprintf(buf, sizeof buf, "PE %s", buf2);
            font_draw(200.0f, 31.0f, 1.0f, enc->peAlt < 0.0 ? UI_BAD : RGB(150, 200, 190),
                      FONT_SHADOW | FONT_CENTER, buf);
        }
    }
    {
        double step = mv_nice_step(70.0 / (double)sc);
        float len = (float)(step * (double)sc);
        if (step > 0.0 && len > 8.0f) {
            mv_fmt_dist(buf2, sizeof buf2, step);
            draw_rect(10.0f, 228.0f, len, 1.0f, RGBA(200, 210, 225, 200));
            draw_rect(10.0f, 225.0f, 1.0f, 4.0f, RGBA(200, 210, 225, 200));
            draw_rect(10.0f + len, 225.0f, 1.0f, 4.0f, RGBA(200, 210, 225, 200));
            font_draw(10.0f + len + 5.0f, 224.0f, 1.0f, RGB(150, 160, 175), FONT_SHADOW, buf2);
        }
    }
}
