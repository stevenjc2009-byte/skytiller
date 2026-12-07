// builder_logic.c - see builder_logic.h. Pure C (host + 3DS).
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "builder_logic.h"
#include "../core/uiopt.h"
#include "../sim/blueprint.h"
#include "../sim/fairing.h"
#include "../sim/part_class.h"
#include "../sim/resources.h"

// Display order inside a category: size class (side mounts last), then part kind, then total
// mass (so a bigger tank / stronger engine follows a smaller one), then catalogue id. Display only:
// part ids and saved designs never change.
static float sort_mass(int i) {
    const PartDef *d = &g_parts[i];
    return d->dryMass + d->fuelMax + d->monoMax + d->oreMax + d->gasMax;
}
static int sort_before(int a, int b) {
    int ra = part_size_rank(a), rb = part_size_rank(b);
    if (ra != rb) return ra < rb;
    if (g_parts[a].kind != g_parts[b].kind) return g_parts[a].kind < g_parts[b].kind;
    float ma = sort_mass(a), mb = sort_mass(b);
    if (ma != mb) return ma < mb;
    return a < b;
}

static int s_legacy;
void bl_set_legacy(int on) { s_legacy = on != 0; }
int bl_legacy_on(void) { return s_legacy; }
int bl_cat_visible(int c) { return c >= 0 && c < CAT_COUNT && (c != CAT_LEGACY || s_legacy); }

int bl_cat_parts(int cat, int *out, int max) {
    static int order[CAT_COUNT][P_COUNT], count[CAT_COUNT];
    static int built;
    if (!built) {   // g_parts is constant: sort every category once
        built = 1;
        for (int i = 0; i < P_COUNT; i++) {
            if (!part_buildable(i) || (int)g_parts[i].cat >= CAT_COUNT) continue;
            int c = (int)g_parts[i].cat, k = count[c]++;
            while (k > 0 && sort_before(i, order[c][k - 1])) {
                order[c][k] = order[c][k - 1];
                k--;
            }
            order[c][k] = i;
        }
    }
    if (cat < 0 || cat >= CAT_COUNT || !bl_cat_visible(cat)) return 0;   // gate read here: the cache is static
    int n = count[cat] < max ? count[cat] : max;
    for (int k = 0; k < n; k++) out[k] = order[cat][k];
    return n;
}

int bl_grid_gesture(int dx, int dy) {
    int ax = abs(dx), ay = abs(dy);
    if (ax < BL_GESTURE_PX && ay < BL_GESTURE_PX) return BLG_UNDECIDED;
    return ax > ay ? BLG_PULL : BLG_SCROLL;
}

float bl_left_x(void) { return uiopt_mx(0.0f, (float)BL_LEFT_W); }
float bl_view_x(void) { return uiopt_mx((float)BL_VIEW_X, (float)BL_VIEW_W); }

int bl_tab_cols(void) {
    int c, vis = 0;
    for (c = 0; c < CAT_COUNT; c++) vis += bl_cat_visible(c);
    return vis > BL_TAB_ROWS * 5 ? 6 : 5;
}

int bl_tab_w(void) { return BL_LEFT_W / bl_tab_cols(); }

void bl_tab_rect(int c, float *x, float *y, float *w, float *h) {
    int cols = bl_tab_cols(), tw = bl_tab_w();
    *x = bl_left_x() + (float)((c % cols) * tw);
    *y = (float)(BL_TAB_Y + (c / cols) * BL_TAB_H);
    *w = (float)tw;
    *h = (float)BL_TAB_H;
}

int bl_tab_hit(float x, float y) {
    int cols = bl_tab_cols(), tw = bl_tab_w();
    x -= bl_left_x();
    if (x < 0.0f || x >= (float)(cols * tw)) return -1;
    if (y < (float)BL_TAB_Y || y >= (float)(BL_TAB_Y + BL_TAB_ROWS * BL_TAB_H)) return -1;
    int c = (int)((y - (float)BL_TAB_Y) / (float)BL_TAB_H) * cols + (int)(x / (float)tw);
    return bl_cat_visible(c) ? c : -1;
}

void bl_grid_cell(int i, float scroll, float *x, float *y, float *w, float *h) {
    int col = i % BL_GRID_COLS, row = i / BL_GRID_COLS;
    *x = bl_left_x() + (float)(BL_GRID_X + col * BL_CELL_W);
    *y = (float)(BL_GRID_Y + row * BL_CELL_H) - scroll;
    *w = (float)BL_CELL_W;
    *h = (float)BL_CELL_H;
}

int bl_grid_hit(float x, float y, float scroll, int n) {
    x -= bl_left_x();
    if (x < (float)BL_GRID_X || x >= (float)(BL_GRID_X + BL_GRID_W)) return -1;
    if (y < (float)BL_GRID_Y || y >= (float)(BL_GRID_Y + BL_GRID_H)) return -1;
    int col = (int)((x - (float)BL_GRID_X) / (float)BL_CELL_W);
    int row = (int)((y - (float)BL_GRID_Y + scroll) / (float)BL_CELL_H);
    if (col >= BL_GRID_COLS) col = BL_GRID_COLS - 1;
    int i = row * BL_GRID_COLS + col;
    return (i >= 0 && i < n) ? i : -1;
}

float bl_grid_max_scroll(int n) {
    int rows = (n + BL_GRID_COLS - 1) / BL_GRID_COLS;
    float m = (float)(rows * BL_CELL_H - BL_GRID_H);
    return m > 0.0f ? m : 0.0f;
}

float bl_grid_clamp_scroll(float scroll, int n) {
    float m = bl_grid_max_scroll(n);
    if (scroll < 0.0f) return 0.0f;
    return scroll > m ? m : scroll;
}

float bl_grid_snap_scroll(float scroll, int n) {
    float r = floorf(scroll / (float)BL_CELL_H + 0.5f) * (float)BL_CELL_H;
    return bl_grid_clamp_scroll(r, n);
}

int bl_snap_pos(const Craft *bp, int def, int parent, int attach, float off,
                float *x, float *y, int *flip) {
    if (parent < 0 || parent >= bp->nparts || def < 0 || def >= P_COUNT) return 0;
    const Part *P = &bp->parts[parent];
    const PartDef *nd = &g_parts[def];
    *flip = 0;
    if (nd->kind == PK_SHELL) return fairing_shell_slot(bp, parent, attach, x, y, flip);
    switch (attach) {
    case ATT_TOP:
    case ATT_BOTTOM:
        *x = P->x;
        *y = P->y + (attach == ATT_TOP ? 0.5f : -0.5f) * (part_h(P) + blueprint_new_h(def));
        return 1;
    case ATT_SIDE_L:
    case ATT_SIDE_R:
        off = blueprint_leg_off(def, P, off);
        *x = P->x + (attach == ATT_SIDE_R ? 1.0f : -1.0f) * (blueprint_side_hw_for(P, def, off) + blueprint_new_w(def) * 0.5f);
        *y = P->y + off;
        *flip = (nd->nodes & NODE_RADIAL) && attach == ATT_SIDE_L;
        return 1;
    default:
        return 0;
    }
}

void bl_fit(float minx, float miny, float maxx, float maxy, float viewW, float viewH,
            float margin, float minScale, float maxScale, float *cx, float *cy, float *scale) {
    float w = maxx - minx + 2.0f * margin, h = maxy - miny + 2.0f * margin;
    float s = maxScale;
    if (w > 0.0f && viewW / w < s) s = viewW / w;
    if (h > 0.0f && viewH / h < s) s = viewH / h;
    if (s < minScale) s = minScale;
    *scale = s;
    *cx = 0.5f * (minx + maxx);
    *cy = 0.5f * (miny + maxy);
}

// Compare ignoring case, spaces and '_' (so "tank 2x4" == "Tank_2X4").
static int loose_eq(const char *a, const char *b) {
    for (;;) {
        while (*a == ' ' || *a == '_') a++;
        while (*b == ' ' || *b == '_') b++;
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return 0;
        if (!ca) return 1;
        a++;
        b++;
    }
}

int bl_find_part(const char *text) {
    if (!text || !*text) return -1;
    char *end;
    long v = strtol(text, &end, 10);
    if (*end == 0) return (v >= 0 && v < P_COUNT && part_buildable((int)v)) ? (int)v : -1;
    for (int i = 0; i < P_COUNT; i++)
        if (part_buildable(i) && (loose_eq(text, g_parts[i].name) || loose_eq(text, g_parts[i].sprite))) return i;
    return -1;
}

void bl_res_stats(const Craft *bp, BlRes *r) {
    ResBuildStats s;
    memset(r, 0, sizeof *r);
    res_build_stats(bp, &s);   // the sim's numbers, so the builder and flight agree
    r->ecMax = s.ecMax;
    r->ecSun = s.ecSun;
    r->ecShade = s.ecShade;
    r->ecCell = s.ecCell;
    r->ecUse = s.ecUseMax;
    r->monoMax = s.monoMax;
    r->oreMax = s.oreMax;
    r->gasMax = s.gasMax;
    r->ecIon = s.ecIon;
    for (int i = 0; i < bp->nparts; i++) {
        const PartDef *d = &g_parts[bp->parts[i].def];
        if (d->kind == PK_PROBE) r->nProbe++;
        if (d->kind == PK_RCS) r->nRcs++;
        if (d->kind == PK_SOLAR || d->kind == PK_GENERATOR || d->kind == PK_FUELCELL) r->nSource++;
    }
    r->noPower = r->nProbe > 0 && r->nSource == 0;
}

// The space before the word that ends at `end`, or -1 when that word starts the text.
static int space_before(const char *text, int end) {
    int i = end;
    while (i > 0 && text[i - 1] == ' ') i--;
    while (i > 0 && text[i - 1] != ' ') i--;
    return i > 0 ? i - 1 : -1;
}

static float chars_wide(const char *text, int n) {
    (void)text;
    return (float)n;
}

int bl_wrap(const char *text, int maxChars, const char **next) {
    return bl_wrap_fn(text, (float)maxChars, chars_wide, next);
}

int bl_wrap_fn(const char *text, float maxW, BlWidthFn widthFn, const char **next) {
    int len = (int)strlen(text), cut = 0, i;
    if (widthFn(text, len) <= maxW) {
        *next = text + len;
        return len;
    }
    for (i = 1; i < len && widthFn(text, i) <= maxW; i++)
        if (text[i] == ' ') cut = i;
    if (cut == 0) {   // one long word: hard cut at the width
        cut = i - 1 > 0 ? i - 1 : 1;
    }
    const char *rest = text + cut;
    while (*rest == ' ') rest++;
    if (!strchr(rest, ' ')) {   // one word alone below: the word before it goes down too (a number keeps its word)
        int s = space_before(text, cut);
        if (s > 0 && isdigit((unsigned char)text[s + 1])) {
            int s2 = space_before(text, s);
            if (s2 > 0) s = s2;
        }
        if (s > 0 && widthFn(text + s + 1, len - s - 1) <= maxW) {
            cut = s;
            rest = text + cut;
            while (*rest == ' ') rest++;
        }
    }
    *next = rest;
    return cut;
}

void bl_compact_stages(Craft *bp) {
    int map[CRAFT_MAX_PARTS + 2], used[CRAFT_MAX_PARTS + 2], n = 0;
    memset(used, 0, sizeof used);
    for (int i = 0; i < bp->nparts; i++) {
        int s = bp->parts[i].stage;
        if (s >= 0 && s < CRAFT_MAX_PARTS + 2) used[s] = 1;
    }
    for (int s = 0; s < CRAFT_MAX_PARTS + 2; s++) map[s] = used[s] ? n++ : -1;
    for (int i = 0; i < bp->nparts; i++) {
        int s = bp->parts[i].stage;
        if (s >= 0 && s < CRAFT_MAX_PARTS + 2) bp->parts[i].stage = (int8_t)map[s];
    }
}

int bl_stage_parts(const Craft *bp, int s, int *out, int max) {
    int n = 0;
    for (int i = 0; i < bp->nparts && n < max; i++)
        if (bp->parts[i].stage == s) out[n++] = i;
    return n;
}

int bl_in_delete_zone(float x, float y) {
    x -= bl_left_x();
    return x >= 0.0f && x < (float)BL_LEFT_W && y >= 0.0f && y < (float)(BL_GRID_Y + BL_GRID_H);
}

void bl_view_fit(float minx, float miny, float maxx, float maxy, float *cx, float *cy, float *scale) {
    bl_fit(minx, miny, maxx, maxy, (float)BL_VIEW_W, (float)BL_FIT_H, 3.0f, 1.0f, 18.0f, cx, cy, scale);
}

int bl_stage_row_hit(float y, float scroll, int n) {
    if (y < 0.0f || y >= (float)BL_SLIST_H) return -1;
    int r = (int)((y + scroll) / (float)BL_SROW_H);
    return r >= 0 && r < n ? r : -1;
}

int bl_stage_drag_target(float y, float scroll, int n) {
    if (n <= 0) return -1;
    int r = (int)floorf((y + scroll) / (float)BL_SROW_H);
    if (r < 0) r = 0;
    if (r > n - 1) r = n - 1;
    return r;
}

float bl_stage_max_scroll(int n) {
    float m = (float)(n * BL_SROW_H - BL_SLIST_H);
    return m > 0.0f ? m : 0.0f;
}
