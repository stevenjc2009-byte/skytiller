// builder_confirm.c - see builder_confirm.h. Same look as the saves screen's DELETE
// confirm: dimmed screen, panel, YES / NO.
#include <3ds.h>

#include "builder.h"
#include "builder_confirm.h"
#include "netplay.h"
#include "worldsave.h"
#include "../core/touchgate.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../gfx/gfx.h"
#include "../platform/input.h"
#include "../platform/log.h"
#include "../ui/ui.h"

#define RC_BTN_Y 140.0f
#define RC_YES_X 30.0f
#define RC_NO_X 170.0f
#define RC_BTN_W 120.0f
#define RC_BTN_H 40.0f

static int s_open;   // builder: dialog up
static int s_yes;    // builder: YES given, the next bld_launch goes ahead

void replace_confirm_draw(void) {
    draw_rect(0, 0, BOT_W, BOT_H, RGBA(0, 0, 0, 170));
    ui_panel(10, 64, 300, 126);
    font_draw(160, 80, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG, g_game.online ? "CLEAR THE PAD?" : "REPLACE CURRENT FLIGHT?");
    font_draw(160, 106, 1.0f, UI_DIM, FONT_CENTER,
              g_game.online ? "YOUR CRAFT ON THE PAD IS REMOVED." : "IT CHANGED SINCE IT WAS LAST SAVED.");
    font_draw(160, 118, 1.0f, UI_DIM, FONT_CENTER, "A = YES   B = NO");
    ui_button(RC_YES_X, RC_BTN_Y, RC_BTN_W, RC_BTN_H, -1, "YES", 0);
    ui_button(RC_NO_X, RC_BTN_Y, RC_BTN_W, RC_BTN_H, -1, "NO", 0);
}

int replace_confirm_input(void) {
    if (input_pressed(KEY_A) || ui_tap(RC_YES_X, RC_BTN_Y, RC_BTN_W, RC_BTN_H)) return 1;
    if (input_pressed(KEY_B) || ui_tap(RC_NO_X, RC_BTN_Y, RC_BTN_W, RC_BTN_H)) return -1;
    return 0;
}

int bld_confirm_launch(void) {
    if (g_game.online && !s_yes) {   // nothing is replaced: only the pad must be free
        char msg[48];
        int r = netplay_pad(msg, (int)sizeof msg);
        if (r == NPL_PAD_MINE) {
            s_open = 1;
            log_printf("builder: launch asks to clear the pad");
        } else if (r == NPL_PAD_TAKEN) {
            bld_toast(msg, 1);
            log_printf("builder: launch refused: %s", msg);
        }
        return r == NPL_PAD_FREE;
    }
    if (s_yes || !worldsave_flight_unsaved()) {
        s_yes = 0;
        return 1;
    }
    s_open = 1;
    log_printf("builder: launch asks to replace the unsaved flight");
    return 0;
}

int bld_confirm_update(void) {
    if (!s_open) return 0;
    int a = replace_confirm_input();
    if (a != 0) {
        s_open = 0;
        log_printf("builder: replace flight %s", a > 0 ? "YES" : "NO");
    }
    if (a > 0) {
        s_yes = 1;
        bld_launch();
    }
    return 1;
}

int bld_confirm_is_open(void) { return s_open; }

void bld_confirm_draw_bottom(void) {
    bld_draw_bottom();
    if (s_open) {
        touchgate_for(bld_layers_open(), TG_CONFIRM);   // QR views sit above this dialog
        replace_confirm_draw();
    }
}
