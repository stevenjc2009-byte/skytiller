// nethud_map.c - see nethud_map.h.
#include <stdio.h>
#include <string.h>
#include "nethud_map.h"
#include "nethud.h"
#include "netgame.h"
#include "../gfx/draw.h"

static int owner_name(const Craft *c, char *out, int n) {
    NetStatus st;
    int i;
    if (!c->remote || c->remote > NET_PLAYERS || !netgame_on()) return 0;
    netgame_status(&st);
    for (i = 0; i < n - 1 && st.who[c->remote].name[i]; i++) {
        char ch = st.who[c->remote].name[i];
        out[i] = ch >= 'a' && ch <= 'z' ? (char)(ch - 32) : ch;
    }
    out[i] = 0;
    if (!out[0]) snprintf(out, (size_t)n, "PLAYER %d", c->remote);
    return 1;
}

static uint32_t with_alpha(uint32_t col, int a) { return (col & 0x00FFFFFFu) | ((uint32_t)a << 24); }

uint32_t nethud_map_orbit_col(const Craft *c, uint32_t col) {
    if (!c->remote || !netgame_on()) return col;
    return with_alpha(nethud_color(c->remote), c->kind == CRAFT_DEBRIS ? 120 : 215);
}

uint32_t nethud_map_icon_col(const Craft *c, uint32_t col) {
    if (!c->remote || !netgame_on() || c->kind == CRAFT_DEBRIS) return col;
    return nethud_color(c->remote);
}

void nethud_map_names(const MvFrame *f) {
    const World *w = f->w;
    int i;
    char nm[16];
    if (!netgame_on()) return;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        Vec2f p;
        float up;
        uint32_t col;
        if (!mv_craft_ok(w, i) || c->kind == CRAFT_DEBRIS || !owner_name(c, nm, (int)sizeof nm)) continue;
        p = camera_to_screen(&f->cam, c->pos);
        if (!mv_on_screen(p, 0.0f)) continue;
        up = c->halfExtent * f->sc + 14.0f;
        if (up < 17.0f) up = 17.0f;
        col = nethud_color(c->remote);
        // above first (a selected craft's own name sits there), then below, then further up
        if (!mv_label(p.x, p.y - up - (i == g_map.sel ? 9.0f : 0.0f), col, FONT_CENTER, nm) &&
            !mv_label(p.x, p.y + up - 7.0f, col, FONT_CENTER, nm))
            mv_label(p.x, p.y - up - 11.0f, col, FONT_CENTER, nm);
    }
}

int nethud_list_label(const Craft *c, char *out, int n, uint32_t *col) {
    char nm[16];
    if (!owner_name(c, nm, (int)sizeof nm)) return 0;
    snprintf(out, (size_t)n, "%.5s:%.7s", nm, mv_upper(c->name));
    *col = nethud_color(c->remote);
    return 1;
}
