// test_nethud.c - multiplayer on-screen logic (game/nethud_place.c, game/nethud_logic.c): name tag and edge
// arrow placement (clear of the HUD boxes and the craft, fade when close, 100 km cap), the HUD line rows
// (fit the panel, priorities), race notices (once per craft and body, silent at join), layout.
// flight_fmt.c comes from test_flight_hud.c in the full suite.
#include <math.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "sim/bodies.h"
#include "game/hud_layout.h"
#include "game/flight_fmt.h"
#include "game/nethud_place.c"
#include "game/nethud_logic.c"

static int box_hits_rect(const NhPlace *p, const NhRect *r) {
    return p->lx < r->x1 && p->lx + p->lw > r->x0 && p->ly < r->y1 && p->ly + p->lh > r->y0;
}

static int box_hits_circle(const NhPlace *p, const NhCircle *c) {
    float nx = c->x < p->lx ? p->lx : c->x > p->lx + p->lw ? p->lx + p->lw : c->x;
    float ny = c->y < p->ly ? p->ly : c->y > p->ly + p->lh ? p->ly + p->lh : c->y;
    return (c->x - nx) * (c->x - nx) + (c->y - ny) * (c->y - ny) < c->r * c->r;
}

TEST(nethud_fade_ramp) {
    CHECK_NEAR(nh_fade(5.0), 0.0, 1e-6);
    CHECK_NEAR(nh_fade(NH_FADE_NEAR), 0.0, 1e-6);
    CHECK_NEAR(nh_fade(50.0), 0.5, 1e-6);
    CHECK_NEAR(nh_fade(NH_FADE_FAR), 1.0, 1e-6);
    CHECK_NEAR(nh_fade(5000.0), 1.0, 1e-6);
}

TEST(nethud_tag_clear_of_craft_and_screen) {
    NhPlace p;
    NhCircle c = { 200.0f, 120.0f, 12.0f };
    nh_place(&p, 200.0f, 120.0f, 10.0f, 42.0f, 500.0, NULL, 0, &c, 0, 400.0f, 240.0f);
    CHECK(p.mode == NH_TAG);
    CHECK(p.lx >= 1.0f && p.ly >= 1.0f && p.lx + p.lw <= 399.0f && p.ly + p.lh <= 239.0f);
    CHECK(p.ly + p.lh <= 120.0f - 10.0f);   // above the craft first
    CHECK_NEAR(p.alpha, 1.0, 1e-6);
}

TEST(nethud_tag_moves_off_a_hud_box_and_the_other_craft) {
    NhPlace p;
    NhRect hud = { 150.0f, 90.0f, 250.0f, 112.0f };     // box right above the craft
    NhCircle disc = { 200.0f, 140.0f, 14.0f };          // my own craft, below
    nh_place(&p, 200.0f, 120.0f, 10.0f, 42.0f, 500.0, &hud, 1, &disc, 1, 400.0f, 240.0f);
    CHECK(p.mode == NH_TAG);
    CHECK(!box_hits_rect(&p, &hud));
    CHECK(!box_hits_circle(&p, &disc));
    CHECK(p.lx + p.lw <= 400.0f);
}

TEST(nethud_tag_fades_and_hides_when_very_close) {
    NhPlace p;
    nh_place(&p, 200.0f, 120.0f, 10.0f, 42.0f, 10.0, NULL, 0, NULL, 0, 400.0f, 240.0f);
    CHECK(p.mode == NH_NONE);
    nh_place(&p, 200.0f, 120.0f, 10.0f, 42.0f, 50.0, NULL, 0, NULL, 0, 400.0f, 240.0f);
    CHECK(p.mode == NH_TAG);
    CHECK_NEAR(p.alpha, 0.5, 1e-6);
}

TEST(nethud_arrow_on_the_edge_pointing_at_the_craft) {
    NhPlace p;
    nh_place(&p, -300.0f, 120.0f, 10.0f, 70.0f, 5000.0, NULL, 0, NULL, 0, 400.0f, 240.0f);
    CHECK(p.mode == NH_ARROW);
    CHECK_NEAR(p.ax, NH_EDGE, 0.01);
    CHECK(p.dx < -0.9f);                       // points left, the way the craft is
    CHECK(p.lx >= 1.0f && p.lx + p.lw <= 399.0f && p.ly >= 1.0f && p.ly + p.lh <= 239.0f);
    nh_place(&p, 200.0f, 900.0f, 10.0f, 70.0f, 5000.0, NULL, 0, NULL, 0, 400.0f, 240.0f);
    CHECK(p.mode == NH_ARROW);
    CHECK_NEAR(p.ay, 240.0 - (double)NH_EDGE, 0.01);
    CHECK(p.dy > 0.9f);                        // down
}

TEST(nethud_arrow_label_stays_on_the_screen_side_of_the_arrow) {
    NhPlace p;
    nh_place(&p, 200.0f, -900.0f, 10.0f, 70.0f, 5000.0, NULL, 0, NULL, 0, 400.0f, 240.0f);
    CHECK(p.mode == NH_ARROW);
    CHECK_NEAR(p.ay, NH_EDGE, 0.01);
    CHECK(p.ly > p.ay);                        // top edge: the text sits below the arrow tip
    nh_place(&p, 200.0f, 900.0f, 10.0f, 70.0f, 5000.0, NULL, 0, NULL, 0, 400.0f, 240.0f);
    CHECK(p.ly + p.lh < p.ay);                 // bottom edge: above it
}

TEST(nethud_arrow_slides_clear_of_hud_boxes) {
    NhPlace p;
    NhRect hud = { 0.0f, 80.0f, 140.0f, 170.0f };   // a box over the middle of the left edge
    nh_place(&p, -300.0f, 120.0f, 10.0f, 70.0f, 5000.0, &hud, 1, NULL, 0, 400.0f, 240.0f);
    CHECK(p.mode == NH_ARROW);
    CHECK(!box_hits_rect(&p, &hud));
    CHECK(!(p.ay > 80.0f - 6.0f && p.ay < 170.0f + 6.0f && p.ax < 140.0f));
}

TEST(nethud_arrow_straight_up_stays_below_the_message_zone) {
    NhPlace p;
    NhRect hud[3] = { { 0, 0, 122, 60 }, { 123, 0, 262, 44 }, { 262, 0, 400, 80 } };
    nh_place(&p, 200.0f, -900.0f, 10.0f, 80.0f, 5000.0, hud, 3, NULL, 0, 400.0f, 240.0f);
    CHECK(p.mode == NH_ARROW);
    CHECK_NEAR(p.ax, 200.0f, 1.0f);            // above my craft, as the other one is
    CHECK(p.ay > 44.0f && p.ay < 72.0f);
    CHECK(p.ly > p.ay);
    CHECK(p.dy < -0.99f);
}

TEST(nethud_arrow_range_is_100_km) {
    NhPlace p;
    nh_place(&p, -300.0f, 120.0f, 10.0f, 70.0f, 99000.0, NULL, 0, NULL, 0, 400.0f, 240.0f);
    CHECK(p.mode == NH_ARROW);
    nh_place(&p, -300.0f, 120.0f, 10.0f, 70.0f, 101000.0, NULL, 0, NULL, 0, 400.0f, 240.0f);
    CHECK(p.mode == NH_NONE);
}

TEST(nethud_craft_behind_a_panel_gets_an_arrow_not_a_tag) {
    NhPlace p;
    NhRect hud = { 262.0f, 3.0f, 397.0f, 47.0f };
    nh_place(&p, 300.0f, 20.0f, 6.0f, 50.0f, 2000.0, &hud, 1, NULL, 0, 400.0f, 240.0f);
    CHECK(p.mode == NH_ARROW);
    CHECK(!box_hits_rect(&p, &hud));
}

TEST(nethud_place_ignores_nan) {
    NhPlace p;
    float nan = (float)NAN;
    nh_place(&p, nan, 10.0f, 6.0f, 50.0f, 2000.0, NULL, 0, NULL, 0, 400.0f, 240.0f);
    CHECK(p.mode == NH_NONE);
}

// ---------- HUD line ----------

static int row_fits(const NhRow *r, int cells) { return (int)strlen(r->l) + (r->r[0] ? 1 : 0) + (int)strlen(r->r) <= cells; }

TEST(nethud_line_rows_fit_the_panels) {
    NhInfo in;
    NhLine ln;
    int full, i;
    memset(&in, 0, sizeof in);
    in.otherName = "ABCDEFGHIJK";   // 11 letters, the longest name
    in.warpBy = "ABCDEFGHIJK";
    in.have = 1; in.connected = 1; in.lost = 1;
    in.dist = 123456789.0; in.rel = 12345.0;
    for (full = 0; full < 2; full++) {
        int n = nh_line_build(&ln, &in, full);
        CHECK(n > 0 && n <= (full ? NH_ROWS : 2));
        // panel text width: (135 - 2 * pad) / 6 = 20 cells; map panel 132: also 20
        for (i = 0; i < n; i++) CHECK_MSG(row_fits(&ln.row[i], 20), "row %d full %d: %s | %s", i, full, ln.row[i].l, ln.row[i].r);
    }
    CHECK((HUD_NET_W - 2 * HUD_PAD) / 6 >= 20 && (MAP_NET_W - 2 * HUD_PAD) / 6 >= 20);
}

TEST(nethud_line_content_and_priorities) {
    NhInfo in;
    NhLine ln;
    memset(&in, 0, sizeof in);
    in.otherName = "ANNA"; in.warpBy = ""; in.connected = 1; in.have = 1; in.dist = 850.0; in.rel = 12.0;
    CHECK(nh_line_build(&ln, &in, 1) == 2);
    CHECK(strcmp(ln.row[0].l, "ANNA") == 0 && strcmp(ln.row[0].r, "850 m") == 0);
    CHECK(strcmp(ln.row[1].l, "REL SPEED") == 0 && strcmp(ln.row[1].r, "12 m/s") == 0);
    in.warpBy = "ANNA";
    CHECK(nh_line_build(&ln, &in, 1) == 3);
    CHECK(strcmp(ln.row[2].l, "WARP HELD BY ANNA") == 0);
    in.lost = 1;
    CHECK(nh_line_build(&ln, &in, 1) == 4);
    CHECK(strcmp(ln.row[2].l, "RECONNECTING...") == 0);
    CHECK(nh_line_build(&ln, &in, 0) == 2);      // the map: name + the worst news only
    CHECK(strcmp(ln.row[1].l, "RECONNECTING...") == 0);
    in.lost = 0;
    CHECK(nh_line_build(&ln, &in, 0) == 2 && strcmp(ln.row[1].l, "WARP BY ANNA") == 0);
    in.have = 0;
    CHECK(nh_line_build(&ln, &in, 1) >= 1 && strcmp(ln.row[0].r, "NO CRAFT") == 0);
    in.otherName = "";
    in.lost = 0; in.warpBy = "";
    CHECK(nh_line_build(&ln, &in, 1) == 0);      // nobody there, nothing wrong: no line
}

// ---------- layout ----------

typedef struct { int x, y, w, h; } LR;

static int lr_hit(LR a, LR b) { return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h; }

TEST(nethud_panel_clear_of_every_hud_panel) {
    LR net = { HUD_NET_X, HUD_NET_Y, HUD_NET_W, HUD_NET_MAXH };
    LR p[] = { { HUD_LX, HUD_ALT_Y, HUD_LW, HUD_ALT_H }, { HUD_LX, HUD_RDV_Y, HUD_LW, HUD_RDV_H },
               { HUD_AP_X, HUD_AP_Y, HUD_AP_W, HUD_AP_H }, { HUD_LX, HUD_THR_Y, HUD_LW, HUD_THR_H },
               { HUD_RX, HUD_CRAFT_Y, HUD_RW, HUD_CRAFT_H }, { HUD_RX, HUD_ORB_Y, HUD_RW, HUD_ORB_H },
               { HUD_RX, HUD_LAND_Y, HUD_RW, HUD_LAND_H }, { HUD_DIAL_X, HUD_DIAL_Y, HUD_DIAL_W, HUD_DIAL_H } };
    LR mapnet = { MAP_NET_X, MAP_NET_Y, MAP_NET_W, MAP_NET_H };
    LR mapap = { HUD_AP_X, MAP_AP_Y, HUD_AP_W, HUD_AP_H };
    int i;
    CHECK(net.x + net.w <= 400 && net.y + net.h <= 240 && mapnet.x + mapnet.w <= 400 && mapnet.y + mapnet.h <= 240);
    for (i = 0; i < (int)(sizeof p / sizeof p[0]); i++) CHECK_MSG(!lr_hit(net, p[i]), "net panel hits hud panel %d", i);
    CHECK(!lr_hit(mapnet, mapap));
}

// ---------- notices ----------

static int add_remote(World *w, int owner) {
    static Craft c;
    int i;
    c = w->crafts[w->active];
    i = world_add_craft(w, &c);
    if (i >= 0) w->crafts[i].remote = owner;
    return i;
}

static void put_orbit(World *w, int i, int body, double alt) {
    double R = g_bodies[body].radius + alt;
    tf_place(w, i, body, 1.0, alt, 0, 0.0, sqrt(g_bodies[body].gm / R));
    w->crafts[i].grounded = 0; w->crafts[i].parked = 0; w->crafts[i].onRails = 0;
}

static void put_ground(World *w, int i, int body) {
    tf_place(w, i, body, 1.0, 0.0, 1, 0.0, 0.0);
    w->crafts[i].grounded = 1; w->crafts[i].parked = 1;
}

static const char *k_names[] = { "", "STEVE", "ANNA" };

TEST(nethud_notice_orbit_once_and_silent_at_join) {
    static World w;
    static Craft bp;
    NhNotices n;
    NhNotice out[NH_NOTICE_MAX];
    int i, k;
    tf_ref2(&bp);
    tf_spawn(&w, &bp);
    nh_notices_reset(&n);
    i = add_remote(&w, 2);
    CHECK(i >= 0);
    CHECK(nh_notices_scan(&n, &w, k_names, out) == 0);          // first seen on the pad
    put_orbit(&w, i, BODY_EARTH, 300000.0);
    k = nh_notices_scan(&n, &w, k_names, out);
    CHECK(k == 1);
    CHECK(k == 1 && strcmp(out[0].text, "ANNA REACHED ORBIT") == 0 && out[0].owner == 2);
    CHECK(nh_notices_scan(&n, &w, k_names, out) == 0);          // not again
    put_ground(&w, i, BODY_EARTH);
    CHECK(nh_notices_scan(&n, &w, k_names, out) == 0);          // Earth landing: no notice
    put_orbit(&w, i, BODY_EARTH, 300000.0);
    CHECK(nh_notices_scan(&n, &w, k_names, out) == 0);          // back in orbit: still once per craft and body
    {   // a craft first met already in orbit is old news
        NhNotices m;
        nh_notices_reset(&m);
        CHECK(nh_notices_scan(&m, &w, k_names, out) == 0);
        CHECK(nh_notices_scan(&m, &w, k_names, out) == 0);
    }
}

TEST(nethud_notice_circling_inside_the_air_is_not_orbit) {
    static World w;
    static Craft bp;
    NhNotices n;
    NhNotice out[NH_NOTICE_MAX];
    int i;
    tf_ref2(&bp);
    tf_spawn(&w, &bp);
    nh_notices_reset(&n);
    i = add_remote(&w, 2);
    nh_notices_scan(&n, &w, k_names, out);
    put_orbit(&w, i, BODY_EARTH, g_bodies[BODY_EARTH].atmoHeight * 0.5);
    CHECK(nh_notices_scan(&n, &w, k_names, out) == 0);
}

TEST(nethud_notice_moon_landing_and_moon_orbit) {
    static World w;
    static Craft bp;
    NhNotices n;
    NhNotice out[NH_NOTICE_MAX];
    int i, k;
    tf_ref2(&bp);
    tf_spawn(&w, &bp);
    nh_notices_reset(&n);
    i = add_remote(&w, 2);
    nh_notices_scan(&n, &w, k_names, out);
    put_orbit(&w, i, BODY_MOON, 30000.0);
    k = nh_notices_scan(&n, &w, k_names, out);
    CHECK(k == 1 && strcmp(out[0].text, "ANNA REACHED MOON ORBIT") == 0);
    put_ground(&w, i, BODY_MOON);
    k = nh_notices_scan(&n, &w, k_names, out);
    CHECK(k == 1 && strcmp(out[0].text, "ANNA LANDED ON THE MOON") == 0);
    CHECK(nh_notices_scan(&n, &w, k_names, out) == 0);
    put_orbit(&w, i, BODY_MOON, 30000.0);
    put_ground(&w, i, BODY_MOON);
    CHECK(nh_notices_scan(&n, &w, k_names, out) == 0);          // second landing on the same body: silent
}

TEST(nethud_notice_my_own_craft_never_counts) {
    static World w;
    static Craft bp;
    NhNotices n;
    NhNotice out[NH_NOTICE_MAX];
    tf_ref2(&bp);
    tf_spawn(&w, &bp);
    nh_notices_reset(&n);
    nh_notices_scan(&n, &w, k_names, out);
    put_orbit(&w, w.active, BODY_EARTH, 300000.0);
    CHECK(nh_notices_scan(&n, &w, k_names, out) == 0);
}

TEST(nethud_nearest_remote_picks_the_closest_of_that_owner) {
    static World w;
    static Craft bp;
    int a, b;
    double d = 0.0;
    tf_ref2(&bp);
    tf_spawn(&w, &bp);
    a = add_remote(&w, 2);
    b = add_remote(&w, 2);
    w.crafts[a].pos = v2d_add(w.crafts[w.active].pos, v2d(500.0, 0.0));
    w.crafts[b].pos = v2d_add(w.crafts[w.active].pos, v2d(90.0, 0.0));
    CHECK(nh_nearest_remote(&w, w.crafts[w.active].pos, 2, &d) == b);
    CHECK_NEAR(d, 90.0, 1e-6);
    CHECK(nh_nearest_remote(&w, w.crafts[w.active].pos, 1, &d) == -1);
}
