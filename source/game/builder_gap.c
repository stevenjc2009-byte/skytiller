// builder_gap.c - designs in several pieces: after every edit pieces that touch are joined, and
// each piece that is not joined on shows a NOT JOINED tag. Dragging the tag moves the whole
// piece (builder_carry.c); dragging a part still moves just that part.
#include "builder.h"
#include "game.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../sim/blueprint.h"
#include "../sim/blueprint_join.h"
#include "../platform/log.h"
#include "../ui/ui.h"

#define TAG_W 48.0f
#define TAG_H 26.0f
#define TAG_TOP 28.0f     // under the zoom / menu buttons
#define TAG_LOW 184.0f    // above the UNDO / GO row
#define TAG_MAX 10

void bld_settle(void) {
    Craft *bp = &g_game.blueprint;
    int map[CRAFT_MAX_PARTS];
    blueprint_layout(bp);
    bpj_push(bp);
    int n = bpj_join(bp, map);
    if (n == 0) return;
    blueprint_layout(bp);
    if (g_bld.sel >= 0 && g_bld.sel < CRAFT_MAX_PARTS) g_bld.sel = map[g_bld.sel];
    log_printf("builder: joined %d -> %d pieces", n, bpj_pieces(bp, NULL));
}

typedef struct { int root; float x, y, px, py; } Tag;   // px,py = the piece's middle on screen

// Where the tags go: at the view edge beside their piece, never on top of each other.
static int tags(Tag *t) {
    const Craft *bp = &g_game.blueprint;
    int root[CRAFT_MAX_PARTS], n = 0, m = bpj_main(bp);
    if (bp->nparts == 0 || bpj_pieces(bp, root) < 2) return 0;
    for (int r = 0; r < bp->nparts && n < TAG_MAX; r++) {
        if (bp->parts[r].parent >= 0 || r == m) continue;
        float lo = 1e9f, hi = -1e9f, x0 = 1e9f, x1 = -1e9f;
        for (int i = 0; i < bp->nparts; i++) {
            const Part *p = &bp->parts[i];
            if (root[i] != r) continue;
            if (p->y - part_h(p) * 0.5f < lo) lo = p->y - part_h(p) * 0.5f;
            if (p->y + part_h(p) * 0.5f > hi) hi = p->y + part_h(p) * 0.5f;
            if (p->x - part_w(p) * 0.5f < x0) x0 = p->x - part_w(p) * 0.5f;
            if (p->x + part_w(p) * 0.5f > x1) x1 = p->x + part_w(p) * 0.5f;
        }
        int left = (x0 + x1) * 0.5f < -0.1f;
        Vec2f c = camera_to_screen(&g_bld.botCam, v2d((double)(left ? x0 : x1), (double)((lo + hi) * 0.5f)));
        Tag *g = &t[n];
        g->root = r;
        g->px = c.x;
        g->py = c.y;
        g->x = left ? BL_VIEW_X + 2.0f : BL_VIEW_X + BL_VIEW_W - TAG_W - 2.0f;
        g->y = c.y - TAG_H * 0.5f;
        if (g->y < TAG_TOP) g->y = TAG_TOP;
        if (g->y > TAG_LOW) g->y = TAG_LOW;
        for (int pass = 0; pass < n; pass++)
            for (int k = 0; k < n; k++)
                if (t[k].x == g->x && g->y < t[k].y + TAG_H + 2.0f && g->y + TAG_H + 2.0f > t[k].y) {
                    g->y = t[k].y + TAG_H + 2.0f;
                    if (g->y > TAG_LOW) g->y = TAG_TOP;
                }
        n++;
    }
    return n;
}

int bld_tag_hit(int tx, int ty) {
    Tag t[TAG_MAX];
    for (int k = 0, n = tags(t); k < n; k++)
        if ((float)tx >= t[k].x && (float)tx < t[k].x + TAG_W && (float)ty >= t[k].y &&
            (float)ty < t[k].y + TAG_H)
            return t[k].root;
    return -1;
}

void bld_tag_tapped(void) { bld_toast("DRAG THE TAG TO MOVE THE PIECE", 0); }

void bld_draw_tags(void) {
    Tag t[TAG_MAX];
    if (g_bld.carrying) return;
    for (int k = 0, n = tags(t); k < n; k++) {
        float x = t[k].x, y = t[k].y, mid = y + TAG_H * 0.5f;
        int left = x < BL_VIEW_X + 10.0f;
        float ex = left ? x + TAG_W : x, py = t[k].py;
        if (py > TAG_TOP && py < 212.0f && (left ? t[k].px > ex : t[k].px < ex))
            draw_line(ex, mid, t[k].px, py, 1.0f, UI_BAD);
        draw_panel(x, y, TAG_W, TAG_H, ui_touching(x, y, TAG_W, TAG_H) ? RGBA(120, 50, 40, 240)
                                                                      : RGBA(70, 26, 24, 235), UI_BAD);
        font_draw(x + TAG_W * 0.5f, y + 4.0f, 1.0f, UI_TEXT, FONT_CENTER, "NOT");
        font_draw(x + TAG_W * 0.5f, y + 15.0f, 1.0f, UI_TEXT, FONT_CENTER, "JOINED");
    }
}
