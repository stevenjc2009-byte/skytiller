// goals_view.c - the goals screen, opened from the flight pause menu (GOALS): one row per
// body, one column per goal kind, ticked from World.goals (sim/goals.h). A place where a goal
// makes no sense stays empty.
// Top screen: the table. Bottom screen: what each goal asks, totals per kind and BACK.
#include <stdio.h>
#include "flight.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../gfx/gfx.h"
#include "../platform/input.h"
#include "../sim/bodies.h"
#include "../sim/goals.h"
#include "../ui/ui.h"

#define ROW_Y0 50.0f
#define ROW_H 10.0f
_Static_assert(50 + 10 * BODY_COUNT <= 240, "the goals table does not fit the screen");
#define NAME_X 14.0f
#define COL_X(k) (84.0f + (float)(k) * 37.0f)   // 9 kinds: DRIVE ends at 395

void flight_goals_update(void) {
    if (input_pressed(KEY_B) || input_pressed(KEY_START) || ui_tap(60.0f, 190.0f, 200.0f, 36.0f))
        g_fl.goalsOpen = 0;
}

// A tick drawn from two lines (no glyph for a check mark in the font).
static void tick(float cx, float cy, uint32_t col) {
    draw_line(cx - 4.0f, cy, cx - 1.0f, cy + 3.0f, 2.0f, col);
    draw_line(cx - 1.0f, cy + 3.0f, cx + 5.0f, cy - 4.0f, 2.0f, col);
}

static void upper(char *dst, int n, const char *s) {
    int i;
    for (i = 0; s[i] && i < n - 1; i++) dst[i] = (s[i] >= 'a' && s[i] <= 'z') ? (char)(s[i] - 32) : s[i];
    dst[i] = 0;
}

void flight_goals_draw_top(void) {
    const World *w = &g_game.world;
    int done, total, b, k;
    char name[16];
    draw_rect(0.0f, 0.0f, (float)TOP_W, (float)TOP_H, RGB(14, 16, 20));
    goals_count(w, &done, &total);
    font_draw(200.0f, 8.0f, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG | FONT_SHADOW, "GOALS");
    font_drawf(200.0f, 28.0f, 1.0f, done == total ? UI_GOOD : UI_ACCENT, FONT_CENTER, "%d OF %d DONE", done, total);
    for (k = 0; k < GOAL_KINDS; k++)
        font_draw(COL_X(k), 40.0f, 1.0f, UI_DIM, FONT_CENTER, goals_kind_name((GoalKind)k));
    for (b = 0; b < BODY_COUNT; b++) {
        float y = ROW_Y0 + (float)b * ROW_H;
        unsigned poss = goals_possible(b);
        int all = 1;
        for (k = 0; k < GOAL_KINDS; k++)
            if ((poss & (1u << k)) && !goals_done(w, b, (GoalKind)k)) all = 0;
        if (b & 1) draw_rect(8.0f, y, 384.0f, ROW_H, RGBA(255, 255, 255, 14));
        upper(name, (int)sizeof name, g_bodies[b].name);
        font_draw(NAME_X, y + (ROW_H - 8.0f) * 0.5f, 1.0f, all ? UI_GOOD : UI_TEXT, FONT_LEFT, name);
        for (k = 0; k < GOAL_KINDS; k++) {
            if (!(poss & (1u << k))) continue;
            if (goals_done(w, b, (GoalKind)k)) tick(COL_X(k), y + ROW_H * 0.5f, UI_GOOD);
            else draw_rect(COL_X(k) - 4.0f, y + ROW_H * 0.5f, 8.0f, 2.0f, UI_DIM);
        }
    }
}

void flight_goals_draw_bottom(void) {
    static const char *const what[GOAL_KINDS] = {
        "STAY UP IN AN ORBIT", "TOUCH DOWN", "PLANT A FLAG", "NO CREW: IN ORBIT, ANTENNA OPEN",
        "BACK TO EARTH FROM THERE", "COME DOWN IN THE SEA", "JOIN TWO SHIPS THERE", "FIRST TIME ABOVE THE AIR",
        "DRIVE 1 KM ON MOTOR WHEELS",
    };
    const World *w = &g_game.world;
    int k, b, done, total;
    draw_rect(0.0f, 0.0f, (float)BOT_W, 240.0f, RGB(14, 16, 20));
    goals_count(w, &done, &total);
    font_draw(160.0f, 14.0f, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG, "GOALS");
    ui_bar(40.0f, 40.0f, 240.0f, 8.0f, total ? (float)done / (float)total : 0.0f, UI_GOOD);
    font_drawf(160.0f, 54.0f, 1.0f, UI_DIM, FONT_CENTER, "%d OF %d", done, total);
    ui_panel(8.0f, 70.0f, 304.0f, 114.0f);
    for (k = 0; k < GOAL_KINDS; k++) {
        int d = 0, t = 0;
        for (b = 0; b < BODY_COUNT; b++)
            if (goals_possible(b) & (1u << k)) { t++; d += goals_done(w, b, (GoalKind)k); }
        font_draw(16.0f, 76.0f + (float)k * 12.0f, 1.0f, UI_TEXT, FONT_LEFT, goals_kind_name((GoalKind)k));
        font_draw(62.0f, 76.0f + (float)k * 12.0f, 1.0f, UI_DIM, FONT_LEFT, what[k]);
        font_drawf(304.0f, 76.0f + (float)k * 12.0f, 1.0f, d == t ? UI_GOOD : UI_ACCENT, FONT_RIGHT, "%d/%d", d, t);
    }
    ui_button(60.0f, 190.0f, 200.0f, 36.0f, -1, "BACK", 0);
}
