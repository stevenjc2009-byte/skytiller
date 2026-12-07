// nethud.c - draws the other player's HUD line, name tag and edge arrow; posts the race notices.
// The decisions are in nethud_logic.c and nethud_place.c (host-tested).
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "nethud.h"
#include "nethud_logic.h"
#include "nethud_place.h"
#include "flight.h"
#include "flight_fmt.h"
#include "hud_layout.h"
#include "netgame.h"
#include "netteam.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../gfx/gfx.h"
#include "../platform/timing.h"
#include "../sim/launchsite.h"
#include "../sim/terrain.h"
#include "../ui/ui.h"

#define MAX_TAGS 8
#define MAX_RECTS 20
#define NOTICE_EVERY 15            // steps between looks at the other's craft

static NhNotices s_notices;
static int s_tick;

uint32_t nethud_color(int player) {
    switch (player) {
    case 1: return RGB(120, 235, 120);
    case 2: return RGB(255, 110, 190);
    case 3: return RGB(110, 200, 255);
    case 4: return RGB(190, 150, 255);
    default: return RGB(170, 174, 182);
    }
}

static uint32_t with_alpha(uint32_t col, float a) {
    return (col & 0x00FFFFFFu) | ((uint32_t)(a * 255.0f) << 24);
}

static void upper(char *d, int n, const char *s) {
    int i;
    for (i = 0; i < n - 1 && s[i]; i++) d[i] = s[i] >= 'a' && s[i] <= 'z' ? (char)(s[i] - 32) : s[i];
    d[i] = 0;
}

static uint32_t role_col(int role, int player) {
    switch (role) {
    case NHC_NAME: return nethud_color(player);
    case NHC_DIM: return UI_DIM;
    case NHC_WARN: return UI_ACCENT;
    case NHC_BAD: return UI_BAD;
    default: return UI_TEXT;
    }
}

// What the line needs, from the session and the world. 0 = no session.
static int gather(NetStatus *st, NhInfo *in, char *name, char *warpBy, int *other, const Craft **rc) {
    const World *w = &g_game.world;
    int me, ri, p;
    double d = 0.0, best = 0.0;
    if (!netgame_on()) return 0;
    netgame_status(st);
    me = st->player;
    *rc = NULL;
    *other = 0;
    for (p = 1; p <= NET_PLAYERS; p++) {     // the nearest one's craft; nobody flies: the first other player there
        if (p == me) continue;
        if (st->who[p].connected && !*other) *other = p;
        if (!flight_active_ok()) continue;
        ri = nh_nearest_remote(w, w->crafts[w->active].pos, p, &d);
        if (ri < 0 || (*rc && d >= best)) continue;
        *rc = &w->crafts[ri];
        best = d;
    }
    if (*rc) *other = (*rc)->remote;
    upper(name, NET_NAME_LEN, st->who[*other].name);
    warpBy[0] = 0;
    if (st->warpHeldBy && st->warpHeldBy != me && st->warpHeldBy <= NET_PLAYERS)
        upper(warpBy, NET_NAME_LEN, st->who[st->warpHeldBy].name);
    memset(in, 0, sizeof *in);
    in->otherName = name;
    in->warpBy = warpBy;
    in->lost = st->state == NS_LOST;
    in->connected = *other && st->who[*other].connected;
    if (*rc) {
        in->have = 1;
        in->dist = best;
        in->rel = v2d_len(v2d_sub((*rc)->vel, w->crafts[w->active].vel));
    }
    return 1;
}

static void draw_rows(const NhLine *ln, float x, float y, float w, float pitch, int other) {
    int i;
    for (i = 0; i < ln->n; i++) {
        const NhRow *r = &ln->row[i];
        float ry = y + 4.0f + (float)i * pitch;
        font_draw(x + (float)HUD_PAD, ry, 1.0f, role_col(r->lc, other), FONT_LEFT, r->l);
        if (r->r[0]) font_draw(x + w - (float)HUD_PAD, ry, 1.0f, role_col(r->rc, other), FONT_RIGHT, r->r);
    }
}

void nethud_step(World *w) {
    int on = netgame_on();
    launchsite_set_ground(w, on);   // online: the strip of launch sites
    if (!on) { if (s_notices.n) nh_notices_reset(&s_notices); return; }
    if (++s_tick % NOTICE_EVERY != 0) return;
    {
        NetStatus st;
        NhNotice out[NH_NOTICE_MAX];
        const char *names[NET_PLAYERS + 1];
        int i, n;
        netgame_status(&st);
        for (i = 0; i <= NET_PLAYERS; i++) names[i] = st.who[i].name;
        n = nh_notices_scan(&s_notices, w, names, out);
        for (i = 0; i < n; i++) flight_msg(out[i].text, nethud_color(out[i].owner));
    }
}

void nethud_draw_map_top(void) {
    NetStatus st;
    NhInfo in;
    NhLine ln;
    char name[NET_NAME_LEN], warpBy[NET_NAME_LEN];
    int other;
    const Craft *rc;
    if (!gather(&st, &in, name, warpBy, &other, &rc)) return;
    if (nh_line_build(&ln, &in, 0) == 0) return;
    ui_panel((float)MAP_NET_X, (float)MAP_NET_Y, (float)MAP_NET_W, (float)MAP_NET_H);
    draw_rows(&ln, (float)MAP_NET_X, (float)MAP_NET_Y - 2.0f, (float)MAP_NET_W, (float)HUD_ROW - 1.0f, other);   // clear of the frame
}

// The boxes the tag keeps out of: every panel of hud_layout.h, the message / fps zone, the warning line.
static int hud_rects(NhRect *r, int net_h) {
    int n = 0;
#define R(x, y, w, h) do { r[n].x0 = (float)(x); r[n].y0 = (float)(y); r[n].x1 = (float)((x) + (w)); r[n].y1 = (float)((y) + (h)); n++; } while (0)
    R(HUD_LX, HUD_ALT_Y, HUD_LW, HUD_ALT_H);
    R(HUD_LX, HUD_RDV_Y, HUD_LW, HUD_RDV_H);
    R(HUD_AP_X, HUD_AP_Y, HUD_AP_W, HUD_AP_H);
    R(HUD_LX, HUD_THR_Y, HUD_LW, HUD_THR_H);
    R(HUD_RX, HUD_CRAFT_Y, HUD_RW, HUD_CRAFT_H);
    R(HUD_RX, HUD_ORB_Y, HUD_RW, HUD_ORB_H);
    R(HUD_DIAL_X, HUD_DIAL_Y, HUD_DIAL_W, HUD_DIAL_H);
    R(HUD_GAP_X, 0, HUD_GAP_W, 44 + (g_game.settings.showFps ? (int)timing_overlay_h() : 0));   // fps box + messages
    R(HUD_GAP_X, HUD_WARN_Y - 2, HUD_GAP_W, 12);                                                // power warning
    if (netteam_race_h()) R(HUD_RACE_X, HUD_RACE_Y, HUD_RACE_W, HUD_RACE_H);
    if (net_h > 0) R(HUD_NET_X, HUD_NET_Y, HUD_NET_W, net_h);
#undef R
    return n;
}

static void draw_marker(const NhPlace *p, uint32_t col, const char *text) {
    float a = p->alpha;
    draw_rect(p->lx - 1.0f, p->ly - 0.5f, p->lw + 2.0f, p->lh, RGBA(5, 8, 14, (int)(a * 170.0f)));
    font_draw(p->lx + 2.0f, p->ly + 1.5f, 1.0f, with_alpha(col, a), FONT_LEFT | FONT_SHADOW, text);
    if (p->mode == NH_ARROW) {
        float px = -p->dy, py = p->dx, bx = p->ax - p->dx * 9.0f, by = p->ay - p->dy * 9.0f;
        uint32_t c = with_alpha(col, a);
        draw_tri(p->ax, p->ay, bx + px * 5.0f, by + py * 5.0f, bx - px * 5.0f, by - py * 5.0f, c);
        draw_tri(p->ax, p->ay, bx + px * 5.0f, by + py * 5.0f, bx - px * 5.0f, by - py * 5.0f, c);
    }
}

void nethud_draw_top(void) {
    NetStatus st;
    NhInfo in;
    NhLine ln;
    NhRect rects[MAX_RECTS];
    NhCircle circ[MAX_TAGS + 2];
    char name[NET_NAME_LEN], warpBy[NET_NAME_LEN];
    const World *w = &g_game.world;
    const Camera *cam = &g_fl.cam;
    const Craft *rc;
    int other, nr, nc = 0, i, shown = 0, ci = flight_cam_index(), idx[MAX_TAGS], ni = 0;
    float netH = 0.0f;
    if (!gather(&st, &in, name, warpBy, &other, &rc)) return;
    if (nh_line_build(&ln, &in, 1) > 0) {
        netH = 6.0f + 10.0f * (float)ln.n;
        ui_panel((float)HUD_NET_X, (float)HUD_NET_Y, (float)HUD_NET_W, netH);
        draw_rows(&ln, (float)HUD_NET_X, (float)HUD_NET_Y, (float)HUD_NET_W, (float)HUD_ROW, other);
    }
    netteam_draw_race();
    if (ci < 0) return;
    nr = hud_rects(rects, (int)netH);
    {   // my craft in view, then the tagged crafts
        const Craft *me = &w->crafts[ci];
        Vec2f p = camera_to_screen(cam, me->pos);
        circ[nc].x = p.x; circ[nc].y = p.y; circ[nc].r = me->halfExtent * cam->scale + 2.0f; nc++;
    }
    for (i = 0; i < WORLD_MAX_CRAFTS && ni < MAX_TAGS; i++) {
        const Craft *c = &w->crafts[i];
        Vec2f p;
        if (!c->alive || !c->remote || c->kind == CRAFT_DEBRIS || i == ci) continue;
        p = camera_to_screen(cam, c->pos);
        circ[nc].x = p.x; circ[nc].y = p.y; circ[nc].r = c->halfExtent * cam->scale + 2.0f;
        idx[ni++] = i;
        nc++;
    }
    for (i = 0; i < ni && shown < MAX_TAGS; i++) {
        const Craft *c = &w->crafts[idx[i]];
        NhPlace pl;
        char nm[NET_NAME_LEN], label[40], d[16];
        float lw;
        Vec2f p = camera_to_screen(cam, c->pos);
        double dist = v2d_len(v2d_sub(c->pos, w->crafts[ci].pos));
        upper(nm, (int)sizeof nm, c->remote >= 0 && c->remote <= NET_PLAYERS ? st.who[c->remote].name : "");
        if (!nm[0]) snprintf(nm, sizeof nm, "PLAYER %d", c->remote);
        ffmt_dist(d, (int)sizeof d, dist);
        snprintf(label, sizeof label, "%s", nm);
        lw = font_width(label, 1.0f, 0) + 6.0f;
        if (p.x < 0.0f || p.x > (float)TOP_W || p.y < 0.0f || p.y > (float)TOP_H) {   // off screen: an arrow, with the distance
            char l2[40];
            snprintf(l2, sizeof l2, "%s %s", nm, d);
            snprintf(label, sizeof label, "%s", l2);
            lw = font_width(label, 1.0f, 0) + 6.0f;
        }
        {   // every disc but this craft's own keeps the tag off
            NhCircle others[MAX_TAGS + 2];
            int k, no = 0;
            for (k = 0; k < nc; k++) {
                if (k >= 1 && idx[k - 1] == idx[i]) continue;
                others[no++] = circ[k];
            }
            nh_place(&pl, p.x, p.y, c->halfExtent * cam->scale, lw, dist, rects, nr, others, no, (float)TOP_W, (float)TOP_H);
        }
        if (pl.mode == NH_NONE) continue;
        draw_marker(&pl, nethud_color(c->remote), label);
        if (pl.mode == NH_ARROW) {   // the arrow keeps later tags off its own box
            if (nr < MAX_RECTS) {
                rects[nr].x0 = pl.lx - 2.0f; rects[nr].y0 = pl.ly - 1.0f;
                rects[nr].x1 = pl.lx + pl.lw + 2.0f; rects[nr].y1 = pl.ly + pl.lh + 1.0f;
                nr++;
            }
        }
        shown++;
    }
}
