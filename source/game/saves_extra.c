// saves_extra.c - see saves_extra.h.
#include <3ds.h>
#include <citro2d.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../gfx/draw.h"
#include "../platform/autotest.h"
#include "../platform/log.h"
#include "../platform/save.h"
#include "../render/camera.h"
#include "../render/craftdraw.h"
#include "../render/planettex.h"
#include "../sim/bodies.h"
#include "netlobby_int.h"
#include "savename.h"
#include "saves_extra.h"
#include "savethumb.h"
#include "worldsave.h"

// Row layout (screen px): slot label, then the rocket, then the planet, then the text.
#define PIC_CX 59.0f
#define PIC_W 22.0f
#define PLANET_CX 84.0f
#define PLANET_R 8.0f

static SaveThumb s_t[WORLDSAVE_FILES];
static char *s_msg;
static size_t s_msgLen;
static int s_busy;
static char s_new[WORLD_SAVENAME_LEN];   // the name being written

static void say(const char *text) {
    if (s_msg) snprintf(s_msg, s_msgLen, "%s", text);
}

void saves_extra_bind(char *msg, size_t msgLen) {
    s_msg = msg;
    s_msgLen = msgLen;
}

void saves_extra_reset(void) { memset(s_t, 0, sizeof s_t); }

void saves_extra_forget(int slot) {
    if (slot >= 0 && slot < WORLDSAVE_FILES) memset(&s_t[slot], 0, sizeof s_t[slot]);
}

void saves_extra_read(int slot, const void *data, size_t size) {
    if (slot < 0 || slot >= WORLDSAVE_FILES) return;
    u64 t0 = svcGetSystemTick();
    int ok = savethumb_make(data, size, &s_t[slot]);
    log_printf("saves: row %d picture ok=%d parts=%d body=%d name='%s' %.1f ms", slot, ok, s_t[slot].craft.nparts,
               s_t[slot].body, s_t[slot].name, (double)(svcGetSystemTick() - t0) / (double)CPU_TICKS_PER_MSEC);
}

const char *saves_extra_name(int slot) {
    return slot >= 0 && slot < WORLDSAVE_FILES ? s_t[slot].name : "";
}

void saves_extra_draw(int slot, float y, float h) {
    if (slot < 0 || slot >= WORLDSAVE_FILES || !s_t[slot].ok) return;
    const SaveThumb *t = &s_t[slot];
    float cy = y + h * 0.5f;
    Camera cam;
    camera_init(&cam, PIC_CX, cy);
    cam.pos = v2d((double)t->cx, (double)t->cy);
    cam.scale = savethumb_scale(t, PIC_W, h - 3.0f);
    C3D_Mtx view;
    C2D_ViewSave(&view);   // widen a thin rocket about its own middle line
    C2D_ViewTranslate(PIC_CX, 0.0f);
    C2D_ViewScale(savethumb_stretch(t, cam.scale), 1.0f);
    C2D_ViewTranslate(-PIC_CX, 0.0f);
    craftdraw_craft(&cam, &t->craft, 0.0, CD_LOCAL);
    C2D_ViewRestore(&view);
    Rgb8 c = g_bodies[t->body].mapColor;
    draw_circle(PLANET_CX, cy, PLANET_R, RGB(c.r, c.g, c.b));
    planettex_draw(t->body, PLANET_CX, cy, PLANET_R, -0.7f, -0.7f, 0.0f, 1.0f);
    if (t->body == BODY_SATURN)   // its ring, so it is not just another tan ball
        draw_line(PLANET_CX - 12.0f, cy + 2.0f, PLANET_CX + 12.0f, cy - 2.0f, 2.0f, RGB(226, 208, 164));
}

static void written(bool ok, int slot) {
    s_busy = 0;
    log_printf("saves: rename slot %d '%s' written=%d", slot, s_new, ok);
    if (!ok) { say("RENAME FAILED"); return; }
    memcpy(s_t[slot].name, s_new, sizeof s_new);
    // The flight in memory came from this slot: its next SAVE keeps the new name.
    if (g_game.flightActive && !g_game.online && g_game.worldSlot == slot)
        memcpy(g_game.world.saveName, s_new, sizeof s_new);
    say(s_new[0] ? "NAME SAVED" : "NAME CLEARED");
}

static void read_done(void *data, size_t size, bool found, int slot) {
    (void)found;
    size_t n = 0;
    void *out = savename_rewrite(data, size, s_new, &n);
    char path[96];
    free(data);
    if (!out) {
        s_busy = 0;
        say("CANNOT RENAME THIS SAVE");
        return;
    }
    worldsave_path(slot, path, sizeof path);
    if (!save_write_async(path, out, n, written, slot)) {   // takes `out`
        s_busy = 0;
        say("RENAME FAILED");
    }
}

static void apply(int slot, const char *name) {
    memset(s_new, 0, sizeof s_new);
    snprintf(s_new, sizeof s_new, "%s", name);
    savename_clean(s_new, sizeof s_new);
    if (strcmp(s_new, s_t[slot].name) == 0) return;   // nothing changed: leave the file alone
    s_busy = 1;
    if (!worldsave_read_async(slot, read_done, slot)) {
        s_busy = 0;
        say("RENAME FAILED");
    }
}

void saves_extra_rename(int slot) {
    char buf[WORLD_SAVENAME_LEN];
    if (slot < 0 || slot >= WORLDSAVE_FILES || s_busy) return;
    snprintf(buf, sizeof buf, "%s", s_t[slot].name);
    // OK with an empty line takes the name away again; CANCEL changes nothing.
    if (lb_edit(buf, sizeof buf, "NAME THIS FLIGHT", WORLD_SAVENAME_LEN - 1, 1, savename_clean)) apply(slot, buf);
}

bool saves_extra_busy(void) { return s_busy != 0; }

#ifdef AUTOTEST
// "cmd save_name ROW [TEXT]": what OK on the keyboard does (scripts never open it). Row 0..10 (slots 1..9, AUTO, QUICK).
static bool save_name_cmd(const char *line) {
    int row = -1, n = 0;
    if (strncmp(line, "save_name ", 10) != 0 || sscanf(line + 10, "%d%n", &row, &n) != 1) return false;
    if (row < 0 || row >= WORLDSAVE_FILES || !s_t[row].ok || s_busy) return false;
    const char *text = line + 10 + n;
    while (*text == ' ') text++;
    apply(row, text);
    return true;
}
__attribute__((constructor)) static void save_name_hook(void) { autotest_set_cmd_handler(save_name_cmd); }
#endif
