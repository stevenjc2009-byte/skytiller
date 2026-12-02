// main.c - Skytiller entry point: init, fixed-step loop, shutdown.
// Frame pacing per docs/PLAN.md: 1/60 s physics steps (1..4 per frame),
// adaptive 60/30 fps in timing.c. START+SELECT held for 1 s exits.
#include <3ds.h>
#include <string.h>
#include <strings.h>

#include "game/game.h"
#include "game/scene.h"
#include "gfx/draw.h"
#include "gfx/font.h"
#include "gfx/gfx.h"
#include "platform/autotest.h"
#include "platform/input.h"
#include "platform/log.h"
#include "platform/save.h"
#include "platform/timing.h"

// Built-in autotest commands: "scene NAME", "fps 30|60|auto".
static bool main_cmd(const char *text)
{
    if (strncasecmp(text, "scene ", 6) == 0) {
        bool ok = scene_set_by_name(text + 6, NULL);
        if (!ok) log_printf("cmd: no scene named '%s'", text + 6);
        return ok;
    }
    if (strncasecmp(text, "fps ", 4) == 0) {
        timing_force_mode(strcmp(text + 4, "30") == 0 ? 30 : strcmp(text + 4, "60") == 0 ? 60 : 0);
        return true;
    }
    return false;
}

// Quit-while-flying confirm, drawn over both screens (cx = screen centre x).
static void draw_quit_confirm(float cx, float cy)
{
    draw_rect(cx - 150, cy - 34, 300, 68, RGBA(0, 0, 0, 220));
    draw_rect_outline(cx - 150, cy - 34, 300, 68, 2, RGB(255, 120, 100));
    font_draw(cx, cy - 20, 1.0f, RGB(255, 120, 100), FONT_CENTER, "QUIT GAME?");
    font_draw(cx, cy - 6, 1.0f, COL_WHITE, FONT_CENTER, "UNSAVED FLIGHT IS LOST");
    font_draw(cx, cy + 14, 1.0f, RGB(200, 255, 200), FONT_CENTER, "A: YES     B: NO");
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    osSetSpeedupEnable(true);   // New 3DS: 804 MHz + L2; no effect on Old 3DS
    gfxInitDefault();
    Result rc = romfsInit();
    save_init_dirs();
    autotest_init();            // before gfx so atlas messages reach the log
    if (R_FAILED(rc)) log_printf("main: romfsInit failed 0x%08lX", (unsigned long)rc);
    if (!gfx_init()) {
        log_printf("main: gfx_init failed - exiting");
        autotest_shutdown();
        gfxExit();
        return 1;
    }
    timing_init();
    autotest_set_cmd_handler(main_cmd);

    scene_register(&scene_title);
    game_register_scenes();
    scene_set(&scene_title, NULL);
    scene_apply_pending();

    double exit_hold_start = -1.0;
    bool quit_confirm = false, need_release = false;
    while (aptMainLoop()) {
        timing_frame_start();
        autotest_frame();
        input_update();
        save_pump();   // finished background saves: their toasts / slot marks, on this thread
        if (autotest_quit_requested()) break;

        // START+SELECT held for one second = exit; mid-flight it asks first (A yes, B no).
        bool both = input_is_held(KEY_START | KEY_SELECT);
        bool asking = quit_confirm;   // B that closes the confirm must not reach the scene
        if (!both) need_release = false;
        if (quit_confirm) {
            if (input_pressed(KEY_A)) break;
            if (input_pressed(KEY_B)) {
                quit_confirm = false;
                need_release = both;   // still holding: do not re-trigger until released
            }
        } else if (both && !need_release) {
            if (exit_hold_start < 0.0) exit_hold_start = timing_seconds();
            else if (timing_seconds() - exit_hold_start >= 1.0) {
                if (!g_game.flightActive) break;
                quit_confirm = true;
                exit_hold_start = -1.0;
                need_release = true;
            }
        } else {
            exit_hold_start = -1.0;
        }

        int steps = asking || quit_confirm ? 0 : timing_steps();   // the game waits while the confirm is up
        for (int i = 0; i < steps; i++) {
            scene_update(TIMING_STEP);
            input_end_step();
            if (scene_change_pending()) break;   // don't step a scene that is leaving
        }
        timing_mark_update_done();

        gfx_frame_begin();
        timing_mark_draw_start();
        gfx_begin_top();
        scene_draw_top();
        if (quit_confirm) draw_quit_confirm(TOP_W / 2.0f, 120.0f);
        gfx_begin_bottom();
        scene_draw_bottom();
        if (quit_confirm) draw_quit_confirm(BOT_W / 2.0f, 120.0f);
        gfx_frame_end();
        timing_frame_end();

        autotest_after_frame();   // screenshots of the frame just drawn
        scene_apply_pending();
    }

    log_printf("main: exit at frame %lu", (unsigned long)timing_frame());
    scene_set(NULL, NULL);
    scene_apply_pending();      // the builder's leave queues its autosave here
    save_shutdown();            // every queued save reaches the card before exit
    autotest_shutdown();
    gfx_exit();
    romfsExit();
    gfxExit();
    return 0;
}
