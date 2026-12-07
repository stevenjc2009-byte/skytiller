// saveslots.c - see saveslots.h.
#include <string.h>
#include "saveslots.h"

int saveslots_pages(int rows) {
    return rows <= 0 ? 1 : (rows + SAVESLOTS_PAGE_ROWS - 1) / SAVESLOTS_PAGE_ROWS;
}

int saveslots_page_of(int row) { return row < 0 ? 0 : row / SAVESLOTS_PAGE_ROWS; }

int saveslots_page_first(int page) { return (page < 0 ? 0 : page) * SAVESLOTS_PAGE_ROWS; }

void saveslots_row_rect(int row, SlotRect *r) {
    int k = (row < 0 ? 0 : row) % SAVESLOTS_PAGE_ROWS;
    r->x = SAVESLOTS_ROW_X;
    r->w = SAVESLOTS_ROW_W;
    r->h = SAVESLOTS_ROW_H;
    r->y = SAVESLOTS_ROW_Y0 + (float)k * (SAVESLOTS_ROW_H + SAVESLOTS_ROW_GAP);
}

void saveslots_arrow_rect(int next, SlotRect *r) {
    r->w = SAVESLOTS_ARROW_W;
    r->h = SAVESLOTS_ARROW_H;
    r->y = 3.0f;
    r->x = next ? 320.0f - 8.0f - SAVESLOTS_ARROW_W : 8.0f;
}

int saveslots_step(int sel, int delta, int rows) {
    if (rows <= 0) return 0;
    return ((sel + delta) % rows + rows) % rows;
}

int saveslots_flip(int sel, int dir, int rows) {
    int page = saveslots_page_of(sel) + (dir < 0 ? -1 : 1);
    if (rows <= 0 || page < 0 || page >= saveslots_pages(rows)) return sel;
    int to = saveslots_page_first(page) + sel % SAVESLOTS_PAGE_ROWS;
    return to < rows ? to : rows - 1;
}

void saveslots_bld_rect(int k, SlotRect *r) {
    r->w = 74.0f;
    r->h = 30.0f;
    r->x = 44.0f + (float)(k % SAVESLOTS_BLD_COLS) * 79.0f;
    r->y = 70.0f + (float)(k / SAVESLOTS_BLD_COLS) * 34.0f;
}

void saveslots_fit(char *dst, size_t n, const char *src, int maxChars) {
    if (n == 0) return;
    size_t len = strlen(src);
    if (maxChars < 0) maxChars = 0;
    if (len > (size_t)maxChars) len = (size_t)maxChars;
    if (len > n - 1) len = n - 1;
    memcpy(dst, src, len);
    dst[len] = 0;
}
