// builder_top.c - builder top screen (every readout lives here; the bottom screen
// is for building): blueprint grid backdrop + the craft (middle), stage column
// with delta-v / TWR per stage (left), totals + power / mono / ore panel (right
// top), part card for the part in hand or selected (right bottom), toast, hint.
#include <math.h>
#include <stdio.h>
#include "builder.h"
#include "game.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../platform/timing.h"
#include "../render/craftdraw.h"
#include "worldsave_fmt.h"
#include "../ui/ui.h"

#define STAGE_X 2.0f
#define STAGE_W 94.0f
#define AREA_CX 152.0f        // craft area centre (builder_edit.c TOP_AREA_X/W: 98..206)
#define STATS_X 208.0f        // right panels
#define STATS_W 190.0f
#define TOT_Y 2.0f            // totals panel
#define TOT_H 130.0f
#define CARD_Y 134.0f         // part card panel
#define CARD_H 104.0f
#define ROW 10.0f             // text row pitch (6x8 font)
#define COL2 92.0f            // second column offset inside a panel
#define CHARS 29              // characters per full panel line (174 px)

// Blueprint grid lines (1 m minor, 5 m major) inside a screen rectangle.
static void grid_lines(const Camera *cam, float x0, float y0, float x1, float y1,
                       uint32_t minor, uint32_t major) {
    float s = cam->scale;
    int step = s >= 6.0f ? 1 : 5;
    Vec2d a = camera_to_world(cam, x0, y1), b = camera_to_world(cam, x1, y0);
    int i0 = (int)floor(a.x) - 1, i1 = (int)ceil(b.x) + 1;
    int j0 = (int)floor(a.y) - 1, j1 = (int)ceil(b.y) + 1;
    for (int i = i0; i <= i1; i++) {
        if (i % step) continue;
        float x = camera_to_screen(cam, v2d((double)i, 0.0)).x;
        if (x < x0 || x >= x1) continue;
        draw_rect(floorf(x), y0, 1.0f, y1 - y0, (i % 5) ? minor : major);
    }
    for (int j = j0; j <= j1; j++) {
        if (j % step) continue;
        float y = camera_to_screen(cam, v2d(0.0, (double)j)).y;
        if (y < y0 || y >= y1) continue;
        draw_rect(x0, floorf(y), x1 - x0, 1.0f, (j % 5) ? minor : major);
    }
}

// Selected part outline (accent) on any camera.
static void sel_outline(const Camera *cam) {
    if (g_bld.sel < 0 || g_bld.sel >= g_game.blueprint.nparts) return;
    float cx, cy, w, h;
    part_rect(&g_game.blueprint.parts[g_bld.sel], &cx, &cy, &w, &h);
    Vec2f p = camera_to_screen(cam, v2d((double)(cx - w * 0.5f), (double)(cy + h * 0.5f)));
    draw_rect_outline(p.x - 2.0f, p.y - 2.0f, w * cam->scale + 4.0f, h * cam->scale + 4.0f, 1.0f,
                      UI_ACCENT);
}

void bld_draw_ghost(const Camera *cam) {
    int def = g_bld.picked;
    if (def < 0 || !g_bld.ghostOn) return;
    const PartDef *d = &g_parts[def];
    uint32_t col = g_bld.gValid ? UI_GOOD : UI_BAD;
    for (int m = 0; m < 2; m++) {
        float x = m ? -g_bld.gSx : g_bld.gSx;
        int flip = m ? !g_bld.gFlip : g_bld.gFlip;
        if (m && (!g_bld.sym || !g_bld.gValid || fabsf(g_bld.gSx) < 0.01f)) break;
        if (m && !(d->nodes & NODE_RADIAL)) flip = g_bld.gFlip;
        float gw = d->w, gh = d->h;
        if (d->kind == PK_SHELL && g_bld.gValid) {   // a fairing half: the size it will get (box only)
            const Craft *bp = &g_game.blueprint;
            gw = part_w(&bp->parts[g_bld.gParent]) * 0.5f;
            gh = (g_bld.gSy - (bp->parts[g_bld.gParent].y + part_h(&bp->parts[g_bld.gParent]) * 0.5f)) * 2.0f;
        } else {
            craftdraw_part(cam, def, v2d((double)x, (double)g_bld.gSy), 0.0, flip, g_bld.gValid, 170);
        }
        Vec2f p = camera_to_screen(cam, v2d((double)(x - gw * 0.5f), (double)(g_bld.gSy + gh * 0.5f)));
        float w = gw * cam->scale, h = gh * cam->scale;
        draw_rect(p.x, p.y, w, h, (col & 0x00FFFFFFu) | 0x30000000u);
        draw_rect_outline(p.x - 1.0f, p.y - 1.0f, w + 2.0f, h + 2.0f, 1.0f, col);
    }
}

static void draw_stage_column(void) {
    const Craft *bp = &g_game.blueprint;
    int nst = craft_max_stage(bp) + 1;
    int selStage = g_bld.sel >= 0 ? bp->parts[g_bld.sel].stage : -1;
    const float x0 = STAGE_X, r = STAGE_X + STAGE_W - 7.0f;
    ui_panel(STAGE_X, 2.0f, STAGE_W, 236.0f);
    font_draw(x0 + 6.0f, 7.0f, 1.0f, UI_DIM, FONT_LEFT, "STAGES");
    font_draw(r, 7.0f, 1.0f, UI_DIM, FONT_RIGHT, "m/s");
    if (nst <= 0) {
        font_draw(STAGE_X + STAGE_W * 0.5f, 116.0f, 1.0f, UI_DIM, FONT_CENTER, "NO STAGES");
        return;
    }
    // Up to 8 stages at full height (delta-v over TWR); more squeeze to one line (delta-v).
    const float top = 19.0f, bot = 236.0f;
    const float rowH = nst > 8 ? floorf((bot - top) / (float)nst) : 26.0f;
    const int twoLines = rowH >= 20.0f;
    int fit = (int)((bot - top) / rowH);
    for (int s = 0; s < nst && s < fit; s++) {   // stage 1 (fires first) at the bottom
        float y = bot - (float)(s + 1) * rowH;
        int ids[CRAFT_MAX_PARTS];
        int n = bl_stage_parts(bp, s, ids, CRAFT_MAX_PARTS);
        int on = s == selStage;
        draw_panel(x0 + 3.0f, y, STAGE_W - 6.0f, rowH - 3.0f,
                   on ? RGBA(84, 62, 34, 225) : RGBA(255, 255, 255, 14),
                   on ? UI_ACCENT : RGBA(255, 255, 255, 30));
        float my = y + (rowH - 3.0f) * 0.5f;
        font_drawf(x0 + 7.0f, my, 1.0f, on ? UI_ACCENT : UI_TEXT, FONT_LEFT | FONT_VCENTER, "%d", s + 1);
        int shown = n > 2 ? 1 : n;
        for (int k = 0; k < shown; k++) {
            float ix = x0 + 21.0f + (float)k * 15.0f;
            craftdraw_part_icon(bp->parts[ids[k]].def, ix, y + 2.0f, 13.0f, rowH - 7.0f);
            if (ids[k] == g_bld.sel)
                draw_rect_outline(ix - 1.0f, y + 1.0f, 15.0f, rowH - 5.0f, 1.0f, UI_ACCENT);
        }
        if (n > 2) font_drawf(x0 + 36.0f, my, 1.0f, UI_DIM, FONT_LEFT | FONT_VCENTER, "+%d", n - 1);
        float dv = s < g_bld.nst ? g_bld.dv[s] : 0.0f, twr = s < g_bld.nst ? g_bld.twr[s] : 0.0f;
        if (dv <= 0.5f) {   // no engine burns in this stage (decoupler, chutes, legs)
            font_draw(r, my, 1.0f, UI_DIM, FONT_RIGHT | FONT_VCENTER, "-");
            continue;
        }
        uint32_t tc = (s == 0 && twr < 1.0f) ? UI_BAD : UI_DIM;
        if (twoLines) {
            font_drawf(r, my - 5.0f, 1.0f, UI_TEXT, FONT_RIGHT | FONT_VCENTER, "%.0f", (double)dv);
            font_drawf(r, my + 5.0f, 1.0f, tc, FONT_RIGHT | FONT_VCENTER, "T %.2f", (double)twr);
        } else {
            font_drawf(r, my, 1.0f, tc == UI_BAD ? UI_BAD : UI_TEXT, FONT_RIGHT | FONT_VCENTER,
                       "%.0f", (double)dv);
        }
    }
}

// "1.23 t" from 1000 kg up, "450 kg" below.
static void fmt_mass(char *out, int len, float kg) {
    if (kg >= 1000.0f) snprintf(out, (size_t)len, "%.2f t", (double)(kg / 1000.0f));
    else snprintf(out, (size_t)len, "%.0f kg", (double)kg);
}

// A label (dim) + value (right-aligned) pair; col 0 = left half, 1 = right half, 2 = full row.
static void pair(float x, float y, int col, const char *label, uint32_t vc, const char *val) {
    float lx = col == 1 ? x + COL2 : x;
    float rx = col == 0 ? x + COL2 - 8.0f : x + (float)(CHARS * FONT_SMALL_W);
    font_draw(lx, y, 1.0f, UI_DIM, FONT_LEFT, label);
    font_draw(rx, y, 1.0f, vc, FONT_RIGHT, val);
}

static void rule(float x, float y) {
    draw_rect(x, y, (float)(CHARS * FONT_SMALL_W), 1.0f, RGBA(255, 255, 255, 40));
}

static void draw_totals(void) {
    const Craft *bp = &g_game.blueprint;
    const BlRes *rs = &g_bld.res;
    float x = STATS_X + 6.0f, y = TOT_Y + 5.0f;
    char nm[20], v[24];
    ui_panel(STATS_X, TOT_Y, STATS_W, TOT_H);
    wsfmt_display_name(nm, (int)sizeof nm, g_game.bpName, "NEW DESIGN");
    font_draw(x, y, 1.0f, UI_ACCENT, FONT_LEFT, nm);
    font_draw(x + (float)(CHARS * FONT_SMALL_W), y, 1.0f, g_bld.sym ? UI_ACCENT : UI_DIM, FONT_RIGHT,
              g_bld.sym ? "SYM ON" : "SYM OFF");
    y += 11.0f;
    rule(x, y);
    y += 4.0f;
    fmt_mass(v, sizeof v, g_bld.mass);
    pair(x, y, 0, "MASS", UI_TEXT, v);
    snprintf(v, sizeof v, "%.1f m", (double)g_bld.height);
    pair(x, y, 1, "HEIGHT", UI_TEXT, v);
    y += ROW;
    snprintf(v, sizeof v, "%d/%d", bp->nparts, CRAFT_MAX_PARTS);
    pair(x, y, 0, "PARTS", bp->nparts >= CRAFT_MAX_PARTS ? UI_BAD : UI_TEXT, v);
    snprintf(v, sizeof v, "%d", craft_seats(bp));
    pair(x, y, 1, "CREW", UI_TEXT, v);
    y += ROW;
    snprintf(v, sizeof v, "%.0f m/s", (double)g_bld.dvTotal);
    pair(x, y, 2, "DELTA-V IN VACUUM", g_bld.nst ? UI_TEXT : UI_DIM, g_bld.nst ? v : "NO ENGINES");
    y += ROW;
    if (g_bld.nst > 0) {
        snprintf(v, sizeof v, "%.0f m/s", (double)g_bld.dvSl[0]);
        pair(x, y, 2, "STAGE 1 SEA LEVEL", UI_TEXT, v);
        y += ROW;
        snprintf(v, sizeof v, "%.2f", (double)g_bld.twr[0]);
        pair(x, y, 2, "LIFT-OFF TWR", g_bld.twr[0] < 1.0f ? UI_BAD : UI_TEXT, v);
    }
    y = TOT_Y + 71.0f;   // resources always start here (stable layout)
    rule(x, y);
    y += 4.0f;
    snprintf(v, sizeof v, "%.0f EC", (double)rs->ecMax);
    pair(x, y, 0, "POWER", rs->ecMax > 0.0f ? UI_TEXT : UI_DIM, v);
    snprintf(v, sizeof v, "-%.2f/s", (double)rs->ecUse);
    pair(x, y, 1, "USE", rs->ecUse > 0.0f ? UI_TEXT : UI_DIM, rs->ecUse > 0.0f ? v : "0");
    y += ROW;
    snprintf(v, sizeof v, "+%.2f/s", (double)rs->ecSun);   // panels facing the Sun: side panels give less turned away
    pair(x, y, 0, "SUN MAX", rs->ecSun > 0.0f ? UI_GOOD : UI_DIM, rs->ecSun > 0.0f ? v : "0");
    snprintf(v, sizeof v, "+%.2f/s", (double)rs->ecShade);
    pair(x, y, 1, "SHADE", rs->ecShade > 0.0f ? UI_GOOD : UI_DIM, rs->ecShade > 0.0f ? v : "0");
    y += ROW;
    if (rs->ecCell > 0.0f) {
        snprintf(v, sizeof v, "+%.2f/s", (double)rs->ecCell);
        pair(x, y, 2, "FUEL CELLS WHEN ON", UI_GOOD, v);
        y += ROW;
    }
    if (rs->noPower) {
        font_draw(x, y, 1.0f, UI_BAD, FONT_LEFT, "! PROBE HAS NO POWER SOURCE");
        y += ROW;
    }
    fmt_mass(v, sizeof v, rs->monoMax);
    pair(x, y, 0, "MONO", rs->monoMax > 0.0f ? UI_TEXT : UI_DIM, rs->monoMax > 0.0f ? v : "0");
    fmt_mass(v, sizeof v, rs->oreMax);
    pair(x, y, 1, "ORE", rs->oreMax > 0.0f ? UI_TEXT : UI_DIM, rs->oreMax > 0.0f ? v : "0");
    if (rs->gasMax > 0.0f || rs->ecIon > 0.0f) {   // ion engines: their EC draw and the gas they burn
        y += ROW;
        snprintf(v, sizeof v, "-%.2f/s", (double)rs->ecIon);
        pair(x, y, 0, "ION USE", rs->ecIon > 0.0f ? UI_TEXT : UI_DIM, rs->ecIon > 0.0f ? v : "0");
        fmt_mass(v, sizeof v, rs->gasMax);
        pair(x, y, 1, "GAS", rs->gasMax > 0.0f ? UI_TEXT : UI_DIM, rs->gasMax > 0.0f ? v : "0");
    }
}

// Lays card items out two per row (half) or one per row (full).
typedef struct { float x, y; int col; } Flow;
static void flow_item(Flow *f, int full, const char *label, uint32_t vc, const char *val) {
    if (full && f->col) { f->y += ROW; f->col = 0; }
    pair(f->x, f->y, full ? 2 : f->col, label, vc, val);
    if (full || f->col) { f->y += ROW; f->col = 0; }
    else f->col = 1;
}

static void draw_card(void) {
    const Craft *bp = &g_game.blueprint;
    float x = STATS_X + 6.0f, y = CARD_Y + 5.0f;
    char v[24];
    ui_panel(STATS_X, CARD_Y, STATS_W, CARD_H);
    int selPart = g_bld.sel >= 0 && g_bld.sel < bp->nparts ? g_bld.sel : -1;
    int def = selPart >= 0 ? bp->parts[selPart].def : g_bld.picked >= 0 ? g_bld.picked : g_bld.hover;
    if (def < 0 || def >= P_COUNT) {
        int ids[P_COUNT];
        font_drawf(x, y, 1.0f, UI_TEXT, FONT_LEFT, "%s - %d PARTS", part_cat_name((PartCat)g_bld.cat),
                   bl_cat_parts(g_bld.cat, ids, P_COUNT));
        rule(x, y + 11.0f);
        font_draw(x, y + 16.0f, 1.0f, UI_DIM, FONT_LEFT, "TAP A PART IN THE GRID TO");
        font_draw(x, y + 26.0f, 1.0f, UI_DIM, FONT_LEFT, "PICK IT UP, OR A PART ON");
        font_draw(x, y + 36.0f, 1.0f, UI_DIM, FONT_LEFT, "YOUR ROCKET TO EDIT IT.");
        font_draw(x, y + 52.0f, 1.0f, UI_DIM, FONT_LEFT, "ITS NUMBERS SHOW HERE.");
        if (bp->nparts) font_draw(x, y + 68.0f, 1.0f, UI_DIM, FONT_LEFT, "DRAG THE VIEW TO PAN.");
        return;
    }
    const PartDef *d = &g_parts[def];
    // A placed part shows its own size and load (resized tank, fill slider, fairing half).
    const Part *sp = selPart >= 0 ? &bp->parts[selPart] : NULL;
    float kc = sp && part_capacity(def) > 0.0f ? part_cap(sp) / part_capacity(def) * part_fill_frac(sp) : 1.0f;
    font_draw(x, y, 1.0f, UI_ACCENT, FONT_LEFT, d->name);
    font_draw(x + (float)(CHARS * FONT_SMALL_W), y, 1.0f, UI_DIM, FONT_RIGHT,
              selPart >= 0 ? "ON ROCKET" : g_bld.picked >= 0 ? "IN HAND" : "");
    y += ROW + 1.0f;
    const char *txt = d->desc;
    for (int ln = 0; ln < 2 && *txt; ln++) {   // description, wrapped to 2 lines
        const char *rest;
        char line[CHARS + 1];
        int n = bl_wrap(txt, CHARS, &rest);
        snprintf(line, sizeof line, "%.*s", n, txt);
        font_draw(x, y, 1.0f, UI_DIM, FONT_LEFT, line);
        y += ROW;
        txt = rest;
    }
    y += 1.0f;
    rule(x, y);
    y += 4.0f;
    Flow f = { x, y, 0 };
    fmt_mass(v, sizeof v, sp ? part_mass(sp) : d->dryMass + d->fuelMax + d->gasMax);
    flow_item(&f, 0, "MASS", UI_TEXT, v);
    if (d->fuelMax > 0.0f) {
        fmt_mass(v, sizeof v, sp ? part_dry(sp) : d->dryMass);
        flow_item(&f, 0, "EMPTY", UI_TEXT, v);
    }
    snprintf(v, sizeof v, "%.1fx%.1f m", (double)(sp ? part_w(sp) * (d->kind == PK_SHELL ? 2.0f : 1.0f) : d->w),
             (double)(sp ? part_h(sp) : d->h));
    flow_item(&f, 0, "SIZE", UI_TEXT, v);
    if (sp && part_fillable(def)) {
        snprintf(v, sizeof v, "%.0f%%", (double)(part_fill_frac(sp) * 100.0f));
        flow_item(&f, 0, "FILL", UI_ACCENT, v);
    }
    if (selPart >= 0) {
        int st = bp->parts[selPart].stage;
        snprintf(v, sizeof v, "%d", st + 1);
        flow_item(&f, 0, "STAGE", d->stageable ? UI_ACCENT : UI_DIM, d->stageable && st >= 0 ? v : "NONE");
    }
    if (d->kind == PK_ENGINE || d->kind == PK_SRB) {
        snprintf(v, sizeof v, "%.0f kN", (double)(d->thrust / 1000.0f));
        flow_item(&f, 0, "THRUST", UI_TEXT, v);
    }
    if (d->kind == PK_RCS) {
        snprintf(v, sizeof v, "%.1f kN", (double)(d->rcsThrust / 1000.0f));
        flow_item(&f, 0, "THRUST", UI_TEXT, v);
    }
    if (d->fuelMax > 0.0f) {
        fmt_mass(v, sizeof v, d->fuelMax * kc);
        flow_item(&f, 0, d->kind == PK_SRB ? "SOLID" : "FUEL", UI_TEXT, v);
    }
    if (d->monoMax > 0.0f) {
        fmt_mass(v, sizeof v, d->monoMax * kc);
        flow_item(&f, 0, "MONO", UI_TEXT, v);
    }
    if (d->oreMax > 0.0f) {
        fmt_mass(v, sizeof v, d->oreMax);
        flow_item(&f, 0, "ORE", UI_TEXT, v);
    }
    if (d->gasMax > 0.0f) {
        fmt_mass(v, sizeof v, d->gasMax);
        flow_item(&f, 0, "GAS", UI_TEXT, v);
    }
    if (d->ion) {
        snprintf(v, sizeof v, "-%.1f/s", (double)-d->ecRate);
        flow_item(&f, 0, "ION USE", UI_TEXT, v);
    }
    if (d->ecMax > 0.0f) {
        snprintf(v, sizeof v, "%.0f EC", (double)d->ecMax);
        flow_item(&f, 0, "STORES", UI_TEXT, v);
    }
    if (d->area > 0.0f && (d->kind == PK_CHUTE || d->kind == PK_FIN || d->kind == PK_WING)) {
        snprintf(v, sizeof v, "%.1f m2", (double)d->area);
        flow_item(&f, 0, d->kind == PK_CHUTE ? "CHUTE" : d->kind == PK_FIN ? "FIN"
                         : d->gimbal > 0.0f ? "FLAP" : "WING", UI_TEXT, v);
    }
    if (d->jetMach > 0.0f) {
        snprintf(v, sizeof v, "MACH %.0f", (double)d->jetMach);
        flow_item(&f, 1, "NEEDS AIR, UP TO", UI_TEXT, v);
    }
    if (d->ispVac > 0.0f) {
        snprintf(v, sizeof v, "%.0f / %.0f s", (double)d->ispVac, (double)d->ispSl);
        flow_item(&f, 1, "ISP VAC / SEA", UI_TEXT, v);
    }
    if (d->ecRate > 0.0f) {
        snprintf(v, sizeof v, "+%.2f EC/s", (double)d->ecRate);
        flow_item(&f, 1, d->kind == PK_SOLAR ? "MAKES IN SUN" : d->kind == PK_FUELCELL ? "MAKES WHEN ON"
                                                                                       : "MAKES ALWAYS",
                  UI_GOOD, v);
    } else if (d->ecRate < 0.0f) {
        snprintf(v, sizeof v, "%.2f EC/s", (double)-d->ecRate);
        flow_item(&f, 1, d->kind == PK_POD || d->kind == PK_PROBE ? "WHEEL USES" : "USES WHEN ON",
                  UI_TEXT, v);
    }
    snprintf(v, sizeof v, "%.0f K", (double)d->maxTemp);
    flow_item(&f, 1, "MAX TEMP", UI_TEXT, v);
}

void bld_draw_top(void) {
    const Craft *bp = &g_game.blueprint;
    const Camera *cam = &g_bld.topCam;
    draw_gradient_v(0.0f, 0.0f, 400.0f, 240.0f, RGB(24, 34, 46), RGB(9, 12, 17));
    grid_lines(cam, 0.0f, 0.0f, 400.0f, 240.0f, RGBA(140, 180, 220, 20), RGBA(140, 180, 220, 46));
    // hangar floor under the craft
    float x0, y0, x1, y1;
    if (bp->nparts) craft_bounds(bp, &x0, &y0, &x1, &y1);
    else y0 = -1.5f;
    float fy = camera_to_screen(cam, v2d(0.0, (double)y0)).y;
    if (fy < 240.0f) {
        draw_gradient_v(0.0f, fy, 400.0f, 240.0f - fy, RGB(46, 50, 56), RGB(18, 20, 24));
        draw_rect(0.0f, fy, 400.0f, 1.0f, RGB(92, 98, 106));
    }
    if (bp->nparts) {
        int selStage = g_bld.sel >= 0 ? bp->parts[g_bld.sel].stage : -1;
        craftdraw_set_highlight(g_bld.sel, selStage);
        craftdraw_craft(cam, bp, 0.0, CD_LOCAL | (g_bld.sel >= 0 ? CD_STAGEHUE : 0));
        craftdraw_set_highlight(-1, -1);
        sel_outline(cam);
    } else {
        font_draw(AREA_CX, 90.0f, 1.0f, UI_TEXT, FONT_CENTER | FONT_SHADOW, "START WITH A");
        font_draw(AREA_CX, 100.0f, 1.0f, UI_TEXT, FONT_CENTER | FONT_SHADOW, "COMMAND POD");
        font_draw(AREA_CX, 116.0f, 1.0f, UI_DIM, FONT_CENTER | FONT_SHADOW, "PICK A POD BELOW");
    }
    bld_draw_ghost(cam);
    draw_stage_column();
    draw_totals();
    draw_card();
    font_draw(AREA_CX, 220.0f, 1.0f, RGBA(200, 205, 212, 150), FONT_CENTER | FONT_SHADOW, "L/R ZOOM PAD PAN");
    font_draw(AREA_CX, 230.0f, 1.0f, RGBA(200, 205, 212, 150), FONT_CENTER | FONT_SHADOW, "X LAUNCH");
    if (g_bld.msgT > 0.0f && g_bld.msg[0]) {   // over the key hint, under the card rows
        float w = font_width(g_bld.msg, 1.0f, 0) + 12.0f;
        float cx = (w <= 106.0f) ? AREA_CX : 200.0f;   // short: inside the craft area
        draw_panel(cx - w * 0.5f, 219.0f, w, 18.0f, RGBA(20, 22, 26, 240),
                   g_bld.msgBad ? UI_BAD : UI_GOOD);
        font_draw(cx, 228.0f, 1.0f, g_bld.msgBad ? UI_BAD : UI_TEXT,
                  FONT_CENTER | FONT_VCENTER, g_bld.msg);
    }
    if (g_game.settings.showFps) timing_draw_overlay(100.0f, 20.0f);
}
