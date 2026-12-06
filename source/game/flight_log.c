// flight_log.c - the flight log (flight_log.h): file handling and the FLIGHT LOG scene.
// Top screen: one row per craft. Bottom screen: the best of all, page buttons, BACK.
#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>

#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../platform/input.h"
#include "../platform/log.h"
#include "../platform/save.h"
#include "../ui/ui.h"
#include "flight_log.h"
#include "game.h"
#include "menu_common.h"
#include "worldsave_fmt.h"
#include "scene.h"
#include "../core/uiopt.h"

#define LOG_FILE GAME_DIR "/flightlog.txt"
#define TAKE_S 0.25f      // seconds between two looks at the world
#define WRITE_S 30.0f     // longest wait for the file while something is new
#define WRITE_MIN_S 5.0f
#define ROWS 10           // per page

static FlightLog s_log;
static int s_dirty;
static float s_take, s_since = WRITE_MIN_S;
static int s_page;
static float s_t;

const FlightLog *flight_log_get(void) { return &s_log; }

void flight_log_load(void)
{
    size_t n = 0;
    char *buf = save_read_file(LOG_FILE, &n);
    if (!buf) return;
    flog_read(&s_log, buf, n);
    free(buf);
    log_printf("flightlog: %d crafts", s_log.n);
}

static void on_write(bool ok, int user)
{
    (void)user;
    if (ok) return;
    log_printf("flightlog: write failed");
    s_dirty = 1;   // tried again later
}

void flight_log_save(void)
{
    if (!s_dirty) return;
    char *buf = malloc(FLOG_TEXT_MAX);
    if (!buf) return;
    size_t n = flog_write(&s_log, buf, FLOG_TEXT_MAX);
    s_dirty = 0;
    s_since = 0.0f;
    if (n) save_write_async(LOG_FILE, buf, n, on_write, 0);   // owns buf
    else free(buf);
}

void flight_log_step(const World *w, float dt)
{
    s_since += dt;
    s_take += dt;
    if (s_take < TAKE_S) return;
    s_take = 0.0f;
    s_dirty |= flog_from_world(&s_log, w);
    if (!s_dirty || s_since < WRITE_MIN_S) return;
    int down = w->active < 0 || w->active >= WORLD_MAX_CRAFTS || !w->crafts[w->active].rec.flying;
    if (down || s_since >= WRITE_S) flight_log_save();
}

// ---- Scene ----

static const char *const k_col[FLOG_KINDS] = { "TOP HEIGHT", "TOP SPEED", "LONGEST", "FARTHEST" };
static const char *const k_best[FLOG_KINDS] = { "TOP HEIGHT", "TOP SPEED", "LONGEST FLIGHT", "FARTHEST LANDING" };
static const float k_right[FLOG_KINDS] = { 182.0f, 252.0f, 322.0f, 392.0f };

static int pages(void) { return s_log.n > 0 ? (s_log.n + ROWS - 1) / ROWS : 1; }

static void log_enter(void *arg)
{
    (void)arg;
    s_t = 0.0f;
    s_page = 0;
    flight_log_save();
    menu_apply_settings();
}

static void turn(int dir)
{
    int p = s_page + dir;
    if (p >= 0 && p < pages()) s_page = p;
}

static void log_update(float dt)
{
    s_t += dt;
    ui_update();
    if (input_pressed(KEY_DLEFT) || input_pressed(KEY_L) || ui_tap(16, 196, 86, 34)) turn(-1);
    if (input_pressed(KEY_DRIGHT) || input_pressed(KEY_R) || ui_tap(218, 196, 86, 34)) turn(1);
    if (input_pressed(KEY_B) || ui_tap(110, 196, 100, 34)) scene_set_by_name("menu", NULL);
}

static void log_draw_top(void)
{
    char buf[24], nm[16];
    menu_top_stars(s_t);
    font_draw(TOP_W / 2, 8, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG | FONT_SHADOW, "FLIGHT LOG");
    draw_rect(8, 30, 384, 198, RGBA(14, 18, 26, 170));
    font_draw(14, 35, 1.0f, UI_DIM, FONT_LEFT, "CRAFT");
    for (int k = 0; k < FLOG_KINDS; k++)
        font_draw(k_right[k], 35, 1.0f, UI_DIM, FONT_RIGHT, k_col[k]);
    if (s_log.n == 0) font_draw(TOP_W / 2, 118, 1.0f, UI_DIM, FONT_CENTER, "NO FLIGHTS YET. FLY A ROCKET TO FILL THIS LIST.");
    for (int i = 0; i < ROWS && s_page * ROWS + i < s_log.n; i++) {
        const FlogRow *r = &s_log.row[s_page * ROWS + i];
        float y = 48.0f + (float)i * 18.0f;
        if (!(i & 1)) draw_rect(8, y, 384, 18, RGBA(255, 255, 255, 14));
        wsfmt_display_name(nm, (int)sizeof nm, r->name, "");   // LANDER_TOP reads LANDER TOP
        font_draw(14, y + 5, 1.0f, UI_TEXT, FONT_LEFT, nm);
        for (int k = 0; k < FLOG_KINDS; k++) {
            int best = r->v[k] > 0.0 && r->v[k] >= s_log.best[k].v[k];
            flog_text(buf, (int)sizeof buf, k, r->v[k]);
            font_draw(k_right[k], y + 5, 1.0f, best ? UI_GOOD : r->v[k] > 0.0 ? UI_TEXT : UI_DIM, FONT_RIGHT, buf);
        }
    }
    if (pages() > 1) font_drawf(TOP_W / 2, 231, 1.0f, UI_DIM, FONT_CENTER, "PAGE %d OF %d", s_page + 1, pages());
    menu_fps_overlay(1);
}

static void log_draw_bottom(void)
{
    char buf[24], nm[16];
    menu_bottom_bg(s_t);
    menu_bottom_heading("BEST OF ALL");
    for (int k = 0; k < FLOG_KINDS; k++) {
        float y = 36.0f + (float)k * 39.0f;
        const FlogRow *r = &s_log.best[k];
        ui_panel(16, y, 288, 35);
        font_draw(26, y + 6, 1.0f, UI_DIM, FONT_LEFT, k_best[k]);
        wsfmt_display_name(nm, (int)sizeof nm, r->name, "");
        font_draw(26, y + 20, 1.0f, UI_TEXT, FONT_LEFT, r->v[k] > 0.0 ? nm : "NO FLIGHT YET");
        flog_text(buf, (int)sizeof buf, k, r->v[k]);
        font_draw(294, y + 18, 1.0f, r->v[k] > 0.0 ? UI_GOOD : UI_DIM, FONT_RIGHT | FONT_VCENTER | FONT_BIG, buf);
    }
    ui_button(16, 196, 86, 34, -1, "PREVIOUS", s_page > 0 ? 0 : UI_DISABLED);
    ui_button(110, 196, 100, 34, -1, "BACK", 0);
    ui_button(218, 196, 86, 34, -1, "NEXT", s_page + 1 < pages() ? 0 : UI_DISABLED);
}

const Scene scene_flightlog = {
    .name = "flightlog",
    .enter = log_enter,
    .update = log_update,
    .draw_top = log_draw_top,
    .draw_bottom = log_draw_bottom,
};
