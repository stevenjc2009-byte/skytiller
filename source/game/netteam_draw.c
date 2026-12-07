// netteam_draw.c - the TEAM panel on the bottom screen: its buttons, touch and pictures (netteam.h).
#include <stdio.h>
#include <string.h>
#include "netteam_int.h"
#include "netteam_geom.h"
#include "builder_logic.h"
#include "flight.h"
#include "flight_fmt.h"
#include "netgame.h"
#include "nethud.h"
#include "netplay.h"
#include "../core/uiopt.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../net/ngwords.h"
#include "../platform/input.h"
#include "../ui/ui.h"

typedef NtgRect Rect;

static const Rect R_WARP = { 10.0f, 104.0f, 147.0f, 42.0f };
static const Rect R_HAND = { 163.0f, 104.0f, 147.0f, 42.0f };
static const Rect R_SAY = { 10.0f, 150.0f, 147.0f, 42.0f };
static const Rect R_RACE = { 163.0f, 150.0f, 147.0f, 42.0f };
static const Rect R_LEFT = { 10.0f, 136.0f, 147.0f, 42.0f };     // race page: JOIN / START
static const Rect R_RIGHT = { 163.0f, 136.0f, 147.0f, 42.0f };   // race page: LEAVE

static Rect say_rect(int i) { return ntg_say(i); }
static Rect back_rect(void) { return ntg_back(g_nt.page == NTM_SAY); }   // shares its row with TYPE... on MESSAGES

static Rect goal_rect(int i) {
    Rect r = { 10.0f + (float)(i % 2) * 153.0f, 48.0f + (float)(i / 2) * 42.0f, 147.0f, 38.0f };
    return r;
}

// LEFT-HANDED mirrors the rectangles: the two buttons of a row change places.
static float left_of(const Rect *r) { return uiopt_mx(r->x, r->w); }
static bool tap(const Rect *r) { return ui_tap(left_of(r), r->y, r->w, r->h); }

// A button with a second, smaller line.
static void button2(const Rect *r, const char *a, const char *b, int flags) {
    uint32_t col = (flags & UI_DISABLED) ? UI_DIM : (flags & UI_ON) ? UI_ACCENT : UI_TEXT;
    float x = left_of(r);
    ui_button(x, r->y, r->w, r->h, -1, NULL, flags);
    font_draw(x + r->w * 0.5f, r->y + (b ? 11.0f : r->h * 0.5f - 4.0f), 1.0f, col, FONT_CENTER, a);
    if (b) font_draw(x + r->w * 0.5f, r->y + 25.0f, 1.0f, UI_DIM, FONT_CENTER, b);
}

static int in(int mask, int p) { return mask >> (p - 1) & 1; }

static int me(void) {
    NetStatus st;
    netgame_status(&st);
    return st.player;
}

static int race_free(const NetRace *q) { return q->state == NET_RACE_NONE || q->state == NET_RACE_DONE; }

static int racing(const NetRace *q, int p) {
    return (q->state == NET_RACE_OPEN || q->state == NET_RACE_RUN) && in(q->joined, p) && !in(q->left, p) && !(q->finish[p] > 0.0);
}

static int racers(const NetRace *q) {
    int p, n = 0;
    for (p = 1; p <= NET_PLAYERS; p++) n += in(q->joined, p) && !in(q->left, p);
    return n;
}

// ---- touch ----

static void update_race(const NetRace *q) {
    int i, id = me();
    if (race_free(q)) {
        for (i = 0; i < NET_RACE_KINDS; i++) {
            Rect r = goal_rect(i);
            if (ui_tap(r.x, r.y, r.w, r.h)) { nt_race(NET_RACE_OP_OPEN, i); return; }
        }
        return;
    }
    if (racing(q, id)) {
        if (q->state == NET_RACE_OPEN && q->host == id && racers(q) > 1 && tap(&R_LEFT)) nt_race(NET_RACE_OP_START, q->kind);
        if (tap(&R_RIGHT)) nt_race(NET_RACE_OP_LEAVE, q->kind);
    } else if (q->state == NET_RACE_OPEN && tap(&R_LEFT)) {
        nt_race(NET_RACE_OP_JOIN, q->kind);
    }
}

void netteam_update(void) {
    NetSync *s = netgame_sync();
    Rect back = back_rect(), type = ntg_type();
    int i;
    if (!s) return;
    g_fl.jetTouch = 0;
    if (tap(&back)) { netteam_show(ntg_back_target(g_nt.page, netgame_joined())); return; }
    switch (g_nt.page) {
    case NTM_MAIN:
        if (nt_warp_level() && tap(&R_WARP)) netteam_warp();
        if (netsync_passenger(s) && tap(&R_HAND)) nt_hand_over();
        if (tap(&R_SAY)) netteam_show(NTM_SAY);
        else if (tap(&R_RACE)) netteam_show(NTM_RACE);
        break;
    case NTM_SAY:
        for (i = 0; i < NET_SAY_COUNT; i++) {
            Rect r = say_rect(i);
            if (nt_say_ready() && ui_tap(r.x, r.y, r.w, r.h)) { nt_say(i); return; }
        }
        if (nt_say_ready() && tap(&type)) nt_type();
        break;
    case NTM_RACE: update_race(netsync_race(s)); break;
    default: break;
    }
}

// ---- drawing ----

static void draw_main(NetSync *s) {
    NetStatus st;
    char b[40], c[40];
    int p, row = 0, pass = netsync_passenger(s), lvl = nt_warp_level();
    netgame_status(&st);
    for (p = 1; p <= NET_PLAYERS; p++) {
        float y = 32.0f + 15.0f * (float)row;
        if (!st.who[p].connected) continue;
        row++;
        snprintf(b, sizeof b, "%s", netplay_name(p));
        font_draw(16.0f, y, 1.0f, nethud_color(p), FONT_LEFT, b);
        if (p == st.player) font_draw(94.0f, y, 1.0f, UI_DIM, FONT_LEFT, "YOU");
        font_draw(118.0f, y, 1.0f, UI_TEXT, FONT_LEFT, ng_scene_words(st.who[p].scene));
        if (st.who[p].want == 255) continue;
        ffmt_warp(c, (int)sizeof c, st.who[p].want);
        font_draw(304.0f, y, 1.0f, st.who[p].want ? UI_ACCENT : UI_DIM, FONT_RIGHT, st.who[p].want ? c : "WARP 1x");
    }
    if (lvl) {
        netteam_ask_label(b, sizeof b);
        snprintf(c, sizeof c, "%s ASKS", netplay_name(g_nt.ask.player));
        button2(&R_WARP, b, c, UI_ON);
    } else {
        button2(&R_WARP, "WARP TOGETHER", "NOBODY ASKS", UI_DISABLED);
    }
    if (pass) {
        snprintf(c, sizeof c, "TO %s", netplay_name(pass));
        button2(&R_HAND, "HAND OVER", c, 0);
    } else {
        button2(&R_HAND, "HAND OVER", "NOBODY RIDES WITH YOU", UI_DISABLED);
    }
    button2(&R_SAY, "MESSAGES", NULL, 0);
    button2(&R_RACE, "RACE", NULL, race_free(netsync_race(s)) ? 0 : UI_ON);
}

static void draw_say(void) {
    Rect type = ntg_type();
    int i, fl = nt_say_ready() ? 0 : UI_DISABLED;
    for (i = 0; i < NET_SAY_COUNT; i++) {
        Rect r = say_rect(i);
        ui_button(r.x, r.y, r.w, r.h, -1, ng_say_words(i), fl);
    }
    button2(&type, "TYPE...", NULL, fl);
}

static void racer_rows(const NetRace *q, float y, float pitch, int onlyDone) {
    char t[16];
    int p;
    for (p = 1; p <= NET_PLAYERS; p++) {
        const char *w = "IN";
        if (!in(q->joined, p) || (onlyDone && !(q->finish[p] > 0.0))) continue;
        if (q->finish[p] > 0.0) {
            ng_race_clock(t, sizeof t, q->finish[p] - q->start);
            w = t;
        } else if (in(q->left, p)) w = "LEFT";
        font_draw(16.0f, y, 1.0f, nethud_color(p), FONT_LEFT, netplay_name(p));
        font_draw(200.0f, y, 1.0f, p == q->winner ? UI_GOOD : UI_TEXT, FONT_RIGHT, w);
        if (p == q->winner) font_draw(304.0f, y, 1.0f, UI_GOOD, FONT_RIGHT, "WINNER");
        y += pitch;
    }
}

static void draw_race(const NetRace *q) {
    char b[48], t[16];
    int i, id = me();
    double now = g_game.world.time;
    if (race_free(q)) {
        font_draw(160.0f, 33.0f, 1.0f, UI_TEXT, FONT_CENTER, "PICK A GOAL. THE FIRST TO REACH IT WINS.");
        for (i = 0; i < NET_RACE_KINDS; i++) {
            Rect r = goal_rect(i);
            button2(&r, ng_race_goal(i), NULL, 0);
        }
        if (q->state == NET_RACE_NONE) {
            font_draw(160.0f, 146.0f, 1.0f, UI_DIM, FONT_CENTER, "A SHIP THAT IS ALREADY IN SPACE CANNOT WIN.");
            return;
        }
        snprintf(b, sizeof b, "LAST RACE: %s%s", ng_race_goal(q->kind), q->winner ? "" : " - NOBODY WON");
        font_draw(16.0f, 138.0f, 1.0f, UI_DIM, FONT_LEFT, b);
        racer_rows(q, 150.0f, 11.0f, 1);
        return;
    }
    if (q->state == NET_RACE_OPEN) snprintf(t, sizeof t, "NOT STARTED");
    else if (now < q->start) snprintf(t, sizeof t, "GET READY");
    else ng_race_clock(t, sizeof t, now - q->start);
    font_draw(16.0f, 34.0f, 1.0f, UI_TEXT, FONT_LEFT, ng_race_goal(q->kind));
    font_draw(304.0f, 34.0f, 1.0f, UI_ACCENT, FONT_RIGHT, t);
    racer_rows(q, 52.0f, 15.0f, 0);
    if (racing(q, id)) {
        if (q->state == NET_RACE_OPEN && q->host == id)
            button2(&R_LEFT, "START", racers(q) > 1 ? NULL : "NEEDS TWO PLAYERS", racers(q) > 1 ? UI_ON : UI_DISABLED);
        else if (q->state == NET_RACE_OPEN) {
            snprintf(b, sizeof b, "WAITING FOR %s", netplay_name(q->host));
            font_draw(16.0f, 120.0f, 1.0f, UI_DIM, FONT_LEFT, b);
        }
        button2(&R_RIGHT, "LEAVE THE RACE", NULL, 0);
    } else if (q->state == NET_RACE_OPEN) {
        button2(&R_LEFT, "JOIN THE RACE", NULL, UI_ON);
    }
}

void netteam_draw(void) {
    static const char *const k_title[] = { "", "TEAM", "MESSAGES", "RACE" };
    NetSync *s = netgame_sync();
    uint32_t col;
    const char *line = netteam_line(&col);
    Rect back = back_rect();
    draw_rect(0.0f, 0.0f, 320.0f, 240.0f, RGB(16, 19, 24));
    if (!s) return;
    ui_panel(4.0f, 2.0f, 312.0f, 194.0f);
    font_draw(16.0f, 8.0f, 1.0f, UI_ACCENT, FONT_LEFT | FONT_BIG, k_title[g_nt.page]);
    if (line[0]) {
        const char *rest = NULL;
        int n = (int)strlen(line) <= NTG_LINE_MAXCH ? (int)strlen(line) : bl_wrap(line, NTG_LINE_MAXCH, &rest);
        if (!rest || !rest[0]) font_draw(306.0f, 12.0f, 1.0f, col, FONT_RIGHT, line);
        else {   // too long to sit beside the title in one row: two rows
            char row[NTG_LINE_MAXCH + 1];
            memcpy(row, line, (size_t)n);
            row[n] = 0;
            font_draw(306.0f, 8.0f, 1.0f, col, FONT_RIGHT, row);
            font_draw(306.0f, 17.0f, 1.0f, col, FONT_RIGHT, rest);
        }
    }
    if (g_nt.page == NTM_MAIN) draw_main(s);
    else if (g_nt.page == NTM_SAY) draw_say();
    else draw_race(netsync_race(s));
    ui_button(left_of(&back), back.y, back.w, back.h, -1, "BACK", 0);
}
