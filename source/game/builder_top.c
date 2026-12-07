// builder_top.c - builder top screen (every readout lives here; the bottom screen
// is for building): blueprint grid backdrop + the craft (left), the stats panel and part
// card on the right (builder_stats.c), toast, hint. Stages show on the bottom screen only.
#include <math.h>
#include <stdio.h>
#include "builder.h"
#include "builder_site.h"
#include "game.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../platform/timing.h"
#include "../render/craftdraw.h"
#include "../ui/ui.h"

#define AREA_CX 116.0f        // craft area centre (builder_edit.c TOP_AREA_X/W: 4..228)

// Blueprint grid lines (1 m minor, 5 m major) inside a screen rectangle.
static void grid_lines(const Camera *cam, float x0, float y0, float x1, float y1,
                       uint32_t minor, uint32_t major) {
    float s = cam->scale;
    int step = s >= 6.0f ? 1 : 5;
    Vec2d a = camera_to_world(cam, x0, y1), b = camera_to_world(cam, x1, y0);
    int i0 = (int)floor(a.x) - 1, i1 = (int)ceil(b.x) + 1;
    int j0 = (int)floor(a.y) - 1, j1 = (int)ceil(b.y) + 1;
    for (int i = i0; i <= i1; i++) {
        if (i % step) continue;
        float x = camera_to_screen(cam, v2d((double)i, 0.0)).x;
        if (x < x0 || x >= x1) continue;
        draw_rect(floorf(x), y0, 1.0f, y1 - y0, (i % 5) ? minor : major);
    }
    for (int j = j0; j <= j1; j++) {
        if (j % step) continue;
        float y = camera_to_screen(cam, v2d(0.0, (double)j)).y;
        if (y < y0 || y >= y1) continue;
        draw_rect(x0, floorf(y), x1 - x0, 1.0f, (j % 5) ? minor : major);
    }
}

// Selected part outline (accent) on any camera.
static void sel_outline(const Camera *cam) {
    if (g_bld.sel < 0 || g_bld.sel >= g_game.blueprint.nparts) return;
    float cx, cy, w, h;
    part_rect(&g_game.blueprint.parts[g_bld.sel], &cx, &cy, &w, &h);
    Vec2f p = camera_to_screen(cam, v2d((double)(cx - w * 0.5f), (double)(cy + h * 0.5f)));
    draw_rect_outline(p.x - 2.0f, p.y - 2.0f, w * cam->scale + 4.0f, h * cam->scale + 4.0f, 1.0f,
                      UI_ACCENT);
}

void bld_draw_ghost(const Camera *cam) {
    int def = g_bld.picked;
    if (def < 0 || !g_bld.ghostOn) return;
    const PartDef *d = &g_parts[def];
    int free = g_bld.gFree, okay = g_bld.gValid || free;   // free: put down loose
    uint32_t col = g_bld.gValid ? UI_GOOD : free ? UI_ACCENT : UI_BAD;
    for (int m = 0; m < 2; m++) {
        float x = m ? -g_bld.gSx : g_bld.gSx;
        int flip = m ? !g_bld.gFlip : g_bld.gFlip;
        if (m && (!g_bld.sym || !(g_bld.gValid || free > 1) || fabsf(g_bld.gSx) < 0.01f)) break;
        if (m && !(d->nodes & NODE_RADIAL)) flip = g_bld.gFlip;
        const Craft *held = bld_held();
        float gw = held ? part_w(&held->parts[0]) : d->w, gh = held ? part_h(&held->parts[0]) : d->h;
        for (int k = 1; held && k < held->nparts; k++) {   // what comes along, where it will be
            const Part *q = &held->parts[k];
            float dx = q->x - held->parts[0].x;
            craftdraw_ghost_paint(q->paint);
            craftdraw_part(cam, q->def, v2d((double)(x + (m ? -dx : dx)),
                           (double)(g_bld.gSy + q->y - held->parts[0].y)), 0.0,
                           m ? !q->flip : q->flip, okay, 110);
        }
        craftdraw_ghost_paint(held ? held->parts[0].paint : 0);
        if (d->kind == PK_SHELL && g_bld.gValid) {   // a fairing half: the size it will get (box only)
            const Craft *bp = &g_game.blueprint;
            gw = part_w(&bp->parts[g_bld.gParent]) * 0.5f;
            gh = (g_bld.gSy - (bp->parts[g_bld.gParent].y + part_h(&bp->parts[g_bld.gParent]) * 0.5f)) * 2.0f;
        } else {
            craftdraw_part(cam, def, v2d((double)x, (double)g_bld.gSy), 0.0, flip, okay, 170);
        }
        craftdraw_ghost_paint(0);
        Vec2f p = camera_to_screen(cam, v2d((double)(x - gw * 0.5f), (double)(g_bld.gSy + gh * 0.5f)));
        float w = gw * cam->scale, h = gh * cam->scale;
        draw_rect(p.x, p.y, w, h, (col & 0x00FFFFFFu) | 0x30000000u);
        draw_rect_outline(p.x - 1.0f, p.y - 1.0f, w + 2.0f, h + 2.0f, 1.0f, col);
    }
}

void bld_draw_top(void) {
    if (g_bld.modal == BM_SITE) {   // CHANGE LAUNCH SITE: the Earth, the berths and the craft on its pad
        bld_site_draw_top();
        return;
    }
    const Craft *bp = &g_game.blueprint;
    const Camera *cam = &g_bld.topCam;
    draw_gradient_v(0.0f, 0.0f, 400.0f, 240.0f, RGB(24, 34, 46), RGB(9, 12, 17));
    grid_lines(cam, 0.0f, 0.0f, 400.0f, 240.0f, RGBA(140, 180, 220, 20), RGBA(140, 180, 220, 46));
    // hangar floor under the craft
    float x0, y0, x1, y1;
    if (bp->nparts) craft_bounds(bp, &x0, &y0, &x1, &y1);
    else y0 = -1.5f;
    float fy = camera_to_screen(cam, v2d(0.0, (double)y0)).y;
    if (fy < 240.0f) {
        draw_gradient_v(0.0f, fy, 400.0f, 240.0f - fy, RGB(46, 50, 56), RGB(18, 20, 24));
        draw_rect(0.0f, fy, 400.0f, 1.0f, RGB(92, 98, 106));
    }
    if (bp->nparts) {
        int selStage = g_bld.sel >= 0 ? bp->parts[g_bld.sel].stage : -1;
        craftdraw_set_highlight(g_bld.sel, selStage);
        craftdraw_craft(cam, bp, 0.0, CD_LOCAL | (g_bld.sel >= 0 && !bld_paint_mode() ? CD_STAGEHUE : 0));
        craftdraw_set_highlight(-1, -1);
        sel_outline(cam);
        if (g_bld.marks) bld_draw_marks(cam);
    } else {
        font_draw(AREA_CX, 90.0f, 1.0f, UI_TEXT, FONT_CENTER | FONT_SHADOW, "START WITH A");
        font_draw(AREA_CX, 100.0f, 1.0f, UI_TEXT, FONT_CENTER | FONT_SHADOW, "COMMAND POD");
        font_draw(AREA_CX, 116.0f, 1.0f, UI_DIM, FONT_CENTER | FONT_SHADOW, "DRAG ONE FROM THE LIST BELOW");
    }
    bld_draw_ghost(cam);
    bld_draw_stats();
    draw_panel(AREA_CX - 56.0f, 226.0f, 112.0f, 12.0f, RGBA(10, 12, 16, 215), RGBA(255, 255, 255, 40));
    font_draw(AREA_CX, 232.0f, 1.0f, RGBA(220, 225, 232, 230), FONT_CENTER | FONT_VCENTER, "L/R ZOOM  PAD PAN");
    if (bp->nparts && g_bld.marks) bld_draw_marks_key(3.0f, 226.0f, 229.0f);
    if (g_bld.msgT > 0.0f && g_bld.msg[0]) {   // along the top: the rocket stands down by the hint
        float w = font_width(g_bld.msg, 1.0f, 0) + 12.0f;
        if (w > 216.0f) w = 216.0f;
        draw_panel(AREA_CX - w * 0.5f, 1.0f, w, 18.0f, RGBA(20, 22, 26, 240),
                   g_bld.msgBad ? UI_BAD : UI_GOOD);
        font_draw(AREA_CX, 10.0f, 1.0f, g_bld.msgBad ? UI_BAD : UI_TEXT,
                  FONT_CENTER | FONT_VCENTER, g_bld.msg);
    }
    if (g_game.settings.showFps) timing_draw_overlay(100.0f, 20.0f);
}
