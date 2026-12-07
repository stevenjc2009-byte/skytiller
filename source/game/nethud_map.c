// nethud_map.c - see nethud_map.h.
#include <stdio.h>
#include <string.h>
#include "nethud_map.h"
#include "nethud.h"
#include "nethud_role.h"
#include "netgame.h"
#include "game.h"
#include "../gfx/draw.h"
#include "../ui/ui.h"

#ifdef AUTOTEST
int nethud_map_test;          // mapships: names without a server (mapview_demo.c)
static int on(void) { return nethud_map_test || netgame_on(); }
#else
static int on(void) { return netgame_on(); }
#endif

static int owner_name(const Craft *c, char *out, int n) {
    NetStatus st;
    int i;
    if (!c->remote || c->remote > NET_PLAYERS || !on()) return 0;
    netgame_status(&st);
#ifdef AUTOTEST
    if (nethud_map_test) snprintf(st.who[c->remote].name, sizeof st.who[0].name, "PILOT-%d", c->remote);
#endif
    for (i = 0; i < n - 1 && st.who[c->remote].name[i]; i++) {
        char ch = st.who[c->remote].name[i];
        out[i] = ch >= 'a' && ch <= 'z' ? (char)(ch - 32) : ch;
    }
    out[i] = 0;
    if (!out[0]) snprintf(out, (size_t)n, "PLAYER %d", c->remote);
    return 1;
}

static uint32_t with_alpha(uint32_t col, int a) { return (col & 0x00FFFFFFu) | ((uint32_t)a << 24); }

// His ship, left empty while his astronaut is out: grey like CRAFT_DEBRIS, not under his name.
static int ghost(const Craft *c) { return nh_role_ghost(&g_game.world, c); }

uint32_t nethud_map_orbit_col(const Craft *c, uint32_t col) {
    if (!c->remote || !on()) return col;
    if (ghost(c)) return RGBA(96, 98, 104, 120);
    return with_alpha(nethud_color(c->remote), c->kind == CRAFT_DEBRIS ? 120 : 215);
}

uint32_t nethud_map_icon_col(const Craft *c, uint32_t col) {
    if (!c->remote || !on() || c->kind == CRAFT_DEBRIS) return col;
    if (ghost(c)) return RGB(120, 122, 128);
    return nethud_color(c->remote);
}

void nethud_map_names(const MvFrame *f) {
    const World *w = f->w;
    int i, n = 0;
    MvLabelReq req[MVL_REQ_MAX];
    uint32_t col[MVL_REQ_MAX];
    char nm[MVL_REQ_MAX][16];
    const char *sp[MVL_REQ_MAX];
    if (!on()) return;
    for (i = 0; i < WORLD_MAX_CRAFTS && n < MVL_REQ_MAX; i++) {
        const Craft *c = &w->crafts[i];
        Vec2f p;
        float up;
        if (!mv_craft_ok(w, i) || c->kind == CRAFT_DEBRIS || !owner_name(c, nm[n], (int)sizeof nm[n])) continue;
        p = camera_to_screen(&f->cam, c->pos);
        if (!mv_on_screen(p, 0.0f)) continue;
        up = c->halfExtent * f->sc + 14.0f;
        if (up < 17.0f) up = 17.0f;
        req[n].p = p;
        req[n].up = up;
        req[n].prio = MVL_PRIO_PLAYER;
        col[n] = nethud_color(c->remote);
        if (ghost(c)) {
            memcpy(nm[n], "DEBRIS", 7);
            req[n].prio = MVL_PRIO_DEBRIS;
            col[n] = RGB(120, 122, 128);
        }
        sp[n] = nm[n];
        n++;
    }
    mv_label_ships(req, n, col, sp);   // players first, then the grey DEBRIS names
}

int nethud_list_label(const Craft *c, char *out, int n, uint32_t *col) {
    char nm[16];
    if (!owner_name(c, nm, (int)sizeof nm)) return 0;
    if (ghost(c)) {
        snprintf(out, (size_t)n, "DEBRIS:%.6s", mv_upper(c->name));
        *col = UI_DIM;
        return 1;
    }
    snprintf(out, (size_t)n, "%.5s:%.7s", nm, mv_upper(c->name));
    *col = nethud_color(c->remote);
    return 1;
}
