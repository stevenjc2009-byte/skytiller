// mapview_draw.c - the map picture (bottom screen): orbits, encounters, crafts, names. Planets
// are in mapview_body.c, the buttons and lists over it in mapview_panel.c / mapview_list.c.
#include <math.h>
#include <stdio.h>
#include "mapview_int.h"
#include "mapview_label.h"
#include "nethud_map.h"
#include "netteam.h"
#include "../gfx/draw.h"
#include "../render/craftdraw.h"
#include "../render/planetdraw.h"
#include "../render/planettex.h"
#include "../sim/bodies.h"
#include "../ui/ui.h"

#define REAL_PX 14.0          // a craft this big on screen is drawn itself, not as an icon
#define GHOST_MAX 420.0f      // largest see-through disc of a body where it will be (px)
#define LAB_MAX 128           // labels + boxes labels keep out of

int mv_on_screen(Vec2f p, float m) { return p.x > -m && p.x < MV_W + m && p.y > -m && p.y < MV_H + m; }

// ---------- labels ----------

// Kept on screen and never drawn over an earlier label (call order = priority), so crowded
// views stay readable.
static MvBox s_lab[LAB_MAX], s_ico[WORLD_MAX_CRAFTS];
static int s_nlab, s_nico;

void mv_label_reset(void) { s_nlab = s_nico = 0; }

void mv_label_block(float x0, float y0, float x1, float y1) {
    MvBox b = { x0, y0, x1, y1 };
    if (s_nlab < LAB_MAX) s_lab[s_nlab++] = b;
}

// As the rest of the UI shows names. Units stay lowercase SI ("km", "Gm"), like the HUD.
const char *mv_upper(const char *name) {
    static char up[40];
    int i;
    for (i = 0; i < 39 && name[i]; i++)
        up[i] = name[i] == '_' ? ' ' : name[i] >= 'a' && name[i] <= 'z' ? (char)(name[i] - 32) : name[i];
    up[i] = 0;
    return up;
}

int mv_label(float x, float y, uint32_t col, int flags, const char *s) {
    float w, half, x0;
    w = font_width(s, 1.0f, flags);
    half = (flags & FONT_CENTER) ? w * 0.5f : (flags & FONT_RIGHT) ? w : 0.0f;
    if (x + w - half > MV_W - 2.0f) x = MV_W - 2.0f - w + half;
    if (x - half < 2.0f) x = 2.0f + half;
    if (y > MV_LAB_Y) y = MV_LAB_Y;      // whole 8 px line stays above the buttons
    if (y < 2.0f) y = 2.0f;
    x0 = x - half;
    if (!mvl_free(s_lab, s_nlab, x0, y, x0 + w, y + MVL_H)) return 0;
    mv_label_block(x0, y, x0 + w, y + 8.0f);
    draw_rect(x0 - 1.0f, y - 1.0f, w + 3.0f, 9.0f, RGBA(5, 8, 14, 130));   // dim backing: readable over lines
    font_draw(x, y, 1.0f, col, flags | FONT_SHADOW, s);
    return 1;
}

int mv_label_ship(Vec2f p, float up, uint32_t col, const char *s) {
    float w = font_width(s, 1.0f, 0);
    Vec2f q, e;
    if (!mvl_place(s_lab, s_nlab, s_ico, s_nico, p, up, w, MV_W, MV_LAB_Y, &q)) return 0;
    if (mvl_leader(q, w, p, up, &e)) draw_line(p.x, p.y, e.x, e.y, 1.0f, (col & 0x00FFFFFFu) | (150u << 24));
    return mv_label(q.x, q.y, col, 0, s);
}

// Several ship names at once: placed by priority (MVL_PRIO_*, mapview_label.h), so a crowd of debris
// never takes the place of a player's name. r[i].p / up / prio in; names col[i] / s[i].
void mv_label_ships(MvLabelReq *r, int n, const uint32_t *col, const char *const *s) {
    int i;
    for (i = 0; i < n; i++) r[i].w = font_width(s[i], 1.0f, 0);
    mvl_layout(r, n, s_lab, s_nlab, s_ico, s_nico, MV_W, MV_LAB_Y);
    for (i = 0; i < n; i++) {
        Vec2f e;
        if (!r[i].placed) continue;
        if (mvl_leader(r[i].at, r[i].w, r[i].p, r[i].up, &e))
            draw_line(r[i].p.x, r[i].p.y, e.x, e.y, 1.0f, (col[i] & 0x00FFFFFFu) | (150u << 24));
        mv_label(r[i].at.x, r[i].at.y, col[i], 0, s[i]);
    }
}

// Ship names keep off every ship's icon.
static void note_icons(const MvFrame *f) {
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &f->w->crafts[i];
        float h = i == g_map.sel ? 8.0f : 5.0f;
        Vec2f p;
        if (!mv_craft_ok(f->w, i) || c->kind == CRAFT_DEBRIS) continue;
        p = camera_to_screen(&f->cam, c->pos);
        if (mv_on_screen(p, 0.0f)) s_ico[s_nico++] = (MvBox){ p.x - h, p.y - h, p.x + h, p.y + h };
    }
}

// Keeps later labels off a craft icon (and the selected one's ring).
static void reserve_icon(const MvFrame *f, int ci, float half) {
    Vec2f p;
    if (!mv_craft_ok(f->w, ci)) return;
    p = camera_to_screen(&f->cam, f->w->crafts[ci].pos);
    if (mv_on_screen(p, half)) mv_label_block(p.x - half, p.y - half, p.x + half, p.y + half);
}

// ---------- orbits ----------

void mv_apsis(const MvFrame *f, Vec2d centre, const Orbit *o, int ap, uint32_t col, const char *pre) {
    const World *w = f->w;
    Vec2d r;
    Vec2f p, c, cp = v2f(-999.0f, -999.0f);
    float lx, ly, ox, oy, dl;
    char b[48], d[24];
    int fl = FONT_LEFT;
    if (ap && (!isfinite(o->ra) || o->ra > g_bodies[o->body].soi)) return;
    r = orbit_pos_at_true(o, ap ? SKY_PI : 0.0);
    p = camera_to_screen(&f->cam, v2d_add(centre, r));
    if (!mv_on_screen(p, 0.0f)) return;
    if (mv_craft_ok(w, g_map.sel)) cp = camera_to_screen(&f->cam, w->crafts[g_map.sel].pos);
    draw_rect(p.x - 1.5f, p.y - 1.5f, 3.0f, 3.0f, col);
    mv_fmt_dist(d, sizeof d, (ap ? o->ra : o->rp) - g_bodies[o->body].radius);
    snprintf(b, sizeof b, "%s%s %s", pre, ap ? "AP" : "PE", d);
    // push the label outward from the body, off the orbit line (the line is
    // perpendicular to this direction at an apsis)
    c = camera_to_screen(&f->cam, centre);
    ox = p.x - c.x; oy = p.y - c.y;
    dl = hypotf(ox, oy);
    if (dl > 0.5f) { ox /= dl; oy /= dl; } else { ox = 1.0f; oy = 0.0f; }
    lx = p.x + ox * 7.0f;
    if (ox < -0.35f) fl = FONT_RIGHT; else if (ox < 0.35f) fl = FONT_CENTER;
    if (fabsf(p.x - cp.x) < 18.0f && fabsf(p.y - cp.y) < 14.0f) {
        lx = cp.x + (fl == FONT_RIGHT ? -11.0f : fl == FONT_LEFT ? 11.0f : 0.0f);   // clear the icon + ring (r 8)
        if (fl == FONT_CENTER) oy = oy < 0.0f ? -1.6f : 1.6f;
    }
    ly = p.y - 4.0f + oy * 9.0f;
    if (!mv_label(lx, ly, col, fl, b) && !mv_label(lx, ly + 11.0f, col, fl, b)) mv_label(lx, ly - 11.0f, col, fl, b);
}

void mv_cross(Vec2f p, uint32_t col) {
    if (!mv_on_screen(p, 4.0f)) return;
    draw_line(p.x - 3.0f, p.y - 3.0f, p.x + 3.0f, p.y + 3.0f, 1.0f, col);
    draw_line(p.x - 3.0f, p.y + 3.0f, p.x + 3.0f, p.y - 3.0f, 1.0f, col);
}

void mv_ghost(const MvFrame *f, Vec2d centre, int body, uint32_t col) {
    Vec2f c = camera_to_screen(&f->cam, centre);
    float rs = (float)(g_bodies[body].soi * (double)f->sc), rc = (float)(g_bodies[body].radius * (double)f->sc);
    if (rs > 5.0f) mv_ring((double)c.x, (double)c.y, (double)rs, (col & 0x00ffffffu) | (130u << 24));
    if (rc < 2.0f) rc = 2.0f;
    if (rc < GHOST_MAX && mv_on_screen(c, rc + 10.0f)) {
        draw_circle(c.x, c.y, rc, mv_shade(g_bodies[body].mapColor, 0.7f, 150));
        planettex_over(body, c.x, c.y, rc, 0.0f, 0.55f);
    } else if (rc >= GHOST_MAX) mv_ring((double)c.x, (double)c.y, (double)rc, col);
    if (mv_on_screen(c, 40.0f)) mv_label(c.x, c.y + rc + 3.0f, col, FONT_CENTER, mv_upper(g_bodies[body].name));
}

// Path to the ground / out of the SOI of a predicted stay at a body (encounter).
void mv_inner(const MvFrame *f, Vec2d centre, const MvPath *p, int impact, uint32_t col, int dash) {
    double R = g_bodies[p->o.body].radius;
    if (p->n < 2) return;
    mv_conic(f, centre, p, &p->o, 0.0, R, dash, col);
    if (impact) mv_cross(camera_to_screen(&f->cam, v2d_add(centre, p->p[p->n - 1])), UI_BAD);
    else mv_apsis(f, centre, &p->o, 0, col, "");
}

static void draw_encounter(const MvFrame *f, const Orbit *o, const Encounter *e) {
    Vec2d pb = f->body[o->body], cc = v2d_add(pb, e->childRel);
    Vec2f p = camera_to_screen(&f->cam, v2d_add(pb, e->craftRel));
    mv_ghost(f, cc, e->child, COL_ENC);
    if (e->inOk) mv_inner(f, cc, &e->path, e->peAlt < 0.0, COL_ENC, 0);
    if (mv_on_screen(p, 6.0f)) {
        draw_circle(p.x, p.y, 3.5f, COL_ENC);
        draw_circle(p.x, p.y, 1.8f, RGB(10, 40, 40));
    }
}

// Orbits of every craft; the encounters (and Ap / Pe) of the selected and the active one.
static void draw_orbits(const MvFrame *f) {
    const World *w = f->w;
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        Orbit o;
        const MvPath *p;
        int isAct = i == w->active, isSel = i == g_map.sel;
        double slack, size, soi;
        uint32_t col;
        if (!mv_orbit_of(w, i, &o)) continue;
        soi = g_bodies[o.body].soi;   // an open orbit runs out to the SOI edge, not 4x periapsis
        size = (isfinite(o.ra) ? o.ra : soi < 1e299 ? soi : 2.0e11) * (double)f->sc;
        if (size < 2.5 || (p = mv_orbit_path(i, c->uid, &o, &slack)) == NULL) continue;
        col = isAct ? RGBA(160, 205, 255, 235)
            : isSel ? RGBA(255, 190, 110, 210)
            : c->kind == CRAFT_DEBRIS ? RGBA(96, 98, 104, 120) : RGBA(150, 154, 162, 170);
        col = nethud_map_orbit_col(c, col);
        mv_conic(f, f->body[o.body], p, &o, slack, g_bodies[o.body].radius, 0, col);
    }
    for (i = 0; i < 2; i++) {
        int ci = i == 0 ? g_map.sel : w->active;
        Orbit o;
        const Encounter *e;
        if ((i == 1 && ci == g_map.sel) || !mv_craft_ok(w, ci) || !mv_orbit_of(w, ci, &o)) continue;
        mv_apsis(f, f->body[o.body], &o, 0, RGB(255, 190, 130), "");
        mv_apsis(f, f->body[o.body], &o, 1, RGB(170, 215, 255), "");
        e = mv_encounter(w, ci, &o);
        if (e) draw_encounter(f, &o, e);
    }
}

// Orbits of bodies round their parent, faint SOI circles.
static void draw_rings(const MvFrame *f) {
    int i, focus = g_map.focus;
    for (i = 1; i < BODY_COUNT; i++) {
        const Body *b = &g_bodies[i];
        double rsoi = b->soi * (double)f->sc, rorb = b->orbitRadius * (double)f->sc;
        Vec2d c = v2d_sub(f->body[i], f->cam.pos), q;
        if (!mv_body_shown(i, f)) continue;
        q = v2d_sub(f->body[b->parent], f->cam.pos);
        if (b->parent == focus || i == focus || b->parent == BODY_SUN)
            mv_ring((double)MV_CX + q.x * (double)f->sc, (double)MV_CY - q.y * (double)f->sc, rorb, RGBA(150, 170, 200, 40));
        if (rsoi > 8.0 && rsoi < 2000.0 && rorb > 14.0)
            mv_ring((double)MV_CX + c.x * (double)f->sc, (double)MV_CY - c.y * (double)f->sc, rsoi, RGBA(110, 150, 200, 55));
    }
}

// ---------- crafts ----------

static int is_real(const MvFrame *f, const Craft *c) { return 2.0 * (double)c->halfExtent * (double)f->sc >= REAL_PX; }

static void draw_real_crafts(const MvFrame *f) {
    const World *w = f->w;
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (mv_craft_ok(w, i) && is_real(f, &w->crafts[i]) &&
            camera_visible(&f->cam, w->crafts[i].pos, (double)w->crafts[i].halfExtent + 4.0, MV_W, MV_H))
            craftdraw_craft(&f->cam, &w->crafts[i], w->time, CD_FLAMES);
    planetdraw_sea_front();   // water over what stands in it
}

// mine: the active and the selected craft (over the orbit lines); 0: the rest, under the labels.
static void draw_icons(const MvFrame *f, int mine) {
    const World *w = f->w;
    int i;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        Vec2f p;
        float dx, dy;
        int isAct = i == w->active, isSel = i == g_map.sel;
        uint32_t col;
        if (!mv_craft_ok(w, i) || is_real(f, c) || (isAct || isSel) != mine) continue;
        p = camera_to_screen(&f->cam, c->pos);
        if (!mv_on_screen(p, 8.0f)) continue;
        col = isAct ? RGB(235, 245, 255) : isSel ? RGB(255, 205, 130) : RGB(170, 174, 182);
        col = nethud_map_icon_col(c, col);
        if (isSel) mv_ring((double)p.x, (double)p.y, 8.0, RGBA(255, 205, 130, 200));
        if (c->kind == CRAFT_DEBRIS) { draw_rect(p.x - 1.0f, p.y - 1.0f, 2.0f, 2.0f, RGB(120, 122, 128)); continue; }
        if (c->kind == CRAFT_ASTRONAUT) { draw_rect(p.x - 1.0f, p.y - 1.0f, 3.0f, 3.0f, col); continue; }
        dx = -sinf((float)c->rot); dy = -cosf((float)c->rot);   // nose direction on screen
        draw_tri(p.x + dx * 5.0f, p.y + dy * 5.0f,
                 p.x - dx * 3.0f - dy * 3.0f, p.y - dy * 3.0f + dx * 3.0f,
                 p.x - dx * 3.0f + dy * 3.0f, p.y - dy * 3.0f - dx * 3.0f, col);
    }
}

// Craft names (selected first, then the active one), then body names (focus first).
static void draw_names(const MvFrame *f) {
    const World *w = f->w;
    const Encounter *enc = NULL;
    Orbit o;
    int i;
    for (i = 0; i < 2; i++) {
        int ci = i == 0 ? g_map.sel : w->active;
        Vec2f p;
        float up;
        if (!mv_craft_ok(w, ci) || (i == 1 && ci == g_map.sel)) continue;
        p = camera_to_screen(&f->cam, w->crafts[ci].pos);
        up = is_real(f, &w->crafts[ci]) ? w->crafts[ci].halfExtent * f->sc + 14.0f : 17.0f;
        if (!mv_on_screen(p, 0.0f)) continue;
        mv_label_ship(p, up, ci == w->active ? RGB(235, 245, 255) : RGB(255, 205, 130), mv_upper(w->crafts[ci].name));
    }
    if (mv_craft_ok(w, g_map.sel) && mv_orbit_of(w, g_map.sel, &o)) enc = mv_encounter(w, g_map.sel, &o);
    for (i = -1; i < BODY_COUNT; i++) {
        int id = i < 0 ? g_map.focus : i;
        float r, ah = 0.0f;
        if (i >= 0 && id == g_map.focus) continue;
        if (!mv_body_shown(id, f) || !mv_on_screen(f->bp[id], 4.0f) || (enc && id == enc->child && id != g_map.focus)) continue;
        r = (float)(g_bodies[id].radius * (double)f->sc);
        if (g_bodies[id].atmoHeight > 0.0) ah = r * (float)(g_bodies[id].atmoHeight / g_bodies[id].radius);
        mv_label(f->bp[id].x, f->bp[id].y + (r < 2.0f ? 2.0f : r) + ah + 4.0f,
                 id == g_map.focus ? RGB(215, 224, 238) : RGB(128, 140, 158), FONT_CENTER, mv_upper(g_bodies[id].name));
    }
}

static void draw_scale_bar(const MvFrame *f) {
    char b[24];
    double step = mv_nice_step(60.0 / (double)f->sc);
    float len = (float)(step * (double)f->sc);
    if (!(step > 0.0) || len < 8.0f) return;
    mv_fmt_dist(b, sizeof b, step);
    draw_rect(3.0f, 4.0f, len + 11.0f + font_width(b, 1.0f, 0), 12.0f, RGBA(5, 8, 14, 130));
    draw_rect(6.0f, 11.0f, len, 1.0f, RGBA(200, 210, 225, 200));
    draw_rect(6.0f, 8.0f, 1.0f, 4.0f, RGBA(200, 210, 225, 200));
    draw_rect(6.0f + len, 8.0f, 1.0f, 4.0f, RGBA(200, 210, 225, 200));
    font_draw(6.0f + len + 5.0f, 6.0f, 1.0f, RGB(190, 198, 210), FONT_SHADOW, b);
}

void mapview_draw_bottom(const World *w) {
    MvFrame f;
    if (netteam_page()) { netteam_draw(); return; }
    if (mv_dock_open()) { mv_dock_draw_bottom(w); return; }
    mv_frame(&f, w);
    mv_label_reset();
    mv_label_block(0.0f, 0.0f, 120.0f, 16.0f);   // the scale bar
    mv_panel_block(w);
    mv_plan_block(&f);
    mv_list_block();
    draw_keep_ui(true);           // the sky, orbits and icons stop short of the panels and the list
    mv_draw_view_sky(&f);
    mv_draw_bodies(&f);
    draw_rings(&f);
    mv_draw_flags(&f);
    draw_real_crafts(&f);
    mv_gizmo_block(&f);
    draw_icons(&f, 0);
    draw_orbits(&f);
    mv_node_draw(&f);             // maneuver node: orbit after it, SOI changes
    draw_icons(&f, 1);
    note_icons(&f);
    draw_names(&f);
    nethud_map_names(&f);
    // after the names (they may sit on an icon when zoomed right out), before BURN
    reserve_icon(&f, g_map.sel, 8.0f);
    if (w->active != g_map.sel) reserve_icon(&f, w->active, 5.0f);
    mv_nav_draw_map(&f);          // NAVIGATE TO: target ring, burn point, path after the burn
    draw_keep_ui(false);
    draw_scale_bar(&f);
    mv_plan_draw(&f);
    mv_gizmo_draw(&f);
    mv_mark_draw(&f);
    mv_plan_draw_chips(w);
    mv_panel_draw(w);
    mv_popup_draw(&f);
    mv_list_draw(w);
}
