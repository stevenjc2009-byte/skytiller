// craftdraw_heatbar.c - a small heat bar on each part that is noticeably hot (heat_bar_frac > 0:
// past HEAT_BAR_MIN of its way to maxTemp). Yellow, then orange, then red, and it flashes in the last
// stretch before the part blows up. The bar stays flat on the screen (it does not turn with the
// craft) and sits on the part's centre; parts too small on screen to read a bar get none.
#include <math.h>
#include "craftdraw_heatbar.h"
#include "../sim/heat.h"
#include "../sim/simint.h"

#define BAR_H 3.0f
#define BAR_MIN_W 8.0f
#define BAR_MAX_W 26.0f
#define BAR_MIN_PART_PX 6.0f   // part's longer side on screen: smaller than this draws no bar

static uint32_t bar_colour(float f, int flash) {
    if (f > 0.9f && flash) return RGB(255, 255, 255);
    if (f < 0.6f) return RGB(255, 214, 64);
    if (f < 0.85f) return RGB(255, 150, 40);
    return RGB(255, 60, 40);
}

void cd_draw_heatbars(const CdCtx *x) {
    const Craft *c = x->c;
    int i, flash = ((int)(x->t * 6.0)) & 1;
    for (i = 0; i < c->nparts; i++) {
        const Part *p = &c->parts[i];
        float f = heat_bar_frac(p), pw, ph, side, bw;
        Vec2f s;
        if (!part_alive(p) || f <= 0.0f) continue;
        pw = part_w(p);
        ph = part_h(p);
        side = (pw > ph ? pw : ph) * x->scale;
        if (side < BAR_MIN_PART_PX) continue;
        bw = pw * x->scale * 0.8f;
        if (bw < BAR_MIN_W) bw = BAR_MIN_W;
        if (bw > BAR_MAX_W) bw = BAR_MAX_W;
        s = cd_pt(x, p->x, p->y);
        s.x = floorf(s.x - bw * 0.5f);
        s.y = floorf(s.y - BAR_H * 0.5f);
        draw_rect(s.x - 1.0f, s.y - 1.0f, bw + 2.0f, BAR_H + 2.0f, RGBA(0, 0, 0, 190));
        draw_rect(s.x, s.y, floorf(bw * f + 0.5f), BAR_H, bar_colour(f, flash));
    }
}
