// saveslots.h - how many save slots there are and where the slot lists put them (no 3DS headers,
// so the host tests can check the layout). Used by the LOAD FLIGHT list (game/saves.c), the world
// save files (game/worldsave.h) and the builder's design SAVE / LOAD dialog (game/builder_menu.c).
//
// World saves: SAVESLOTS_WORLD manual slots (files slot0.sav .. slot8.sav, shown as 1..9) then the
// AUTO and QUICK files (auto.sav, quick.sav). The first three slot files and AUTO / QUICK keep the
// names they always had, so saves made before the list grew still load. The file format is untouched.
// Builder designs: SAVESLOTS_BLD slots (slot1.txt .. slot9.txt); the first six are the old ones.
#ifndef SKY_SAVESLOTS_H
#define SKY_SAVESLOTS_H

#include <stddef.h>

#define SAVESLOTS_WORLD 9
#define SAVESLOTS_ROWS (SAVESLOTS_WORLD + 2)   // + AUTO, QUICK: every row of the LOAD FLIGHT list
#define SAVESLOTS_BLD 9

// LOAD FLIGHT list (bottom screen 320 x 240): rows are shown SAVESLOTS_PAGE_ROWS to a page.
#define SAVESLOTS_PAGE_ROWS 6
#define SAVESLOTS_ROW_X 10.0f
#define SAVESLOTS_ROW_W 300.0f
#define SAVESLOTS_ROW_H 24.0f
#define SAVESLOTS_ROW_Y0 34.0f
#define SAVESLOTS_ROW_GAP 2.0f
#define SAVESLOTS_ARROW_W 40.0f   // the page arrows in the heading line
#define SAVESLOTS_ARROW_H 24.0f

typedef struct { float x, y, w, h; } SlotRect;

int saveslots_pages(int rows);                      // pages needed for `rows` rows (>= 1)
int saveslots_page_of(int row);                     // page that shows `row`
int saveslots_page_first(int page);                 // first row of a page
void saveslots_row_rect(int row, SlotRect *r);      // where `row` is drawn / tapped on its page
void saveslots_arrow_rect(int next, SlotRect *r);   // 0 = previous page, 1 = next page
// The row after moving `delta` (+1 / -1) from `sel`, wrapping over `rows` rows (the page follows).
int saveslots_step(int sel, int delta, int rows);
// The row to select after flipping the page by `dir` (+1 / -1): same place on the page, clamped to
// the last row; `sel` itself when there is no such page.
int saveslots_flip(int sel, int dir, int rows);

// Builder SAVE / LOAD dialog: slot k (0 .. SAVESLOTS_BLD-1) is cell (k % 3, k / 3) of a 3 x 3 grid
// inside the panel (x 44 .. 276, rows from y 70). The dialog's CLOSE / NO and YES buttons come
// after the slots: indices SAVESLOTS_BLD and SAVESLOTS_BLD + 1.
#define SAVESLOTS_BLD_COLS 3
void saveslots_bld_rect(int k, SlotRect *r);
// Copy src into dst (size n) cut to at most maxChars characters, for a cell too narrow for the name.
void saveslots_fit(char *dst, size_t n, const char *src, int maxChars);

#endif
