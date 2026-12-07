// mapview_mark.c - "look here" on the map (multiplayer): MARK arms it, the next tap on the map puts
// a ring there that every player sees on his map (flashing at first) until MARK is pressed again or the
// player leaves. A tap on a ship marks
// the ship, and the ring goes where it goes. Drags still move the view.
#include <math.h>
#include "mapview_int.h"
#include "mapview_markbtn.h"
#include "netgame.h"
#include "nethud.h"
#include "netplay.h"
#include "../core/uiopt.h"
#include "../gfx/draw.h"
#include "../platform/log.h"
#include "../ui/ui.h"

#define TAP_REACH 12.0f       // px: a tap this near a ship's icon means that ship
#define BIG_REACH 30.0f       // ... or on it, when it is drawn big
#define FLASH_MS 450          // one flash: bright, then faint
#define FLASH_ON_MS 300
#define HINT_X 8.0f           // top left, under the scale bar: clear of the planet and the orbit at the top
#define HINT_Y 24.0f
#define HINT "TAP THE MAP TO MARK"

static MvMarkBtn s_btn;   // armed / taken away; whether a mark exists comes from the net, never from here

// LEFT-HANDED puts TEAM and MARK on the left, so the hint goes right (and under the node chips).
static float hint_x(void) { return uiopt_left() ? MV_W - HINT_X - font_width(HINT, 1.0f, 0) : HINT_X; }
static float hint_y(void) { return uiopt_left() ? HINT_Y + 4.0f : HINT_Y; }

// My mark while the net shows it: 1 = there is one (age = ms since it came).
static int mine(uint32_t *age) {
    NetSync *s = netgame_sync();
    NetStatus st;
    NetMark m;
    *age = 0;
    if (!s) return 0;
    netgame_status(&st);
    return netsync_mark_get(s, st.player, &m, age);
}

int mv_mark_armed(void) { return s_btn.armed && netgame_joined(); }

void mv_mark_arm(int on) { s_btn.armed = on; }

void mv_mark_update(void) {
    uint32_t age;
    int have = mine(&age);
    mvmb_poll(&s_btn, have, age);
}

int mv_mark_lit(void) {
    uint32_t age;
    int have = mine(&age);
    return netgame_joined() && mvmb_lit(&s_btn, have);
}

void mv_mark_press(void) {
    uint32_t age;
    int have = mine(&age);
    if (mvmb_press(&s_btn, have)) {                 // gone for everybody; a full queue: hidden here only
        NetSync *s = netgame_sync();
        if (s) netsync_mark_clear(s);
        log_printf("map: mark taken away");
    }
}

// The ship under the finger, -1 = none: a fixed spot.
static int ship_at(const MvFrame *f, float x, float y) {
    float best = 1.0e9f;
    int i, hit = -1;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &f->w->crafts[i];
        float reach, d;
        Vec2f p;
        if (!mv_craft_ok(f->w, i) || c->kind == CRAFT_DEBRIS) continue;
        p = camera_to_screen(&f->cam, c->pos);
        reach = fminf(fmaxf((float)c->halfExtent * f->sc, TAP_REACH), BIG_REACH);
        d = hypotf(p.x - x, p.y - y);
        if (d <= reach && d < best) { best = d; hit = i; }
    }
    return hit;
}

void mv_mark_place(const World *w, int x, int y) {
    NetSync *s = netgame_sync();
    MvFrame f;
    NetMark m;
    if (!s) return;
    mv_frame(&f, w);
    netsync_mark_at(w, ship_at(&f, (float)x, (float)y), camera_to_world(&f.cam, (float)x, (float)y), &m);
    if (!netsync_mark(s, &m)) return;            // too soon after the last one: still armed
    log_printf("map: mark at %d,%d body=%d uid=%u", x, y, (int)m.body, (unsigned)m.uid);
    mvmb_placed(&s_btn);
}

void mv_mark_block(void) {
    if (mv_mark_armed())
        mv_label_block(hint_x() - 4.0f, hint_y() - 3.0f, hint_x() + font_width(HINT, 1.0f, 0) + 4.0f, hint_y() + 11.0f);
}

void mv_mark_draw(const MvFrame *f) {
    NetSync *s = netgame_sync();
    NetStatus st;
    NetMark m;
    uint32_t age;
    int p;
    if (!s) return;
    netgame_status(&st);
    for (p = 1; p <= NET_PLAYERS; p++) {
        uint32_t col;
        const char *name;
        Vec2f q;
        int a;
        if (!netsync_mark_get(s, p, &m, &age)) continue;
        if (p == st.player && s_btn.hidden) continue;   // taken away with the MARK button
        q = camera_to_screen(&f->cam, netsync_mark_pos(f->w, &m));
        if (!mv_on_screen(q, 12.0f)) continue;
        a = age >= NET_MARK_MS ? 210 : age % FLASH_MS < FLASH_ON_MS ? 255 : 70;   // then steady
        col = (nethud_color(p) & 0x00FFFFFFu) | ((uint32_t)a << 24);
        mv_ring((double)q.x, (double)q.y, 12.0, col);
        mv_ring((double)q.x, (double)q.y, 11.0, col);
        mv_ring((double)q.x, (double)q.y, 5.0, col);
        draw_rect(q.x - 1.5f, q.y - 1.5f, 3.0f, 3.0f, col);
        name = p == st.player ? "YOU" : netplay_name(p);
        // under the ring, else over it, else beside it: the first place no other label has
        if (!mv_label(q.x, q.y + 15.0f, nethud_color(p), FONT_CENTER, name) &&
            !mv_label(q.x, q.y - 23.0f, nethud_color(p), FONT_CENTER, name) &&
            !mv_label(q.x + 16.0f, q.y - 4.0f, nethud_color(p), FONT_LEFT, name))
            mv_label(q.x - 16.0f, q.y - 4.0f, nethud_color(p), FONT_RIGHT, name);
    }
    if (mv_mark_armed()) {
        draw_rect(hint_x() - 4.0f, hint_y() - 3.0f, font_width(HINT, 1.0f, 0) + 8.0f, 14.0f, RGBA(5, 8, 14, 220));
        font_draw(hint_x(), hint_y(), 1.0f, UI_ACCENT, FONT_SHADOW, HINT);
    }
}
