// builder.h - internals of the rocket builder scene (scene "builder").
// Files: builder.c (scene + input), builder_edit.c (edits, cameras, stats),
// builder_top.c (top screen), builder_bot.c (bottom screen),
// builder_io.c (save/load slots + autotest cmds), builder_logic.c (pure, tested).
#ifndef SKY_BUILDER_H
#define SKY_BUILDER_H

#include <stdint.h>
#include "../core/saveslots.h"
#include "../render/camera.h"
#include "../sim/craft.h"
#include "builder_logic.h"

#define BLD_MAX_STAGES 30   // one per stage row (BLD_STAGE_ROWS_MAX)
#define BLD_SLOTS SAVESLOTS_BLD   // 9 design slots (core/saveslots.h); slot1.txt..slot6.txt are the old ones
// bld_modal_rect(k): 0..BLD_SLOTS-1 = the slots, then CLOSE / NO and YES (after the slots, so they never clash)
#define BLD_MODAL_NO BLD_SLOTS
#define BLD_MODAL_YES (BLD_SLOTS + 1)

#define BLD_SLOT_DAMAGED (-2)
enum { BM_NONE = 0, BM_CLEAR, BM_SAVE, BM_LOAD, BM_OVERWRITE, BM_REPLACE, BM_MENU, BM_TEAM, BM_SITE };   // modal dialogs
// menu rows (BM_MENU, bld_menu_rect)
enum { BMI_RESUME = 0, BMI_SAVE, BMI_LOAD, BMI_CLEAR, BMI_AUTO, BMI_FLIP, BMI_QUIT, BMI_SITE, BMI_TEAM, BMI_COUNT };   // SITE: CHANGE LAUNCH SITE (builder_site.c); TEAM: multiplayer only, the 9th row
#define BLD_STAGE_ROWS_MAX 30   // "+" stops here
#define BLD_HOLD_S 0.4f         // stage row press-and-hold before it drags

typedef struct {
    int cat;                 // open category tab
    float scroll;            // grid scroll (px)
    int picked;              // part def in hand (only while it is dragged out of the list), -1 none
    int hover;               // list row part selected (shown on the top-screen part card), -1 none
    int sel;                 // selected part index, -1 none
    int sym;                 // symmetry on
    int marks;               // centre-of-mass disc + thrust arrow shown (MARKS button)
    int manualStages;        // 1 after the player edited stages (no auto-stage on attach)

    // ghost (picked part following the stylus in the placement view)
    int ghostOn;             // ghost visible
    float gx, gy;            // cursor (local m)
    int gValid, gParent, gAttach, gFlip;
    int gFree;               // a dragged loose piece can be put down here with no node (pieces moved)
    float gOff, gSx, gSy;    // attach offset, snapped centre (local m)

    // touch gesture in the placement view
    int viewTouch;           // 1 = current touch started in the view
    int dragFromGrid;        // 1 = current touch started on a part-list row
    int gridMode;            // BLG_*: what that touch turned out to be (builder_logic.h)
    int moved;               // touch moved more than a few px
    int downX, downY;
    int tagTouch;            // 1 = that touch started on a loose piece's tag (partTouch = its root)
    int partTouch;           // placed part under the touch-down point (no part in hand), -1 none
    int carrying;            // 1 = a placed part is being dragged (taken out of the design)
    int carryWhole;          // 1 = it is the root with no stack child: nothing taken out
    int overDel;             // 1 = the dragged part is over the picker (release deletes it)

    // STAGES mode: the stage list replaces the tabs + part grid
    int stageMode;
    int nStages;             // rows in the stage list (empty stages allowed while editing)
    int selStage;            // selected stage row (0 fires first), -1 none
    float sScroll;           // stage list scroll (px)
    int rowTouch;            // 1 = current touch started on the stage list
    int rowDown;             // row under the touch-down point, -1 none
    int rowDrag;             // 1 = the held row is being dragged to a new place
    float rowHoldT;          // seconds the row has been held still

    float goT;               // > 0: launch waits (the "N PARTS HAVE NO STAGE" toast shows)
    int goWarned;            // the no-stage warning was given for this GO press
    int goWarnedWide;        // the too-wide-for-the-pads warning was given for this GO press

    // cameras (local metres): auto-fit * zoom multiplier, plus pan offsets
    Camera topCam, botCam;
    float topZoom, botZoom;  // multipliers on the fit scale
    float topPanX, topPanY, botPanX, botPanY;

    // cached stats (recomputed on every edit)
    int nst;
    float dv[BLD_MAX_STAGES], dvSl[BLD_MAX_STAGES], twr[BLD_MAX_STAGES];   // dv vacuum, dvSl sea level
    float mass, height, dvTotal;
    float legGap;            // m an engine hangs below the deployed legs (design_info.h), 0 = fine
    BlRes res;               // power / mono / ore totals (builder_logic.c)

    int modal;
    int pendSlot;            // BM_OVERWRITE / BM_REPLACE: the slot waiting for YES (BLD_SLOTS + k = built-in k)
    unsigned cleanHash;      // design_hash() of the design as last saved / loaded
    char msg[48];            // toast text ("" = none)
    float msgT;              // seconds left
    int msgBad;              // red toast

    // save/load slot list (scanned once on the first builder enter, then kept current)
    char slotName[BLD_SLOTS][16];
    int slotParts[BLD_SLOTS];  // -1 = empty, BLD_SLOT_DAMAGED = file there but unreadable
    float gEarth;            // Earth surface g for TWR
    int sizeRow;             // size panel row picked with SELECT (builder_size.c)
    int sizeTouch;           // 1 = current touch started on the size panel
} Builder;

extern Builder g_bld;

// builder_edit.c
void bld_reset_view(void);
void bld_after_edit(void);                    // relayout, stage, stats, refit
void bld_recompute_stats(void);
void bld_update_cameras(void);                // fit + zoom + pan
void bld_ghost_at(float lx, float ly);        // move ghost, compute snap
int bld_drop(void);                           // attach the ghost; 1 = placed
void bld_select(int part);
void bld_stage_selected(int delta);
void bld_flip_selected(void);
void bld_autostage(void);
void bld_clear(void);
void bld_stage_add(void);                     // "+": empty stage after the selected one (or last)
void bld_stage_del(void);                     // "-": delete the selected stage, its parts unstaged
void bld_stage_tap(int part);                 // STAGES mode tap on a part: in / out of selStage
void bld_carry_start(int part);               // drag a placed part off the design (builder_carry.c)
void bld_carry_piece(int root);               // drag a whole loose piece
const Craft *bld_held(void);                  // what is being dragged, NULL = nothing taken out
void bld_carry_end(int release);              // 0 = cancel, 1 = released (drop / delete / return)
void bld_carry_ghost(float lx, float ly);     // ghost of what is carried (builder_carry.c)
void bld_carry_move(int tx, int ty);          // stylus at bottom-screen (tx,ty) while carrying
void bld_toast(const char *text, int bad);
int bld_pick(float lx, float ly);              // touch pick: >= 10 px boxes, smallest part wins
int bld_launch(void);                         // 1 = switching to flight
void bld_go(void);                            // GO: warns about unstaged parts, then launches
void bld_go_update(float dt);                 // the delayed launch after that warning

// builder_legacy.c: the warning popup when the LEGACY tab is tapped, the debug-menu gate, the fairing fit
void bld_legacy_gate(void);                  // LEGACY visible only while the debug menu is on
void bld_fit_fairings(void);                 // fairing_autofit after edits (runs each frame, idempotent)
void bld_legacy_popup_open(void);
int bld_legacy_popup_is_open(void);
int bld_legacy_popup_update(void);            // 1 = the popup is up: skip the builder's own input
void bld_legacy_popup_draw(void);

// builder_gap.c: designs in several pieces (a deleted middle part leaves a gap)
void bld_settle(void);                        // lay out, join pieces that touch (keeps g_bld.sel)
int bld_tag_hit(int tx, int ty);              // root part of the loose piece whose tag is there, -1
void bld_tag_tapped(void);                    // says what the tag is for
void bld_draw_tags(void);

// builder_undo.c: whole-design snapshots before every edit
int bld_undo_push(void);                      // call BEFORE an edit; 1 = snapshot taken
void bld_undo_discard(void);                  // the edit changed nothing: drop that snapshot
void bld_undo_clear(void);                    // new / different design
void bld_undo_seal(void);                     // on leaving the builder
void bld_undo_enter(void);                    // on entering: clears if the design changed meanwhile
int bld_can_undo(void);
int bld_can_redo(void);
void bld_undo(void);
void bld_redo(void);

// builder_io.c
void bld_slot_path(int slot, char *out, int len);
void bld_scan_slots(void);                    // all slots (once, on first enter)
void bld_refresh_slot(int slot);              // re-read one slot (after a save)
int bld_design_dirty(void);                   // working design differs from the last save/load
void bld_autosave_save(void);                 // working design -> crafts/autosave.txt
int bld_autosave_load(void);                  // 1 = restored into an empty builder
int bld_save_slot(int slot);
int bld_load_slot(int slot);                  // BLD_SLOTS + k = built-in design k (builder_starters.c)
void bld_load_craft(const Craft *bp);          // bp becomes the working design
int bld_import_slot(int slot, const Craft *bp);   // QR scan: bp under its own name; 0 = queued
void bld_register_cmds(void);
void bld_log_stats(void);

// builder_menu.c - bottom-screen rectangles (bar k: 3 UNDO, 4 REDO, 5 STAGES, 6 GO; strip k: 0 SYM, 1 MARKS,
// 2 FLIP under the part list, 3 "+" / 4 "-" in STAGES mode; view top-right: menu button, zoom 0 + / 1 -;
// modal 0..BLD_SLOTS-1 slots, BLD_MODAL_NO close/no, BLD_MODAL_YES yes; menu rows BMI_*)
void bld_bar_rect(int k, float *x, float *y, float *w, float *h);
void bld_menu_btn_rect(float *x, float *y, float *w, float *h);
void bld_zoom_rect(int k, float *x, float *y, float *w, float *h);
void bld_modal_rect(int k, float *x, float *y, float *w, float *h);
void bld_menu_rect(int k, float *x, float *y, float *w, float *h);
int bld_menu_enabled(int k);                  // 0 = greyed (CLEAR with no parts, FLIP)
int bld_menu_visible(int k);                  // 0 = no such row now (TEAM alone)
int bld_menu_rows(void);                      // rows shown: 8 alone, 9 online
void bld_open_modal(int m);                   // builder_menu.c
void bld_toggle_sym(void);                    // Y key
void bld_set_sym(int on);                     // the SYM toggle (and Y)
void bld_strip_rect(int k, float *x, float *y, float *w, float *h);   // under the list: 0 SYM, 1 MARKS, 2 FLIP
void bld_update_modal(void);                  // menu + save / load / clear dialogs

// builder_starters.c: the built-in designs (sim/starters.h) in the LOAD list, above the slots
void bld_starter_rect(int k, float *x, float *y, float *w, float *h);
void bld_starter_draw(void);
void bld_starter_tap(void);                   // LOAD dialog open: taps on them

// builder_marks.c: centre of mass and thrust line, on either screen's camera
void bld_draw_marks(const Camera *cam);
void bld_draw_marks_key(float x, float y, float x2);   // what the marks are (MASS at x, THRUST ending at x2)

// builder_size.c: size / fill panel for the selected tank or fairing half (bottom of the picker)
int bld_size_open(void);                      // the selected part has size rows on screen
int bld_size_hit(int tx, int ty);             // bottom-screen point on the panel
void bld_size_update(void);                   // SELECT row, D-pad left/right, - / + taps
void bld_size_draw(void);
void bld_size_step(int row, int dir);         // row 0 length/height, 1 width, 2 fill
void bld_size_set(float w, float h);          // autotest: w = full width
void bld_size_fill(float fill);               // autotest: 0..1

// builder_paint.c: PAINT mode, the paints replace the part list
int bld_paint_mode(void);
void bld_paint_set(int on);
void bld_paint_btn_rect(float *x, float *y, float *w, float *h);   // view top-left corner
void bld_paint_update(void);                  // its button, and the paints while on
void bld_paint_draw_button(void);
void bld_paint_draw_panel(void);

// builder_top.c / builder_bot.c
void bld_draw_top(void);
void bld_draw_stats(void);   // right-hand stats panel + part card (builder_stats.c)
void bld_draw_bottom(void);
// Which dialog layers are up, as a core/touchgate.h TG_OPEN mask (builder menu / save / load,
// "replace flight?", QR view): every control drawn under one shows no pressed look.
unsigned bld_layers_open(void);
void bld_draw_ghost(const Camera *cam);
void bld_icon_button(float x, float y, float w, float h, int icon, const char *label, int flags);
// builder_icons.c: category tab icon c, size sz centred at (cx,cy), col on tab fill bg
void bld_cat_icon(int c, float cx, float cy, float sz, uint32_t col, uint32_t bg);

#endif
