// test_eva_pose.c - the astronaut's walk cycle and floating pose (render/astro_geom.c): feet on the
// ground all through the cycle, legs swing the right way for the way he walks, one cycle per stride,
// still = the plain sprite. Also writes a picture of the cycle (build/lane-e_astro.ppm) when
// build/lane-e_astro.rgba (the 19x45 sprite as raw RGBA, written by build/lane-e_dump.py) exists. Owner lane-e.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "core/vec.h"
#include "render/astro_geom.c"

#define PX_PER_M 32.0f

static const AstroShape *find(const AstroPose *p, int col, int idx) {   // idx-th shape of a colour
    int i, k = 0;
    for (i = 0; i < p->n; i++)
        if (p->s[i].col == col && !p->s[i].circle && k++ == idx) return &p->s[i];
    return NULL;
}

// Lowest point of a boot shape (a flat-capped line of thickness t), from its four corners.
static float sole_v(const AstroShape *b) {
    float dx = b->c - b->a, dy = b->d - b->b, L = sqrtf(dx * dx + dy * dy), ny = dx / L * b->t * 0.5f;
    float v[4] = { b->b + ny, b->b - ny, b->d + ny, b->d - ny }, m = v[0];
    int i;
    for (i = 1; i < 4; i++) if (v[i] > m) m = v[i];
    return m;
}

static float lowest(const AstroPose *p) {
    float m = -1e9f;
    int i;
    for (i = 0; i < p->n; i++)
        if ((p->s[i].col == ASC_BOOT || p->s[i].col == ASC_BOOT_FAR) && sole_v(&p->s[i]) > m) m = sole_v(&p->s[i]);
    return m;
}

TEST(astro_mode_picks_still_walk_or_air) {
    CHECK(astro_mode(1, 0.0f) == AS_STAND);
    CHECK(astro_mode(1, 0.05f) == AS_STAND);
    CHECK(astro_mode(1, 1.4f) == AS_WALK);
    CHECK(astro_mode(0, 0.0f) == AS_AIR);    // floating still: not standing
    CHECK(astro_mode(0, 30.0f) == AS_AIR);
}

TEST(astro_phase_is_one_cycle_per_stride_and_runs_forward) {
    double R = 6371000.0, a0 = 1.2, q = (double)ASTRO_STRIDE * 0.25 / R;
    float p0 = astro_phase(a0, R), pq = astro_phase(a0 - q, R), pb = astro_phase(a0 + q, R);
    float p2 = astro_phase(a0 - (double)ASTRO_STRIDE / R, R), d;
    // a quarter stride clockwise (his +x, angle decreasing) = a quarter cycle FORWARD; the other way back
    d = pq - p0;
    if (d < -(float)SKY_PI) d += 2.0f * (float)SKY_PI;
    CHECK_MSG(fabsf(d - 0.5f * (float)SKY_PI) < 0.01f, "a quarter stride forward moved the phase by %.4f rad", (double)d);
    d = pb - p0;
    if (d > (float)SKY_PI) d -= 2.0f * (float)SKY_PI;
    CHECK_MSG(fabsf(d + 0.5f * (float)SKY_PI) < 0.01f, "a quarter stride back moved the phase by %.4f rad", (double)d);
    d = p2 - p0;
    if (d < -(float)SKY_PI) d += 2.0f * (float)SKY_PI;
    if (d > (float)SKY_PI) d -= 2.0f * (float)SKY_PI;
    CHECK_MSG(fabsf(d) < 0.01f, "a whole stride moved the phase by %.4f rad", (double)d);
    CHECK(p0 >= 0.0f && p0 < 2.0f * (float)SKY_PI);
    CHECK(astro_phase(a0, 3.0e6) >= 0.0f && astro_phase(-5.0, 1737000.0) >= 0.0f);   // wraps, never negative
}

TEST(astro_on_ground_and_fall_ramp) {
    CHECK(astro_on_ground(1, 0, 0.7f, 0.7f));            // touching
    CHECK(astro_on_ground(0, 0, 0.9f, 0.7f));            // a downhill step: still within a hand's width
    CHECK(!astro_on_ground(0, 0, 2.0f, 0.7f));           // up in the air
    CHECK(!astro_on_ground(1, 1, 0.7f, 0.7f));           // swimming sets grounded too: not the walk cycle
    CHECK(astro_fall(0.0) == 0.0f && astro_fall(-3.0) == 0.0f && astro_fall(5.0) == 0.0f);   // none up to 3 m/s, none going up
    CHECK(fabsf(astro_fall(-6.5) - 0.5f) < 1e-5f && astro_fall(-10.0) == 1.0f && astro_fall(-300.0) == 1.0f);   // a ramp, not a jump
}

TEST(astro_walk_feet_stay_on_the_ground) {
    AstroPose p;
    int i;
    float worstLo = 0.0f, worstHi = 0.0f;
    for (i = 0; i < 72; i++) {
        float ph = (float)i * 2.0f * (float)SKY_PI / 72.0f, lo;
        astro_pose(&p, AS_WALK, ph, 0.0f);
        CHECK(p.n >= 8 && p.n <= ASTRO_MAX);
        lo = lowest(&p) - ASTRO_SPR_H;   // 0 = the sole at the bottom of the sprite
        if (lo < worstLo) worstLo = lo;
        if (lo > worstHi) worstHi = lo;
        CHECK_MSG(fabsf(lo) < 0.6f, "phase %.2f: lowest sole %.2f px off the ground line", (double)ph, (double)lo);
    }
    printf("  astro walk: lowest sole vs ground line over the cycle: %.2f .. %.2f px\n", (double)worstLo, (double)worstHi);
}

TEST(astro_walk_legs_swing_opposite_and_lift) {
    AstroPose p;
    const AstroShape *nb, *fb;
    float minTip = 1e9f;
    int i;
    astro_pose(&p, AS_WALK, 0.5f * (float)SKY_PI, 0.0f);   // near leg forward
    nb = find(&p, ASC_BOOT, 0); fb = find(&p, ASC_BOOT_FAR, 0);
    CHECK(nb && fb);
    if (!nb || !fb) return;
    CHECK_MSG(nb->c - fb->c > 5.0f, "near foot %.2f px ahead of the far one", (double)(nb->c - fb->c));
    astro_pose(&p, AS_WALK, 1.5f * (float)SKY_PI, 0.0f);   // and the other way a half cycle later
    nb = find(&p, ASC_BOOT, 0); fb = find(&p, ASC_BOOT_FAR, 0);
    CHECK(nb && fb && fb->c - nb->c > 5.0f);
    for (i = 0; i < 72; i++) {   // the swinging foot comes off the ground
        astro_pose(&p, AS_WALK, (float)i * 2.0f * (float)SKY_PI / 72.0f, 0.0f);
        nb = find(&p, ASC_BOOT, 0);
        if (nb && sole_v(nb) < minTip) minTip = sole_v(nb);
    }
    CHECK_MSG(minTip < ASTRO_SPR_H - 2.0f, "near foot never lifts (highest sole %.2f of %.0f)", (double)minTip, (double)ASTRO_SPR_H);
}

// The foot on the ground moves backwards under him at his own speed: no skating, and the right way
// round (walking right = facing right = the planted foot goes to the left).
TEST(astro_walk_planted_foot_does_not_slip) {
    AstroPose a, b;
    double step = 0.02;   // metres walked between the two poses
    float dph = (float)(2.0 * SKY_PI * step / (double)ASTRO_STRIDE), rel;
    const AstroShape *fa, *fb;
    // mid-stance, exactly: near leg at phase pi (the leg is under the hip, going backwards)
    astro_pose(&a, AS_WALK, (float)SKY_PI, 0.0f);
    astro_pose(&b, AS_WALK, (float)SKY_PI + dph, 0.0f);
    fa = find(&a, ASC_BOOT, 0); fb = find(&b, ASC_BOOT, 0);
    CHECK(fa && fb);
    if (!fa || !fb) return;
    rel = (fb->c - fa->c) / ((float)step * PX_PER_M);
    printf("  astro walk: planted foot moves %.2f of his own distance (want -1.00)\n", (double)rel);
    CHECK_MSG(rel < -0.8f && rel > -1.2f, "planted foot moved %.2f x his distance", (double)rel);
    // and it is the foot that is down there: near foot lower than the far one at that phase
    CHECK(sole_v(fa) > sole_v(find(&a, ASC_BOOT_FAR, 0)));
}

TEST(astro_air_pose_floats_and_falls) {
    AstroPose f0, f1;
    const AstroShape *g0 = NULL, *g1 = NULL;
    int i;
    astro_pose(&f0, AS_AIR, 0.0f, 0.0f);
    astro_pose(&f1, AS_AIR, 0.0f, 1.0f);
    CHECK(f0.n >= 8 && f0.n <= ASTRO_MAX && f1.n >= 8 && f1.n <= ASTRO_MAX);
    CHECK(f0.bob == 0.0f && f1.bob == 0.0f);
    for (i = 0; i < f0.n; i++) if (f0.s[i].circle && f0.s[i].col == ASC_GLOVE) g0 = &f0.s[i];
    for (i = 0; i < f1.n; i++) if (f1.s[i].circle && f1.s[i].col == ASC_GLOVE) g1 = &f1.s[i];
    CHECK(g0 && g1);
    if (g0 && g1) CHECK_MSG(g1->b < g0->b - 4.0f, "falling hand at v %.1f, floating hand at v %.1f", (double)g1->b, (double)g0->b);
    for (i = 0; i < f1.n; i++) {   // everything finite and near the figure
        const AstroShape *s = &f1.s[i];
        CHECK(isfinite(s->a) && isfinite(s->b) && isfinite(s->c) && isfinite(s->d) && s->t > 0.0f);
        CHECK(s->a > -6.0f && s->a < ASTRO_SPR_W + 6.0f && s->b > -6.0f && s->b < ASTRO_SPR_H + 6.0f);
    }
    {   // floating: feet not spread like a walk's stride, not dangling in a straight line either
        const AstroShape *nb = find(&f0, ASC_BOOT, 0), *fb = find(&f0, ASC_BOOT_FAR, 0);
        CHECK(nb && fb && fabsf(nb->c - fb->c) > 1.0f);
    }
}

TEST(astro_colours_match_the_sprites_greys) {
    uint8_t n[3], f[3], b[3], g[3];
    astro_rgb(ASC_SUIT, n); astro_rgb(ASC_SUIT_FAR, f); astro_rgb(ASC_BOOT, b); astro_rgb(ASC_GLOVE, g);
    CHECK(n[0] > f[0] && f[0] > b[0]);   // near suit lighter than the far side, boots darker than either
    CHECK(n[0] > 150 && n[0] < 240 && b[0] > 90 && b[0] < 170);
    CHECK(abs((int)n[2] - (int)n[0]) < 12 && abs((int)b[2] - (int)b[0]) < 12);   // cool grey, like the art
    CHECK(g[0] == 150 && g[1] == 154 && g[2] == 160);   // gloves: the sprite's own glove colour
}

// ---- a picture of the cycle (looked at, not asserted) ----
#define K 8           // picture px per sprite px
#define FW (26 * K)
#define FH (52 * K)
static unsigned char s_img[FH][FW * 12][3];
static unsigned char s_spr[45][19][4];

static void put(int fx, int x, int y, const unsigned char *rgb) {
    int X = fx * FW + x;
    if (x < 0 || x >= FW || y < 0 || y >= FH) return;
    s_img[y][X][0] = rgb[0]; s_img[y][X][1] = rgb[1]; s_img[y][X][2] = rgb[2];
}

static void raster(int fx, const AstroShape *s) {
    uint8_t rgb[3];
    int x, y;
    float ox = 3.5f, oy = 3.0f;   // sprite px -> frame px (frame is 26 x 52 sprite px)
    astro_rgb(s->col, rgb);
    for (y = 0; y < FH; y++)
        for (x = 0; x < FW; x++) {
            float u = ((float)x + 0.5f) / K - ox, v = ((float)y + 0.5f) / K - oy, in = 0.0f;
            if (s->circle) { float dx = u - s->a, dy = v - s->b; in = dx * dx + dy * dy <= s->t * s->t; }
            else {
                float dx = s->c - s->a, dy = s->d - s->b, L = sqrtf(dx * dx + dy * dy), t, n;
                t = ((u - s->a) * dx + (v - s->b) * dy) / L;
                n = fabsf(-(u - s->a) * dy + (v - s->b) * dx) / L;
                in = t >= 0.0f && t <= L && n <= s->t * 0.5f;
            }
            if (in > 0.0f) put(fx, x, y, rgb);
        }
}

static void sprite_rows(int fx, int v0, int v1, float bob) {
    int u, v, a, b;
    for (v = v0; v < v1; v++)
        for (u = 0; u < 19; u++) {
            if (s_spr[v][u][3] < 128) continue;
            for (b = 0; b < K; b++)
                for (a = 0; a < K; a++)
                    put(fx, (int)((3.5f + (float)u) * K) + a, (int)((3.0f + bob + (float)v) * K + 0.5f) + b, s_spr[v][u]);
        }
}

TEST(astro_pose_picture) {
    FILE *f = fopen("build/lane-e_astro.rgba", "rb");
    AstroPose p;
    int i, y, x;
    if (!f) { printf("  astro picture: build/lane-e_astro.rgba missing, skipped\n"); return; }
    CHECK(fread(s_spr, 1, sizeof s_spr, f) == sizeof s_spr);
    fclose(f);
    for (y = 0; y < FH; y++) for (x = 0; x < FW * 12; x++) { s_img[y][x][0] = 52; s_img[y][x][1] = 62; s_img[y][x][2] = 84; }
    for (x = 0; x < FW * 12; x++) for (y = (int)((3.0f + 45.0f) * K); y < FH; y++) { s_img[y][x][0] = 96; s_img[y][x][1] = 86; s_img[y][x][2] = 76; }
    sprite_rows(0, 0, 45, 0.0f);   // 0: the plain sprite, standing
    for (i = 0; i < 8; i++) {      // 1..8: a walk cycle
        int k;
        astro_pose(&p, AS_WALK, (float)i * 0.25f * (float)SKY_PI, 0.0f);
        for (k = 0; k < p.n; k++) raster(1 + i, &p.s[k]);
        sprite_rows(1 + i, 0, (int)ASTRO_CUT, p.bob);
    }
    astro_pose(&p, AS_AIR, 0.0f, 0.0f);   // 9: floating
    for (i = 0; i < p.n; i++) raster(9, &p.s[i]);
    sprite_rows(9, 0, (int)ASTRO_CUT, p.bob);
    astro_pose(&p, AS_AIR, 0.0f, 1.0f);   // 10: falling
    for (i = 0; i < p.n; i++) raster(10, &p.s[i]);
    sprite_rows(10, 0, (int)ASTRO_CUT, p.bob);
    f = fopen("build/lane-e_astro.ppm", "wb");
    CHECK(f != NULL);
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", FW * 12, FH);
    fwrite(s_img, 1, sizeof s_img, f);
    fclose(f);
}
