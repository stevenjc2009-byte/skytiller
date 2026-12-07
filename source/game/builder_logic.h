// builder_logic.h - pure builder helpers (no 3DS calls, host-tested in
// tests/test_builder.c): part grid layout + hit test + scroll, category lists,
// snapped ghost position, auto-fit zoom, part lookup by name, stage tidy-up.
#ifndef SKY_BUILDER_LOGIC_H
#define SKY_BUILDER_LOGIC_H

#include "../sim/craft.h"

// ---- bottom-screen layout (pixels, 320x240) ----
// Bottom = building only: picker column (2 rows of category tabs, 5 or 6 a row, over the part
// grid, or the stage list in STAGES mode) on the left, the build view on the right
// over the full height (menu + zoom buttons in its top-right corner, STAGES + GO in
// its bottom-right corner), "+" / "-" stage buttons bottom-left in STAGES mode.
// Every readout lives on the top screen.
// Left-handed layout (core/uiopt.h): the column and the view swap sides; the X values below are the
// normal layout, bl_left_x() / bl_view_x() give where they are now.
#define BL_TAB_Y 0
#define BL_TAB_H 22
#define BL_TAB_ROWS 2                 // always two rows: 10 visible tabs = 5 columns of 26 px, 11 (debug menu on) = 6 columns of 22 px
#define BL_LEFT_W 132                 // part picker column (tabs + grid)
#define BL_GRID_X 0
#define BL_GRID_Y (BL_TAB_Y + BL_TAB_ROWS * BL_TAB_H + 2)
#define BL_GRID_W BL_LEFT_W
#define BL_GRID_H (BL_BAR_Y - 2 - BL_GRID_Y)   // down to the button row (4 rows)
#define BL_GRID_COLS 3
#define BL_CELL_W (BL_GRID_W / BL_GRID_COLS)
#define BL_CELL_H 41
#define BL_VIEW_X 134                 // build view: full height on the right
#define BL_VIEW_Y 0
#define BL_VIEW_W 186
#define BL_VIEW_H 240
#define BL_FIT_H 212                  // camera fit height: the view above the STAGES / GO row
#define BL_BAR_Y 212                  // button row (GO, STAGES; "+" "-" in STAGES mode)
#define BL_BAR_H 28
#define BL_SROW_H 26                  // stage list row height
#define BL_SLIST_H (BL_GRID_Y + BL_GRID_H)   // stage list: tabs + grid area (top 0)

// Left edge of the part picker column and of the build view.
float bl_left_x(void);
float bl_view_x(void);

// 1 if (x,y) is over the part-selection area (tabs + grid / stage list): a part
// dragged off the rocket and released here is deleted.
int bl_in_delete_zone(float x, float y);
// Camera fit of the local box into the build view (BL_VIEW_W x BL_FIT_H).
void bl_view_fit(float minx, float miny, float maxx, float maxy, float *cx, float *cy, float *scale);
// Stage list: row under screen y (scroll px) among n rows, or -1.
int bl_stage_row_hit(float y, float scroll, int n);
// Row a dragged stage lands on at screen y: clamped to 0..n-1.
int bl_stage_drag_target(float y, float scroll, int n);
// Largest stage-list scroll for n rows (0 when they all fit).
float bl_stage_max_scroll(int n);

// Tab columns per row (5 up to 10 visible tabs, 6 for 11 / 12) and the tab width that gives (132 / columns).
// Both follow the debug-menu gate (bl_set_legacy), so the tab rows never grow a third row.
int bl_tab_cols(void);
int bl_tab_w(void);
// Category tab c's rectangle (screen px).
void bl_tab_rect(int c, float *x, float *y, float *w, float *h);
// Category tab under (x,y), or -1 (a hidden LEGACY tab never hits).
int bl_tab_hit(float x, float y);

// LEGACY (retired parts) is a category the builder only lists while the debug menu is on. The
// builder passes g_game.settings.debugMenu in every frame; the gate is read each time, never
// cached, so switching the menu off at once hides the tab and its parts. Default: off.
void bl_set_legacy(int on);
int bl_legacy_on(void);
// 1 when category c has a tab / parts the player may see now (every category but LEGACY, which needs
// bl_set_legacy(1)).
int bl_cat_visible(int c);

// Parts of category `cat` the builder offers, sorted by size class (then kind, then mass).
// Returns count.
int bl_cat_parts(int cat, int *out, int max);

// Gesture of a touch that started on a part-list row, from how far the stylus has moved since
// touch-down: a vertical drag scrolls the list, a sideways drag (|dx| > |dy|) pulls the part out
// of it. Decided once, at BL_GESTURE_PX of movement; a tap (never reaches it) only selects.
#define BL_GESTURE_PX 6
enum { BLG_UNDECIDED = 0, BLG_SCROLL, BLG_PULL };
int bl_grid_gesture(int dx, int dy);

// Grid cell i's rectangle (screen px) for a scroll offset (px, >= 0).
void bl_grid_cell(int i, float scroll, float *x, float *y, float *w, float *h);
// Index of the cell under (x,y) among n cells, or -1 (outside grid / no cell).
int bl_grid_hit(float x, float y, float scroll, int n);
// Largest scroll offset for n cells (0 when they all fit).
float bl_grid_max_scroll(int n);
// Clamp a scroll offset into 0..max for n cells.
float bl_grid_clamp_scroll(float scroll, int n);
// Nearest whole-row scroll offset (clamped): the grid rests showing full rows only.
float bl_grid_snap_scroll(float scroll, int n);

// Local centre and flip a part `def` would get at the given attach node
// (same rules as blueprint_attach). Returns 0 for a bad parent index.
int bl_snap_pos(const Craft *bp, int def, int parent, int attach, float off,
                float *x, float *y, int *flip);

// Zoom/centre that fits the local box (with `margin` metres around it) into a
// viewW x viewH pixel area, scale clamped to [minScale, maxScale].
void bl_fit(float minx, float miny, float maxx, float maxy, float viewW, float viewH,
            float margin, float minScale, float maxScale, float *cx, float *cy, float *scale);

// Part id from a builder-offered name ("Tank 2x4", case/space-insensitive),
// sprite name ("tank_2x4") or decimal index. -1 if none.
int bl_find_part(const char *text);

// Power / monopropellant / ore totals over a design: the sim's res_build_stats
// (resources.h) plus part counts for the no-power warning.
typedef struct {
    float ecMax;        // EC stored (batteries, pods, probe, fuel cells)
    float ecSun;        // EC/s made in full sunlight (solar + isotope cores)
    float ecShade;      // EC/s made in shade (isotope cores)
    float ecCell;       // EC/s extra from fuel cells while switched on
    float ecUse;        // EC/s used with everything running (res_build_stats ecUseMax), >= 0
    float monoMax;      // kg monopropellant
    float oreMax;       // kg ore
    float gasMax;       // kg ion gas
    float ecIon;        // EC/s the ion engines draw at full throttle, >= 0
    int nProbe;         // probe cores
    int nSource;        // power sources (solar, isotope core, fuel cell)
    int nRcs;           // RCS thrusters
    int noPower;        // 1 = a probe and no power source: it goes dead when its battery runs out
} BlRes;
void bl_res_stats(const Craft *bp, BlRes *r);

// Split text for a line of at most maxChars: returns the length of the first line,
// breaking at the last space that fits (hard cut if none); *next = start of the rest.
int bl_wrap(const char *text, int maxChars, const char **next);
// The same split by width: widthFn(text, n) = width of the first n characters of text.
typedef float (*BlWidthFn)(const char *text, int n);
int bl_wrap_fn(const char *text, float maxW, BlWidthFn widthFn, const char **next);

// Renumber used stages to 0..n-1 keeping their order (after removals).
void bl_compact_stages(Craft *bp);

// Parts of stage s (indices), returns count (<= max).
int bl_stage_parts(const Craft *bp, int s, int *out, int max);

#endif
