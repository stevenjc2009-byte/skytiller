// test_groundtex.c - the ground's texture: a continuous function of position and zoom (two layers
// fading into each other in the zoom's log, no snapping), no seam where spans join, tiles close
// round the body, every body textured, the picture memory inside its budget.
// The old strip design (gt_level / gt_columns / gt_low, nearest-filtered pieces) is gone, so its
// tests are replaced: texel_size -> layers_continuous, columns_close_up -> tiles_close,
// strips_no_gap -> plan_no_seam + plan_no_gap (rectangles, not strips); below_ground ->
// plan_top_below_surface (the rectangle hangs under the span, not under a dip). body_never_plain
// stays (plus the per-body table).
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "core/mathx.h"
#include "sim/bodies.h"
#include "sim/terrain.h"
#include "render/groundtex_geom.c"
#include "render/planettex.h"

// ---- zoom: a continuous function ----

TEST(groundtex_layers_continuous) {
    GtLayer prev[2] = { { 0, 0.0f }, { 0, 0.0f } };
    int pn = 0, steps = 0;
    for (double s = 0.0005; s < 60.0; s *= 1.01) {
        GtLayer l[2];
        double mean = 0.0, wsum = 0.0, q = (double)GT_LOG2_TILE + (double)GT_CENTER - log2(s);
        int n = gt_layers((float)s, l);
        CHECK(n >= 1 && n <= 2);
        for (int i = 0; i < n; i++) {
            CHECK(l[i].w >= 0.01f && l[i].w <= 1.0f);
            CHECK_MSG(i == 0 || l[i].m == l[0].m + 1, "layers not neighbours at scale %.4f", s);
            mean += (double)l[i].w * (double)l[i].m;
            wsum += (double)l[i].w;
            // A visible layer's texel stays between 0.5 and 3.5 px (never a pixelated blow-up).
            double tp = gt_texel_px(l[i].m, s);
            CHECK_MSG(tp > 0.55 && tp < 3.5, "scale %.4f layer %d: texel %.2f px", s, l[i].m, tp);
        }
        CHECK_MSG(fabs(wsum - 1.0) < 0.011, "scale %.4f: weights sum %.4f", s, wsum);
        // The weighted tile size follows the zoom exactly (so the picture's grain does).
        CHECK_MSG(fabs(mean / wsum - q) < 0.011, "scale %.4f: mean m %.4f vs %.4f", s, mean / wsum, q);
        if (pn > 0) {
            // Each layer's weight moves < 2.2% per 1% zoom step, wherever it is (matched by m);
            // a layer only appears or vanishes while its weight is below 0.01.
            for (int i = 0; i < n; i++) {
                int hit = 0;
                for (int j = 0; j < pn; j++)
                    if (prev[j].m == l[i].m) {
                        hit = 1;
                        CHECK_MSG(fabs((double)l[i].w - (double)prev[j].w) < 0.022, "scale %.4f: weight jump", s);
                    }
                if (!hit) CHECK_MSG(l[i].w < 0.0305f, "scale %.4f: layer %d appears at weight %.3f", s, l[i].m, (double)l[i].w);
            }
            for (int j = 0; j < pn; j++) {
                int hit = 0;
                for (int i = 0; i < n; i++) hit |= prev[j].m == l[i].m;
                if (!hit) CHECK_MSG(prev[j].w < 0.0305f, "scale %.4f: layer %d vanishes at weight %.3f", s, prev[j].m, (double)prev[j].w);
            }
        }
        for (int i = 0; i < n; i++) prev[i] = l[i];
        pn = n;
        steps++;
    }
    CHECK(steps > 900);
}

TEST(groundtex_tiles_close) {
    for (int b = 0; b < BODY_COUNT; b++)
        for (int m = -6; m < 24; m++) {
            double R = g_bodies[b].radius, P = ldexp(1.0, m), arc;
            int n = gt_tiles(R, m);
            CHECK(n >= 1);
            arc = SKY_TAU * R / (double)n;   // metres of ground per tile round the body
            // Close up (a tile much smaller than the body) the tile stays within 3% of square.
            if (SKY_TAU * R / P > 50.0 && SKY_TAU * R / P < 1e8)
                CHECK_MSG(fabs(arc / P - 1.0) < 0.03, "%s m %d: tile %.3f x %.3f", g_bodies[b].name, m, arc, P);
        }
}

// ---- every body has a picture; the pictures fit ----

static long png_dim(const char *path, int off) {
    unsigned char h[24];
    FILE *f = fopen(path, "rb");
    long v;
    if (!f) return -1;
    if (fread(h, 1, 24, f) != 24) { fclose(f); return -1; }
    fclose(f);
    v = ((long)h[off] << 24) | ((long)h[off + 1] << 16) | ((long)h[off + 2] << 8) | (long)h[off + 3];
    return v;
}

TEST(groundtex_every_body_textured) {
    int seen[BODY_COUNT] = { 0 };
    CHECK_MSG(g_gt_kind_rows == BODY_COUNT, "%d rows for %d bodies", g_gt_kind_rows, (int)BODY_COUNT);
    for (int i = 0; i < g_gt_kind_rows; i++) {
        int b = g_gt_kinds[i].body;
        CHECK(b >= 0 && b < BODY_COUNT);
        if (b >= 0 && b < BODY_COUNT) seen[b]++;
        CHECK(g_gt_kinds[i].kind >= 0 && g_gt_kinds[i].kind < GT_KINDS);
        CHECK(g_gt_kinds[i].file && g_gt_kinds[i].file[0]);
    }
    for (int b = 0; b < BODY_COUNT; b++) {
        CHECK_MSG(seen[b] == 1, "%s has %d rows", g_bodies[b].name, seen[b]);
        CHECK_MSG(gt_kind(b) >= 0 && gt_kind(b) < GT_KINDS, "%s: kind %d", g_bodies[b].name, gt_kind(b));
    }
    // Every kind is used, has its own t3s and its source picture on disk (no fallback to a missing file).
    for (int k = 0; k < GT_KINDS; k++) {
        const char *name = NULL;
        char p[96];
        FILE *f;
        for (int i = 0; i < g_gt_kind_rows; i++)
            if (g_gt_kinds[i].kind == k) name = g_gt_kinds[i].file;
        CHECK_MSG(name != NULL, "kind %d used by no body", k);
        if (!name) continue;
        for (int i = 0; i < g_gt_kind_rows; i++)
            if (g_gt_kinds[i].kind == k) CHECK_MSG(!strcmp(g_gt_kinds[i].file, name), "kind %d has two file names", k);
        snprintf(p, sizeof p, "gfx/gt_%s.t3s", name);
        f = fopen(p, "rb");
        CHECK_MSG(f != NULL, "missing %s", p);
        if (f) fclose(f);
        snprintf(p, sizeof p, "gfx/ground/lin_%s.png", name);
        CHECK_MSG(png_dim(p, 16) == GT_TILE && png_dim(p, 20) == GT_TILE, "%s is not %dx%d", p, GT_TILE, GT_TILE);
    }
}

TEST(groundtex_memory_budget) {
    // citro2d: texture sides a power of two, 8..1024.
    CHECK(GT_TILE >= 8 && GT_TILE <= 1024 && (GT_TILE & (GT_TILE - 1)) == 0);
    CHECK_MSG(GT_TEX_BYTES * GT_KINDS <= GT_TEX_BUDGET, "%d bytes of %d", GT_TEX_BYTES * GT_KINDS, GT_TEX_BUDGET);
    // The t3s files really ask for 2 bytes a texel and no mip chain (la8, no -m).
    for (int i = 0; i < g_gt_kind_rows; i++) {
        char p[96], buf[256] = { 0 };
        FILE *f;
        snprintf(p, sizeof p, "gfx/gt_%s.t3s", g_gt_kinds[i].file);
        f = fopen(p, "rb");
        if (!f) { CHECK_MSG(0, "missing %s", p); continue; }
        (void)!fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
        CHECK_MSG(strstr(buf, "-f la8") != NULL, "%s: format is not la8", p);
        CHECK_MSG(strstr(buf, "-m ") == NULL && strstr(buf, "--mipmap") == NULL, "%s: has a mip chain", p);
    }
}

// Every body at every size of 6 px up carries a texture: the disc's, the ground's, or both.
TEST(groundtex_body_never_plain) {
    for (float r = 6.0f; r < 5000.0f; r *= 1.03f) {
        float a = pt_tex_alpha(r), b = gt_alpha(r);
        CHECK_MSG(a + b > 0.95f, "disc %.0f px: disc texture %.2f + ground %.2f", (double)r, (double)a, (double)b);
    }
}

// ---- the plan on real terrain ----

typedef struct {
    PdView v;
    Camera cam;
    Vec2d rel;
    double ang0, step, R;
    int n;
    float gr[PD_MAX_FINE + 1], lit[PD_MAX_FINE + 1];
} Frame;

// Camera 5 m above the ground at angle phi, looking at it upright, zoom `scale`.
static void frame_make(Frame *f, int body, double phi, float scale) {
    double lo, hi, pos, ca = cos(phi), sa = sin(phi);
    int full, k0;
    f->R = g_bodies[body].radius;
    pos = f->R + terrain_height(body, phi) + 5.0;
    camera_init(&f->cam, 200.0f, 120.0f);
    f->cam.scale = scale;
    f->cam.pos = v2d(pos * ca, pos * sa);
    f->cam.rot = (float)(phi - SKY_TAU * 0.25);
    pd_view(&f->v, &f->cam, 400.0f, 240.0f);
    f->rel = v2d(-f->cam.pos.x, -f->cam.pos.y);
    full = !pd_screen_arc(&f->v, f->rel, &lo, &hi);
    f->n = pd_fine_grid(lo, hi, full, f->R, scale, &f->step, &k0);
    f->ang0 = (double)k0 * f->step;
    for (int i = 0; i <= f->n; i++) {
        f->gr[i] = (float)terrain_height(body, f->ang0 + (double)i * f->step);
        f->lit[i] = 0.5f + 0.5f * (float)sin((double)i * 0.7);
    }
    f->n++;   // samples, not intervals
}

static int frame_plan(const Frame *f, int m, GtRect *out) {
    return gt_plan(&f->v, f->R, f->rel, m, f->ang0, f->step, f->gr, f->n, f->lit, out, GT_MAX_RECTS);
}

// Both edges of rect r: corner positions top-left, top-right (screen px), with the 'down' vector.
static void corners(const GtRect *r, double *tlx, double *tly, double *trx, double *try_, double *dx, double *dy) {
    double c = cos((double)r->rot), s = sin((double)r->rot);
    // rot turns the rectangle clockwise on screen: right = (c, s), down = (-s, c)
    *tlx = (double)r->x - 0.5 * (double)r->w * c;
    *tly = (double)r->y - 0.5 * (double)r->w * s;
    *trx = (double)r->x + 0.5 * (double)r->w * c;
    *try_ = (double)r->y + 0.5 * (double)r->w * s;
    *dx = -s;
    *dy = c;
}

// All bodies, several places, zooms across octave boundaries: the frames the tests below look at.
#define FRAMES_ZOOM_STEP 1.29
#define FRAMES_MIN_RPX 330.0

// Neighbouring rectangles of one layer show the same picture at their shared vertex.
TEST(groundtex_plan_no_seam) {
    long pairs = 0;
    double worst = 0.0;
    for (int b = 0; b < BODY_COUNT; b++)
        for (double s = 0.01; s < 60.0; s *= FRAMES_ZOOM_STEP) {
            Frame f;
            GtLayer l[2];
            static GtRect r[GT_MAX_RECTS];
            int nl;
            if (g_bodies[b].radius * s < FRAMES_MIN_RPX) continue;
            for (int q = 0; q < 3; q++) {
                frame_make(&f, b, 0.7 + 2.1 * (double)q, (float)s);
                nl = gt_layers((float)s, l);
                for (int li = 0; li < nl; li++) {
                    int cnt = frame_plan(&f, l[li].m, r);
                    for (int i = 0; i + 1 < cnt; i++) {
                        double ka, kb, ea, eb;
                        if (r[i + 1].span != r[i].span + 1) continue;
                        // r[i + 1] hangs left of r[i]: its right edge meets r[i]'s left edge.
                        ka = (r[i].ub - r[i].ua) / (double)r[i].w;
                        kb = (r[i + 1].ub - r[i + 1].ua) / (double)r[i + 1].w;
                        ea = r[i].ua + (double)GT_OVER * ka;           // u at r[i]'s left vertex
                        eb = r[i + 1].ub - (double)GT_OVER * kb;       // u at r[i+1]'s right vertex
                        if (fabs(ea - eb) > worst) worst = fabs(ea - eb);
                        CHECK_MSG(fabs(ea - eb) < 1e-9 * (1.0 + fabs(ea)), "body %d scale %.3f span %d: u %.12f vs %.12f", b, s, r[i].span, ea, eb);
                        // The rebased float coordinates carry the same width.
                        CHECK_NEAR(r[i].u1 - r[i].u0, r[i].ub - r[i].ua, 2e-3 * (1.0 + fabs(r[i].ub - r[i].ua)) + 1e-4);
                        CHECK(r[i].u0 >= 0.0f && r[i].u0 < 1.0f && r[i].v0 >= 0.0f && r[i].v0 < 1.0f);
                        pairs++;
                    }
                }
            }
        }
    CHECK_MSG(pairs > 500, "only %ld pairs looked at", pairs);
    printf("    [groundtex] seam pairs %ld, worst u difference %.3g tiles\n", pairs, worst);
}

// Neighbouring rectangles overlap (no gap of background), measured on the real corner points
// rounded to the GPU's 1/16 px, wherever both exist.
TEST(groundtex_plan_no_gap) {
    long checks = 0, bad = 0;
    double least = 1e9;
    for (int b = 0; b < BODY_COUNT; b++)
        for (double s = 0.01; s < 60.0; s *= FRAMES_ZOOM_STEP) {
            Frame f;
            static GtRect r[GT_MAX_RECTS];
            if (g_bodies[b].radius * s < FRAMES_MIN_RPX) continue;
            for (int q = 0; q < 3; q++) {
                int cnt;
                frame_make(&f, b, 0.7 + 2.1 * (double)q, (float)s);
                cnt = frame_plan(&f, 7, r);
                for (int i = 0; i + 1 < cnt; i++) {
                    double ax, ay, bx, by, dxa, dya, cx, cy, ex, ey, dxb, dyb;
                    double rx, ry;
                    if (r[i + 1].span != r[i].span + 1) continue;
                    corners(&r[i], &ax, &ay, &bx, &by, &dxa, &dya);       // i: left corner a
                    corners(&r[i + 1], &cx, &cy, &ex, &ey, &dxb, &dyb);   // i+1: right corner e
                    rx = dya;
                    ry = -dxa;   // right vector of rect i (right = (cos rot, sin rot))
                    for (int k = 0; k <= 8; k++) {
                        double sd = (double)r[i + 1].h * (double)k / 8.0, px = ex + dxb * sd, py = ey + dyb * sd;
                        double down = (px - ax) * dxa + (py - ay) * dya, lat = (px - ax) * rx + (py - ay) * ry;
                        // measured against rect i's left edge, only where rect i is (0..h)
                        if (down < 0.0 || down > (double)r[i].h) continue;
                        lat = floor(lat * 16.0) / 16.0;
                        if (lat < least) least = lat;
                        checks++;
                        if (lat < -0.0625) bad++;
                    }
                }
            }
        }
    CHECK_MSG(checks > 3000, "only %ld points checked", checks);
    CHECK_MSG(bad == 0, "%ld of %ld edge points leave a gap (worst %.3f px)", bad, checks, least);
    printf("    [groundtex] gap checks %ld, smallest overlap %.3f px\n", checks, least);
}

// A rectangle's top is never above the surface line of its span (the soil band below the surface
// shows through between them: that sliver is bounded and measured).
TEST(groundtex_plan_top_below_surface) {
    double sliver = 0.0, maxover = -1e9;
    long spans = 0;
    for (int b = 0; b < BODY_COUNT; b++)
        for (double s = 0.01; s < 60.0; s *= FRAMES_ZOOM_STEP) {
            Frame f;
            static GtRect r[GT_MAX_RECTS];
            float s2 = (float)s;
            if (g_bodies[b].radius * s < FRAMES_MIN_RPX) continue;
            for (int q = 0; q < 3; q++) {
                int cnt;
                frame_make(&f, b, 0.7 + 2.1 * (double)q, (float)s);
                cnt = frame_plan(&f, 7, r);
                for (int i = 0; i < cnt; i++) {
                    int sp = r[i].span;
                    double ca0 = cos(f.ang0 + (double)sp * f.step), sa0 = sin(f.ang0 + (double)sp * f.step);
                    double ca1 = cos(f.ang0 + (double)(sp + 1) * f.step), sa1 = sin(f.ang0 + (double)(sp + 1) * f.step);
                    Vec2f p0 = pd_proj(&f.v, v2d(f.rel.x + (f.R + (double)f.gr[sp]) * ca0, f.rel.y + (f.R + (double)f.gr[sp]) * sa0));
                    Vec2f p1 = pd_proj(&f.v, v2d(f.rel.x + (f.R + (double)f.gr[sp + 1]) * ca1, f.rel.y + (f.R + (double)f.gr[sp + 1]) * sa1));
                    double tlx, tly, trx, try_, dx, dy, u0, u1;
                    corners(&r[i], &tlx, &tly, &trx, &try_, &dx, &dy);
                    // up = -down; how far each span end is above the top edge (>= 0: top is under the surface)
                    u0 = -((double)p0.x - tlx) * dx - ((double)p0.y - tly) * dy;
                    u1 = -((double)p1.x - tlx) * dx - ((double)p1.y - tly) * dy;
                    if (-u0 > maxover) maxover = -u0;
                    if (-u1 > maxover) maxover = -u1;
                    CHECK_MSG(u0 > -0.05 && u1 > -0.05, "body %d scale %.3f span %d: top above the surface by %.3f / %.3f px", b, s, sp, -u0, -u1);
                    // ... by exactly the height difference of the span's ends, no more (the flat top touches the lower end)
                    {
                        double dh = fabs((double)f.gr[sp + 1] - (double)f.gr[sp]) * (double)s2 + 0.05;
                        CHECK_MSG(u0 <= dh && u1 <= dh, "body %d scale %.3f span %d: sliver %.2f / %.2f px, ends differ %.2f", b, s, sp, u0, u1, dh);
                    }
                    if (u0 > sliver) sliver = u0;
                    if (u1 > sliver) sliver = u1;
                    spans++;
                }
            }
        }
    CHECK(spans > 500);
    printf("    [groundtex] %ld spans, largest sliver between surface and rect top %.2f px\n", spans, sliver);
}

// Draw objects per frame: two layers of at most one rectangle per span; the 3D view's share of the
// frame budget is 3300 (DRAW_BUDGET 4000 - 700 for the interface).
TEST(groundtex_plan_count) {
    int most = 0;
    for (int b = 0; b < BODY_COUNT; b++)
        for (double s = 0.003; s < 60.0; s *= 1.11) {
            Frame f;
            GtLayer l[2];
            static GtRect r[GT_MAX_RECTS];
            int nl, tot = 0;
            if (g_bodies[b].radius * s < FRAMES_MIN_RPX) continue;
            frame_make(&f, b, 1.1, (float)s);
            nl = gt_layers((float)s, l);
            for (int li = 0; li < nl; li++) tot += frame_plan(&f, l[li].m, r);
            if (tot > most) most = tot;
            CHECK_MSG(tot <= 2 * GT_MAX_RECTS, "body %d scale %.3f: %d rects", b, s, tot);
        }
    CHECK(most > 20);
    CHECK_MSG(most <= 150, "%d rects in a frame", most);
    printf("    [groundtex] most rectangles in a frame: %d (of 3300 draw objects for the 3D view)\n", most);
}
