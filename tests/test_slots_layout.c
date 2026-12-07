// test_slots_layout.c - the save slot counts and the slot list layouts (core/saveslots.c) and the
// world save slot files they stand for (worldsave.c, whose host stubs live in test_worldsave_slots.c).
// Slots tripled 3 -> 9 (world saves) and 6 -> 9 (builder designs): old files must still resolve to the
// same paths, every row of every list must fit the 320 x 240 touch screen, and slot 9 must work.
#include <string.h>
#include "t.h"
#include "worldsave_fixture.h"
#include "../source/core/saveslots.h"
#include "../source/game/worldsave.h"

#define SCREEN_W 320.0f
#define SCREEN_H 240.0f
#define HEADING_BOTTOM 31.0f   // the rule under "LOAD FLIGHT" (menu_bottom_heading)
#define BUTTON_ROW_Y 202.0f    // LOAD / DELETE / RENAME / BACK (saves.c BTN_Y)

static int overlap(const SlotRect *a, const SlotRect *b) {
    return a->x < b->x + b->w && b->x < a->x + a->w && a->y < b->y + b->h && b->y < a->y + a->h;
}

static int inside(const SlotRect *r, float x0, float y0, float x1, float y1) {
    return r->x >= x0 && r->y >= y0 && r->x + r->w <= x1 && r->y + r->h <= y1;
}

TEST(slots_counts_tripled) {
    CHECK(SAVESLOTS_WORLD == 9 && WORLDSAVE_SLOTS == 9);
    CHECK(SAVESLOTS_BLD == 9);
    // AUTO and QUICK come after every manual slot (a manual slot is "slot < WORLDSAVE_SLOTS")
    CHECK(WORLDSAVE_AUTO == WORLDSAVE_SLOTS && WORLDSAVE_QUICK == WORLDSAVE_SLOTS + 1);
    CHECK(WORLDSAVE_FILES == WORLDSAVE_SLOTS + 2 && SAVESLOTS_ROWS == WORLDSAVE_FILES);
}

// Files made by the 3-slot game: slot0..2.sav, auto.sav, quick.sav. They must keep their names.
TEST(slots_old_files_keep_their_paths) {
    char p[96];
    const char *want[] = { "/slot0.sav", "/slot1.sav", "/slot2.sav" };
    for (int i = 0; i < 3; i++) {
        worldsave_path(i, p, sizeof p);
        size_t n = strlen(p), w = strlen(want[i]);
        CHECK(n > w && strcmp(p + n - w, want[i]) == 0);
    }
    worldsave_path(WORLDSAVE_AUTO, p, sizeof p);
    CHECK(strcmp(p + strlen(p) - 9, "/auto.sav") == 0);
    worldsave_path(WORLDSAVE_QUICK, p, sizeof p);
    CHECK(strcmp(p + strlen(p) - 10, "/quick.sav") == 0);
    // the new ones
    worldsave_path(8, p, sizeof p);
    CHECK(strcmp(p + strlen(p) - 10, "/slot8.sav") == 0);
    // labels: 1..9, then AUTO, QUICK
    CHECK(strcmp(worldsave_slot_label(0), "1") == 0 && strcmp(worldsave_slot_label(2), "3") == 0);
    CHECK(strcmp(worldsave_slot_label(8), "9") == 0);
    CHECK(strcmp(worldsave_slot_label(WORLDSAVE_AUTO), "AUTO") == 0);
    CHECK(strcmp(worldsave_slot_label(WORLDSAVE_QUICK), "QUICK") == 0);
    CHECK(strcmp(worldsave_slot_label(WORLDSAVE_FILES), "?") == 0 && strcmp(worldsave_slot_label(-1), "?") == 0);
    // no two slots share a file
    char q[96];
    for (int i = 0; i < WORLDSAVE_FILES; i++)
        for (int j = i + 1; j < WORLDSAVE_FILES; j++) {
            worldsave_path(i, p, sizeof p);
            worldsave_path(j, q, sizeof q);
            CHECK(strcmp(p, q) != 0);
        }
}

TEST(slots_index_bounds) {
    CHECK(worldsave_slot_used(8) >= 0 && worldsave_slot_used(WORLDSAVE_QUICK) >= 0);
    CHECK(worldsave_slot_used(WORLDSAVE_FILES) == -1 && worldsave_slot_used(-1) == -1);
    CHECK(worldsave_delete(WORLDSAVE_FILES) == -1 && worldsave_delete(-1) == -1);
    CHECK(worldsave_load(WORLDSAVE_FILES) == -1 && worldsave_save(WORLDSAVE_FILES) == -1);
    char d[40];
    CHECK(worldsave_info(WORLDSAVE_FILES, d, sizeof d) == -1);
}

// Slot 9 (index 8) saves, loads and counts as a manual slot; AUTO / QUICK (index 9, 10) do not.
TEST(slots_ninth_slot_roundtrip) {
    static Craft flown;
    memset(&g_game, 0, sizeof g_game);
    wsfix_fill(&g_game.world, &flown);
    g_game.launched = flown;
    g_game.flightActive = 1;
    g_game.worldSlot = -1;
    g_game.savedTime = -1.0;
    CHECK(worldsave_save(8) == 0);
    CHECK(g_game.worldSlot == 8 && g_game.savedTime == g_game.world.time);
    g_game.worldSlot = -1;
    CHECK(worldsave_load(8) == 0 && g_game.worldSlot == 8);
    g_game.worldSlot = 8;
    CHECK(worldsave_save(WORLDSAVE_QUICK) == 0 && g_game.worldSlot == 8);   // QUICK is no manual slot
    CHECK(worldsave_load(WORLDSAVE_QUICK) == 0 && g_game.worldSlot == -1);
    CHECK(worldsave_save(WORLDSAVE_AUTO) == 0 && worldsave_load(WORLDSAVE_AUTO) == 0 && g_game.worldSlot == -1);
    g_game.worldSlot = 8;
    worldsave_delete(8);   // deleting the slot the flight came from: SAVE must pick a slot again
    CHECK(g_game.worldSlot == -1);
}

TEST(slots_list_pages) {
    CHECK(saveslots_pages(SAVESLOTS_ROWS) == 2);
    CHECK(saveslots_pages(0) == 1 && saveslots_pages(6) == 1 && saveslots_pages(7) == 2);
    int per[8] = { 0 };
    for (int row = 0; row < SAVESLOTS_ROWS; row++) {
        int pg = saveslots_page_of(row);
        CHECK(pg >= 0 && pg < saveslots_pages(SAVESLOTS_ROWS));
        CHECK(row >= saveslots_page_first(pg) && row < saveslots_page_first(pg) + SAVESLOTS_PAGE_ROWS);
        per[pg]++;
    }
    CHECK(per[0] == SAVESLOTS_PAGE_ROWS && per[0] + per[1] == SAVESLOTS_ROWS);
}

TEST(slots_list_rects_fit_screen) {
    for (int pg = 0; pg < saveslots_pages(SAVESLOTS_ROWS); pg++) {
        int first = saveslots_page_first(pg);
        for (int a = first; a < first + SAVESLOTS_PAGE_ROWS && a < SAVESLOTS_ROWS; a++) {
            SlotRect ra, rb;
            saveslots_row_rect(a, &ra);
            CHECK(inside(&ra, 0.0f, HEADING_BOTTOM, SCREEN_W, BUTTON_ROW_Y));
            CHECK(ra.h >= 22.0f && ra.w >= 22.0f);   // touch target
            for (int b = a + 1; b < first + SAVESLOTS_PAGE_ROWS && b < SAVESLOTS_ROWS; b++) {
                saveslots_row_rect(b, &rb);
                CHECK(!overlap(&ra, &rb));
            }
        }
    }
    SlotRect prev, next, row0;
    saveslots_arrow_rect(0, &prev);
    saveslots_arrow_rect(1, &next);
    saveslots_row_rect(0, &row0);
    CHECK(inside(&prev, 0.0f, 0.0f, SCREEN_W, SCREEN_H) && inside(&next, 0.0f, 0.0f, SCREEN_W, SCREEN_H));
    CHECK(prev.w >= 22.0f && prev.h >= 22.0f && next.w >= 22.0f && next.h >= 22.0f);
    CHECK(!overlap(&prev, &next) && !overlap(&prev, &row0) && !overlap(&next, &row0));
    // the heading text ("LOAD FLIGHT", 11 big letters, centred) stays clear of both arrows
    CHECK(prev.x + prev.w < SCREEN_W / 2 - 66.0f && next.x > SCREEN_W / 2 + 66.0f);
}

TEST(slots_step_and_flip) {
    int n = SAVESLOTS_ROWS;
    CHECK(saveslots_step(0, -1, n) == n - 1 && saveslots_step(n - 1, 1, n) == 0);
    CHECK(saveslots_step(5, 1, n) == 6 && saveslots_page_of(6) == 1);   // DOWN walks onto the next page
    CHECK(saveslots_step(6, -1, n) == 5 && saveslots_page_of(5) == 0);
    CHECK(saveslots_flip(1, 1, n) == 7 && saveslots_flip(7, -1, n) == 1);
    CHECK(saveslots_flip(5, 1, n) == n - 1);   // page 2 is shorter: clamp to its last row
    CHECK(saveslots_flip(2, -1, n) == 2 && saveslots_flip(8, 1, n) == 8);   // no page there: stay
    // every row is reachable by stepping, one at a time
    int seen[SAVESLOTS_ROWS] = { 0 }, sel = 0;
    for (int i = 0; i < n; i++) {
        seen[sel] = 1;
        sel = saveslots_step(sel, 1, n);
    }
    for (int i = 0; i < n; i++) CHECK(seen[i]);
}

TEST(slots_builder_grid_fits_dialog) {
    for (int a = 0; a < SAVESLOTS_BLD; a++) {
        SlotRect ra, rb;
        saveslots_bld_rect(a, &ra);
        CHECK(inside(&ra, 44.0f, 70.0f, 276.0f, 173.0f));   // panel inner edge; CLOSE / YES start at y 174
        CHECK(ra.w >= 22.0f && ra.h >= 22.0f);
        for (int b = a + 1; b < SAVESLOTS_BLD; b++) {
            saveslots_bld_rect(b, &rb);
            CHECK(!overlap(&ra, &rb));
        }
    }
}

TEST(slots_fit_cuts_long_names) {
    char o[20];
    saveslots_fit(o, sizeof o, "ABCDEFGHIJKLMNO", 9);
    CHECK(strcmp(o, "ABCDEFGHI") == 0);
    saveslots_fit(o, sizeof o, "CRAFT 3", 9);
    CHECK(strcmp(o, "CRAFT 3") == 0);
    saveslots_fit(o, 4, "ABCDEFGH", 9);   // never past the buffer
    CHECK(strcmp(o, "ABC") == 0);
    saveslots_fit(o, sizeof o, "ABC", -2);
    CHECK(o[0] == 0);
}
