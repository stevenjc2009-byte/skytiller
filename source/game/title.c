// title.c - title scene: calm space view with a planet limb, SKYTILLER logo,
// "PRESS A OR TAP" / "TAP TO START". A or a tap on the bottom screen -> "menu".
#include <3ds.h>
#include <math.h>

#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../platform/input.h"
#include "../platform/log.h"
#include "../ui/ui.h"
#include "../core/version.h"
#include "menu_common.h"
#include "scene.h"

extern const char g_build_stamp[];

static float s_t;   // seconds since enter

static void title_enter(void *arg)
{
    (void)arg;
    s_t = 0.0f;
    menu_apply_settings();
}

static void title_update(float dt)
{
    s_t += dt;
    ui_update();
    if (input_pressed(KEY_A) || input_pressed(KEY_START) || ui_tap(0, 0, BOT_W, BOT_H)) {
        log_printf("title: start");
        scene_set_by_name("menu", NULL);
    }
}

static uint32_t fade_col(uint32_t r, uint32_t g, uint32_t b, float a)
{
    return RGBA((uint32_t)((float)r * a), (uint32_t)((float)g * a), (uint32_t)((float)b * a), 255);
}

static void title_draw_top(void)
{
    menu_top_stars(s_t);
    float in = s_t < 1.0f ? s_t : 1.0f;   // gentle fade-in of the logo
    font_draw(TOP_W / 2, 58, 3.0f, fade_col(240, 244, 250, in),
              FONT_CENTER | FONT_BIG | FONT_SHADOW, "SKYTILLER");
    menu_rule(TOP_W / 2, 118, 150, RGB(170, 205, 255));
    font_draw(TOP_W / 2, 128, 1.0f, fade_col(130, 150, 180, in), FONT_CENTER,
              "ROCKET BUILDING AND SPACE FLIGHT");
    float pulse = 0.55f + 0.45f * sinf(s_t * 2.6f);
    font_draw(TOP_W / 2, 158, 1.0f, fade_col(236, 238, 240, pulse),
              FONT_CENTER | FONT_BIG, "PRESS A OR TAP");
    menu_fps_overlay(1);
    menu_top_planet(52.0f);
}

static void title_draw_bottom(void)
{
    menu_bottom_bg(s_t);
    float pulse = 0.55f + 0.45f * sinf(s_t * 2.6f);
    font_draw(BOT_W / 2, 108, 1.0f, fade_col(236, 238, 240, pulse),
              FONT_CENTER | FONT_BIG, "TAP TO START");
    font_draw(4, 226, 1.0f, UI_DIM, FONT_LEFT, "START+SELECT 1S = EXIT");
    font_draw(BOT_W / 2, 136, 1.0f, UI_DIM, FONT_CENTER, "VERSION " GAME_VERSION);
    font_drawf(BOT_W - 4, 212, 1.0f, RGB(70, 76, 86), FONT_RIGHT, "%s", g_build_stamp);
}

const Scene scene_title = {
    .name = "title",
    .enter = title_enter,
    .update = title_update,
    .draw_top = title_draw_top,
    .draw_bottom = title_draw_bottom,
};
