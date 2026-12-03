// test_mapedge.c - a planned burn near the edge of the map: its handles come inward so that
// every one can be touched and pulled (game/mapview_touch.h, MAP-1).
#include <math.h>
#include "t.h"
#include "../source/game/mapview_touch.h"

#define W 320.0f
#define H 240.0f

static void check_spot(Vec2f n, float top, float bottom, double *worst) {
    Vec2f q = mvg_anchor(n, top, W, bottom);
    int k, h;
    for (k = 0; k < 72; k++) {
        float a = (float)k * 0.0872665f;
        Vec2f pro = v2f(cosf(a), sinf(a)), rad = v2f(-sinf(a), cosf(a));
        if (k & 1) rad = v2f(sinf(a), -cosf(a));   // either way round
        for (h = MVG_PRO; h <= MVG_DEL; h++) {
            Vec2f d = mvg_dir(h, pro, rad), c = v2f(q.x + d.x * MVG_REST, q.y + d.y * MVG_REST);
            float room = fminf(fminf(c.x, W - c.x), fminf(c.y - top, bottom - c.y));
            if ((double)room < *worst) *worst = (double)room;
            CHECK(mvg_handle_hit(c.x - q.x, c.y - q.y, pro, rad) == h);
            if (h == MVG_DEL) continue;
            {   // pulled to the edge of the screen it still gives a strong pull
                float g = mvg_gain(c.x, c.y, d, W, H), l = 0.0f;
                while (l < 200.0f && c.x + d.x * (l + 1.0f) >= 1.0f && c.x + d.x * (l + 1.0f) <= W - 1.0f &&
                       c.y + d.y * (l + 1.0f) >= 1.0f && c.y + d.y * (l + 1.0f) <= H - 1.0f) l += 1.0f;
                CHECK_MSG(l * g >= 55.0f, "pull %.1f at (%.0f, %.0f) way (%.2f, %.2f)", (double)(l * g), (double)c.x,
                          (double)c.y, (double)d.x, (double)d.y);
            }
        }
    }
}

TEST(mapedge_every_handle_reachable) {
    static const float top[2] = { 0.0f, 26.0f }, bot = 218.0f;
    double worst = 1e9;
    int i, x, y;
    for (i = 0; i < 2; i++)
        for (x = -40; x <= 360; x += 8)
            for (y = -40; y <= 260; y += 8) check_spot(v2f((float)x, (float)y), top[i], bot, &worst);
    CHECK_MSG(worst >= (double)MVG_HIT - 0.01, "a handle is %.1f px from the edge", worst);
}

TEST(mapedge_middle_stays_put) {
    Vec2f q = mvg_anchor(v2f(160.0f, 110.0f), 26.0f, W, 218.0f);
    CHECK(q.x == 160.0f && q.y == 110.0f);
    q = mvg_anchor(v2f(2.0f, 110.0f), 0.0f, W, 218.0f);   // left edge: only to the right
    CHECK(q.x == MVG_REST + MVG_HIT && q.y == 110.0f);
    q = mvg_anchor(v2f(160.0f, 217.0f), 0.0f, W, 218.0f);   // bottom edge: only up
    CHECK(q.x == 160.0f && q.y == 218.0f - MVG_REST - MVG_HIT);
    CHECK(mvg_gain(160.0f, 120.0f, v2f(1.0f, 0.0f), W, H) == 1.0f);
    CHECK(mvg_gain(300.0f, 120.0f, v2f(1.0f, 0.0f), W, H) > 3.0f);
    CHECK(mvg_gain(300.0f, 120.0f, v2f(-1.0f, 0.0f), W, H) == 1.0f);   // away from that edge
}
