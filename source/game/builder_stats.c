// builder_stats.c - builder top screen, right side: the stats panel (rows that do not apply are
// hidden, panel height follows the row count so nothing overlaps) and the part card below it.
#include <stdio.h>
#include <string.h>
#include "builder.h"
#include "game.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../sim/design_info.h"
#include "../sim/heat_design.h"
#include "../sim/part_class.h"
#include "../ui/ui.h"
#include "worldsave_fmt.h"

#define STATS_X 232.0f        // right panels
#define STATS_W 166.0f
#define PANEL_TOP 2.0f
#define ROW 9.0f              // text row pitch (6x8 font)
#define CHARS 26              // characters per panel line (156 px)
#define MAX_ROWS 24

typedef struct { char l[24]; char v[24]; uint32_t c; } Row;

// "1.23 t" from 1000 kg up, "450 kg" below.
static void fmt_mass(char *out, int len, float kg) {
    if (kg >= 1000.0f) snprintf(out, (size_t)len, "%.2f t", (double)(kg / 1000.0f));
    else snprintf(out, (size_t)len, "%.0f kg", (double)kg);
}

// Same text as snprintf(dst, size, "%s", src): cut to size - 1 characters, always ends in NUL.
static void copy_text(char *dst, size_t size, const char *src) {
    size_t len = strlen(src);
    if (len > size - 1) len = size - 1;
    memcpy(dst, src, len);
    dst[len] = '\0';
}

static void add_row(Row *rows, int *n, const char *label, uint32_t c, const char *val) {
    if (*n >= MAX_ROWS) return;
    copy_text(rows[*n].l, sizeof rows[*n].l, label);
    copy_text(rows[*n].v, sizeof rows[*n].v, val);
    rows[*n].c = c;
    (*n)++;
}

// Draws label (dim, left) + value (right) rows from y.
static void draw_rows(const Row *rows, int n, float x, float y, float maxY) {
    for (int i = 0; i < n && y + 8.0f <= maxY; i++, y += ROW) {
        font_draw(x, y, 1.0f, UI_DIM, FONT_LEFT, rows[i].l);
        font_draw(x + (float)(CHARS * FONT_SMALL_W), y, 1.0f, rows[i].c, FONT_RIGHT, rows[i].v);
    }
}

static void rule(float x, float y) {
    draw_rect(x, y, (float)(CHARS * FONT_SMALL_W), 1.0f, RGBA(255, 255, 255, 40));
}

static int has_engine(const Craft *bp) {   // a stage can be all legs or decouplers
    for (int i = 0; i < bp->nparts; i++)
        if (g_parts[bp->parts[i].def].thrust > 0.0f) return 1;
    return 0;
}

// Fills the stats rows for the current design and returns the count.
static int stats_rows(Row *rows) {
    const Craft *bp = &g_game.blueprint;
    const BlRes *rs = &g_bld.res;
    int n = 0;
    char v[24];
    fmt_mass(v, sizeof v, g_bld.mass);
    add_row(rows, &n, "MASS", UI_TEXT, v);
    snprintf(v, sizeof v, "%.1f m", (double)g_bld.height);
    add_row(rows, &n, "HEIGHT", UI_TEXT, v);
    snprintf(v, sizeof v, "%d/%d", bp->nparts, CRAFT_MAX_PARTS);
    add_row(rows, &n, "PARTS", bp->nparts >= CRAFT_MAX_PARTS ? UI_BAD : UI_TEXT, v);
    if (craft_seats(bp) > 0) {
        snprintf(v, sizeof v, "%d", craft_seats(bp));
        add_row(rows, &n, "CREW", UI_TEXT, v);
    }
    snprintf(v, sizeof v, "%.0f m/s", (double)g_bld.dvTotal);
    const int eng = g_bld.nst > 0 && has_engine(bp);
    if (eng && design_only_jets(bp)) add_row(rows, &n, "DELTA-V", UI_TEXT, "AIR-BREATHING");
    else add_row(rows, &n, "DELTA-V VACUUM", eng ? UI_TEXT : UI_DIM, eng ? v : "NO ENGINES");
    if (eng) {
        snprintf(v, sizeof v, "%.2f", (double)g_bld.twr[0]);
        add_row(rows, &n, "LIFT-OFF TWR", g_bld.twr[0] < 1.0f ? UI_BAD : UI_TEXT, v);
    }
    if (g_bld.legGap > 0.02f) add_row(rows, &n, "LEGS", UI_BAD, "TOO SHORT FOR ENGINE");
    if (rs->ecMax > 0.0f) {
        snprintf(v, sizeof v, "%.0f EC", (double)rs->ecMax);
        add_row(rows, &n, "POWER STORED", UI_TEXT, v);
    }
    const float sun = rs->ecSun - rs->ecShade;   // ecSun also counts the isotope cores
    if (sun > 0.001f) {
        snprintf(v, sizeof v, "+%.2f/s", (double)sun);
        add_row(rows, &n, "SOLAR POWER", UI_GOOD, v);
    }
    if (rs->ecShade > 0.0f) {
        snprintf(v, sizeof v, "+%.2f/s", (double)rs->ecShade);
        add_row(rows, &n, "ISOTOPE POWER", UI_GOOD, v);
    }
    if (rs->ecCell > 0.0f) {
        snprintf(v, sizeof v, "+%.2f/s", (double)rs->ecCell);
        add_row(rows, &n, "FUEL CELL POWER", UI_GOOD, v);
    }
    if (rs->ecUse > 0.0f) {
        snprintf(v, sizeof v, "-%.2f/s", (double)rs->ecUse);
        add_row(rows, &n, "ELECTRICITY USE", UI_TEXT, v);
    }
    if (rs->ecIon > 0.0f) {
        snprintf(v, sizeof v, "-%.2f/s", (double)rs->ecIon);
        add_row(rows, &n, "ION ENGINE USE", UI_TEXT, v);
    }
    if (rs->noPower) add_row(rows, &n, "! NO POWER SOURCE", UI_BAD, "");
    if (rs->monoMax > 0.0f) {
        fmt_mass(v, sizeof v, rs->monoMax);
        add_row(rows, &n, "MONOPROPELLANT", UI_TEXT, v);
    }
    if (rs->oreMax > 0.0f) {
        fmt_mass(v, sizeof v, rs->oreMax);   // ore holds always start empty
        add_row(rows, &n, "ORE CAPACITY", UI_TEXT, v);
    }
    if (rs->gasMax > 0.0f) {
        fmt_mass(v, sizeof v, rs->gasMax);
        add_row(rows, &n, "ION GAS", UI_TEXT, v);
    }
    {   // drills, refinery and fuel cells make heat; radiators carry it away (sim/heat_design.h)
        HeatDesign hd;
        heat_design_check(bp, &hd);
        if (hd.nEquip > 0) {
            heat_design_text(&hd, 0, v, sizeof v);
            add_row(rows, &n, "HEAT LOAD", UI_TEXT, v);
            heat_design_text(&hd, 1, v, sizeof v);
            add_row(rows, &n, "COOLING", hd.nRad ? UI_TEXT : UI_DIM, v);
            heat_design_text(&hd, 2, v, sizeof v);
            add_row(rows, &n, heat_design_short(&hd) ? "! TOO HOT" : "HEAT", heat_design_short(&hd) ? UI_BAD : UI_GOOD, v);
        }
    }
    return n;
}

// Totals panel; returns its bottom edge.
static float draw_totals(void) {
    Row rows[MAX_ROWS];
    char nm[20];
    int n = stats_rows(rows);
    float h = 5.0f + 10.0f + 5.0f + (float)n * ROW + 3.0f;
    float x = STATS_X + 6.0f, y = PANEL_TOP + 5.0f;
    ui_panel(STATS_X, PANEL_TOP, STATS_W, h);
    wsfmt_display_name(nm, (int)sizeof nm, g_game.bpName, "NEW DESIGN");
    font_draw(x, y, 1.0f, UI_ACCENT, FONT_LEFT, nm);
    y += 10.0f;
    rule(x, y);
    draw_rows(rows, n, x, y + 5.0f, PANEL_TOP + h);
    return PANEL_TOP + h;
}

// Lays card items out two per row (half) or one per row (full).
typedef struct { float x, y, maxY; int col; } Flow;
static void flow_item(Flow *f, int full, const char *label, uint32_t vc, const char *val) {
    if (!full && (int)(strlen(label) + strlen(val)) + 1 > 12) full = 1;   // a half column is 12 chars
    if (full && f->col) { f->y += ROW; f->col = 0; }
    if (f->y + 8.0f > f->maxY) return;   // out of room: drop the item rather than overlap
    float lx = f->x + (f->col ? 84.0f : 0.0f);
    float rx = f->x + (full || f->col ? (float)(CHARS * FONT_SMALL_W) : 72.0f);
    font_draw(lx, f->y, 1.0f, UI_DIM, FONT_LEFT, label);
    font_draw(rx, f->y, 1.0f, vc, FONT_RIGHT, val);
    if (full || f->col) { f->y += ROW; f->col = 0; }
    else f->col = 1;
}

static void card_help(float x, float y, float top, float h) {
    int ids[P_COUNT];
    static const char *const help[] = { "PRESS A PART IN THE LIST", "AND DRAG IT OUT TO PLACE",
                                        "IT. A TAP ONLY SHOWS INFO.", "DRAG A ROCKET PART BACK",
                                        "ONTO THE LIST TO DELETE.", "DRAG EMPTY SPACE TO PAN." };
    font_drawf(x, y, 1.0f, UI_TEXT, FONT_LEFT, "%s - %d PARTS", part_cat_name((PartCat)g_bld.cat),
               bl_cat_parts(g_bld.cat, ids, P_COUNT));
    rule(x, y + 10.0f);
    for (int i = 0; i < 6; i++) {
        float yy = y + 15.0f + (float)i * ROW + (i >= 3 ? 4.0f : 0.0f);
        if (yy + 8.0f <= top + h) font_draw(x, yy, 1.0f, UI_DIM, FONT_LEFT, help[i]);
    }
}

static void draw_card(float top) {
    const Craft *bp = &g_game.blueprint;
    float x = STATS_X + 6.0f, y = top + 5.0f;
    float h = 238.0f - top;
    char v[28];
    ui_panel(STATS_X, top, STATS_W, h);
    int selPart = g_bld.sel >= 0 && g_bld.sel < bp->nparts ? g_bld.sel : -1;
    int def = selPart >= 0 ? bp->parts[selPart].def : g_bld.picked >= 0 ? g_bld.picked : g_bld.hover;
    if (def < 0 || def >= P_COUNT) {
        card_help(x, y, top, h);
        return;
    }
    const PartDef *d = &g_parts[def];
    // A placed part shows its own size and load (resized tank, fill slider, fairing half).
    const Part *sp = selPart >= 0 ? &bp->parts[selPart] : NULL;
    float kc = sp && part_capacity(def) > 0.0f ? part_cap(sp) / part_capacity(def) * part_fill_frac(sp) : 1.0f;
    font_draw(x, y, 1.0f, UI_ACCENT, FONT_LEFT, part_type_name(def));   // the type: FUEL TANK, ENGINE...
    font_draw(x + (float)(CHARS * FONT_SMALL_W), y, 1.0f, UI_DIM, FONT_RIGHT,
              selPart >= 0 ? "ON ROCKET" : g_bld.picked >= 0 ? "IN HAND" : "");
    y += ROW;
    part_size_label(def, sp, v, (int)sizeof v);   // size class from the joint widths (part_class.c)
    font_draw(x, y, 1.0f, UI_TEXT, FONT_LEFT, v);
    y += ROW;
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
    rule(x, y);
    y += 3.0f;
    Flow f = { x, y, top + h - 3.0f, 0 };
    fmt_mass(v, sizeof v, sp ? part_mass(sp) : d->dryMass + d->fuelMax + d->gasMax);
    flow_item(&f, 0, "MASS", UI_TEXT, v);
    if (d->fuelMax > 0.0f) {
        fmt_mass(v, sizeof v, d->fuelMax * kc);
        flow_item(&f, 0, d->kind == PK_SRB ? "SOLID" : "FUEL", UI_TEXT, v);
    }
    snprintf(v, sizeof v, "%.0f K", (double)d->maxTemp);
    flow_item(&f, 1, "MAX TEMP", UI_TEXT, v);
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
        flow_item(&f, 1, d->ispVac >= 1000.0f ? "ISP VAC/SEA" : "ISP VAC / SEA", UI_TEXT, v);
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
}

void bld_draw_stats(void) {
    float bottom = draw_totals();
    draw_card(bottom + 2.0f);
}
