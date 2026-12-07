// builder_site_draw.c - the top screen of the CHANGE LAUNCH SITE screen: a small Earth with the pad strip marked,
// and the five berths side by side at true scale (100 m apart, the 60 m craft budget as the slab) with the craft on
// the berth that is chosen. Original art: discs, lines, rectangles. See builder_site.h.
#include <stdio.h>
#include "builder.h"
#include "builder_site.h"
#include "ui_fit.h"
#include "game.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../render/camera.h"
#include "../render/craftdraw.h"
#include "../sim/craft.h"
#include "../ui/ui.h"

#define OCEAN RGB(32, 84, 156)
#define LAND RGB(64, 134, 76)

static void draw_earth(void) {
    const float cx = SU_EARTH_CX, cy = SU_EARTH_CY, r = SU_EARTH_R;
    draw_circle(cx, cy, r + 4.0f, RGBA(110, 170, 255, 50));   // the air
    draw_circle(cx, cy, r, OCEAN);
    draw_circle(cx - 14.0f, cy - 10.0f, 13.0f, LAND);         // land, all inside the disc
    draw_circle(cx + 16.0f, cy + 6.0f, 10.0f, LAND);
    draw_circle(cx - 4.0f, cy + 20.0f, 8.0f, LAND);
    draw_circle(cx + 6.0f, cy - 27.0f, 7.0f, LAND);
    draw_circle(cx - 22.0f, cy + 4.0f, 5.0f, RGB(210, 220, 230));   // ice and cloud
    // the pads sit straight up: a pin, three ticks and a name
    draw_line(cx, cy - r - 10.0f, cx, cy - r + 1.0f, 2.0f, UI_ACCENT);
    draw_circle(cx, cy - r - 11.0f, 3.0f, UI_ACCENT);
    draw_line(cx - 7.0f, cy - r + 1.0f, cx + 7.0f, cy - r + 1.0f, 1.0f, UI_ACCENT);
    font_draw(cx + 8.0f, cy - r - 11.0f, 1.0f, UI_ACCENT, FONT_LEFT | FONT_VCENTER, "LAUNCH SITES");
}

// A craft of the other players: a plain grey silhouette with his name above (the craft itself is not known here).
// Neighbouring berths put their names on alternate rows and a name is cut to two pitches wide, so tall crafts (a
// pitch of 20 px) no longer print their names over each other (ui_fit.h).
static void draw_other(float x, float groundY, float scale, const char *name, int berth, float pitch) {
    float h = 60.0f * scale / SU_STRIP_SCALE, w = 12.0f * scale / SU_STRIP_SCALE;
    char nm[24];
    if (h > 50.0f) h = 50.0f;
    draw_rect(x - w * 0.5f, groundY - h, w, h, RGBA(120, 126, 136, 200));
    draw_tri(x - w * 0.5f, groundY - h, x + w * 0.5f, groundY - h, x, groundY - h - w * 1.2f, RGBA(150, 156, 166, 220));
    uif_clip(nm, (int)sizeof nm, name, uif_name_letters(pitch));
    font_draw(x, groundY - h - w * 1.2f - 10.0f - UIF_STAGGER_PX * (float)uif_stagger_row(berth), 1.0f, UI_DIM, FONT_CENTER, nm);
}

void bld_site_draw_top(void) {
    const SiteUi *u = bld_site_ui();
    const SiteView *v = bld_site_view();
    const Craft *bp = &g_game.blueprint;
    SiteStrip s;
    float x0 = 0.0f, y0 = -1.5f, x1 = 0.0f, y1 = 0.0f, wide;
    char t[48];
    int b, mine = siteui_my_berth(u, v);
    if (bp->nparts) craft_bounds(bp, &x0, &y0, &x1, &y1);
    siteui_strip(bp->nparts ? y1 - y0 : 20.0f, &s);
    wide = bld_design_width();

    draw_gradient_v(0.0f, 0.0f, 400.0f, 240.0f, RGB(8, 12, 26), RGB(22, 32, 46));
    draw_earth();

    font_draw(260.0f, 12.0f, 1.0f, UI_TEXT, FONT_CENTER | FONT_BIG | FONT_SHADOW, "LAUNCH SITE");
    if (mine >= 0) {
        int slot, site = launchsite_berth_site(mine, &slot);
        if (site == LAUNCHSITE_COUNT) snprintf(t, sizeof t, "%s  SLOT %c", launchsite_name(site), slot ? 'B' : 'A');
        else snprintf(t, sizeof t, "%s", launchsite_name(site));
        font_draw(260.0f, 38.0f, 1.0f, UI_ACCENT, FONT_CENTER | FONT_BIG, t);
    } else {
        font_draw(260.0f, 38.0f, 1.0f, UI_DIM, FONT_CENTER | FONT_BIG, u->online && !v->joined ? "NOT CONNECTED" : "NO SITE YET");
    }
    if (bp->nparts) {
        snprintf(t, sizeof t, "CRAFT %.0f M WIDE  %.0f M TALL", (double)wide, (double)(y1 - y0));
        font_draw(260.0f, 66.0f, 1.0f, siteui_too_wide(wide) ? UI_BAD : UI_DIM, FONT_CENTER, t);
        if (siteui_too_wide(wide)) {
            snprintf(t, sizeof t, "THE PADS TAKE %d M: IT WILL OVERLAP", (int)LAUNCHSITE_CRAFT_WIDTH);
            font_draw(260.0f, 78.0f, 1.0f, UI_BAD, FONT_CENTER, t);
        }
    } else {
        font_draw(260.0f, 66.0f, 1.0f, UI_DIM, FONT_CENTER, "NO DESIGN YET");
    }
    font_draw(260.0f, 96.0f, 1.0f, UI_DIM, FONT_CENTER, "TAP A SITE ON THE BOTTOM SCREEN");

    // the ground, the five pad slabs (the craft budget wide, the 40 m gap between), the craft
    draw_rect(0.0f, s.groundY, 400.0f, 240.0f - s.groundY, RGB(40, 46, 54));
    draw_rect(0.0f, s.groundY, 400.0f, 1.0f, RGB(92, 98, 106));
    for (b = 0; b < SU_BERTHS; b++) {
        int st = siteui_state(u, v, b), slot, site = launchsite_berth_site(b, &slot);
        uint32_t col = st == SU_MINE ? UI_ACCENT : st == SU_TAKEN ? RGB(150, 70, 66) : RGB(96, 106, 120);
        const char *lab;
        char one[12];
        draw_rect(s.x[b] - s.slabW * 0.5f, s.groundY - 1.0f, s.slabW, 5.0f, col);
        if (site == LAUNCHSITE_COUNT) { one[0] = slot ? 'B' : 'A'; one[1] = 0; lab = one; }
        else lab = launchsite_name(site);
        font_draw(s.x[b], s.groundY + 6.0f, 1.0f, st == SU_MINE ? UI_ACCENT : UI_DIM, FONT_CENTER, lab);
        if (st == SU_TAKEN) draw_other(s.x[b], s.groundY - 1.0f, s.scale, siteui_row_name(v, b), b, s.x[1] - s.x[0]);
    }
    draw_line(s.x[3] - s.slabW * 0.5f, s.groundY + 17.0f, s.x[4] + s.slabW * 0.5f, s.groundY + 17.0f, 1.0f, UI_DIM);
    font_draw((s.x[3] + s.x[4]) * 0.5f, s.groundY + 20.0f, 1.0f, UI_DIM, FONT_CENTER, launchsite_name(LAUNCHSITE_COUNT));
    font_draw(200.0f, SU_STRIP_TOP - 14.0f, 1.0f, UI_DIM, FONT_CENTER, "100 M BETWEEN PADS");

    if (mine >= 0 && bp->nparts) {   // the craft that will launch, on its pad
        Camera cam;
        camera_init(&cam, s.x[mine], s.groundY);
        cam.scale = s.scale;
        cam.pos = v2d(0.0, (double)y0);
        craftdraw_craft(&cam, bp, 0.0, CD_LOCAL);
    }
}
