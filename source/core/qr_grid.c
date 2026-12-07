// qr_grid.c - QR decoder, sampling stage: from three finder centres estimate the version,
// find the bottom-right alignment pattern, fit a perspective transform (homography) from
// module coordinates to the picture, sample every module (grey value at its centre, sharpened against
// its neighbours; the old 3x3 vote is the last try) and decode the grid.
#include <math.h>
#include <string.h>
#include "qr_int.h"

// u = (h0 x + h1 y + h2) / (h6 x + h7 y + 1), v = (h3 x + h4 y + h5) / (same)
static int homog_solve(const double src[4][2], const double dst[4][2], double *H) {
    double A[8][9];
    for (int i = 0; i < 4; i++) {
        double x = src[i][0], y = src[i][1], u = dst[i][0], v = dst[i][1];
        double r0[9] = { x, y, 1, 0, 0, 0, -u * x, -u * y, u };
        double r1[9] = { 0, 0, 0, x, y, 1, -v * x, -v * y, v };
        memcpy(A[2 * i], r0, sizeof r0);
        memcpy(A[2 * i + 1], r1, sizeof r1);
    }
    for (int c = 0; c < 8; c++) {   // Gaussian elimination, partial pivoting
        int p = c;
        for (int r = c + 1; r < 8; r++)
            if (fabs(A[r][c]) > fabs(A[p][c])) p = r;
        if (fabs(A[p][c]) < 1e-12) return 0;
        if (p != c)
            for (int k = 0; k < 9; k++) { double t = A[c][k]; A[c][k] = A[p][k]; A[p][k] = t; }
        for (int r = 0; r < 8; r++) {
            if (r == c) continue;
            double f = A[r][c] / A[c][c];
            for (int k = c; k < 9; k++) A[r][k] -= f * A[c][k];
        }
    }
    for (int i = 0; i < 8; i++) H[i] = A[i][8] / A[i][i];
    return 1;
}

static void homog_map(const double *H, double x, double y, double *u, double *v) {
    double w = H[6] * x + H[7] * y + 1.0;
    *u = (H[0] * x + H[1] * y + H[2]) / w;
    *v = (H[3] * x + H[4] * y + H[5]) / w;
}

static int dark(const QrBin *b, int x, int y) {
    return x >= 0 && y >= 0 && x < b->w && y < b->h && b->bin[y * b->w + x];
}

// Alignment cross-section through (x,y) along (dx,dy): light, dark centre, light, each about
// one module, with the dark ring beyond both lights. Centre offset in *mid.
static int align_cross(const QrBin *b, int x, int y, int dx, int dy, float ms, float *mid) {
    int r[2][2] = { { 0, 0 }, { 0, 0 } }, cap = (int)(ms * 2.0f) + 2;
    if (!dark(b, x, y)) return 0;
    for (int s = 0; s < 2; s++) {
        int sx = s ? dx : -dx, sy = s ? dy : -dy, px = x, py = y;
        while (dark(b, px, py) && r[s][0] < cap) { r[s][0]++; px += sx; py += sy; }
        while (!dark(b, px, py) && r[s][1] < cap) {
            if (px < 0 || py < 0 || px >= b->w || py >= b->h) return 0;
            r[s][1]++; px += sx; py += sy;
        }
        if (r[s][0] >= cap || r[s][1] >= cap || r[s][1] == 0) return 0;
    }
    float c = (float)(r[0][0] + r[1][0] - 1), lo = ms * 0.4f, hi = ms * 1.8f + 1.0f;
    if (c < lo || c > hi || (float)r[0][1] < lo * 0.7f || (float)r[1][1] < lo * 0.7f ||
        (float)r[0][1] > hi || (float)r[1][1] > hi)
        return 0;
    *mid = (float)(r[1][0] - r[0][0]) * 0.5f;
    return 1;
}

// Nearest alignment pattern to (px,py) within a few modules. 1 = found (*ax,*ay).
static int find_alignment(const QrBin *b, double px, double py, float ms, double *ax, double *ay) {
    float R = fmaxf(ms * 8.0f, 6.0f), best = R * R;
    int found = 0, x0 = (int)(px - (double)R), x1 = (int)(px + (double)R);
    for (int y = (int)(py - (double)R); y <= (int)(py + (double)R); y++)
        for (int x = x0; x <= x1; x++) {
            float m1, m2;
            if (!dark(b, x, y) || dark(b, x - 1, y)) continue;   // left edge of a dark run only
            int run = 0;
            while (dark(b, x + run, y) && run < (int)(ms * 2.0f) + 2) run++;
            int cx = x + run / 2;
            if (!align_cross(b, cx, y, 1, 0, ms, &m1)) continue;
            cx = (int)((float)cx + m1 + 0.5f);
            if (!align_cross(b, cx, y, 0, 1, ms, &m2)) continue;
            float fx = (float)cx + 0.5f, fy = (float)y + m2 + 0.5f;
            float d = (fx - (float)px) * (fx - (float)px) + (fy - (float)py) * (fy - (float)py);
            if (d < best) { best = d; *ax = fx; *ay = fy; found = 1; }
        }
    return found;
}

// Sample every module of a size x size grid through H; 3x3 points a module, majority dark.
// (Kept as the second try: the points sit ms * 0.34 px apart, which at 3 px a module reaches the module's
// edge on a blurred picture; the soft sampler below keeps them inside the module in module units.)
static void sample_binary(const QrBin *b, const double *H, int size, float ms, QrCode *q) {
    int d = (int)(ms * 0.34f);   // 3x3 points spread over the middle of the module
    q->size = size;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            double u, v;
            int n = 0;
            homog_map(H, x + 0.5, y + 0.5, &u, &v);
            int iu = (int)floor(u), iv = (int)floor(v);
            for (int j = -1; j <= 1; j++)
                for (int i = -1; i <= 1; i++) n += dark(b, iu + i * d, iv + j * d);
            q->m[y * size + x] = n >= 5;
        }
}

static float grey_at(const QrBin *b, int x, int y) {   // edge pixels repeat
    x = x < 0 ? 0 : x >= b->w ? b->w - 1 : x;
    y = y < 0 ? 0 : y >= b->h ? b->h - 1 : y;
    return (float)b->grey[y * b->w + x];
}

// Bilinear grey at the picture point (u,v) (pixel ix covers u in [ix, ix+1)).
static float grey_soft(const QrBin *b, double u, double v) {
    double gx = u - 0.5, gy = v - 0.5;
    int ix = (int)floor(gx), iy = (int)floor(gy);
    float fx = (float)(gx - ix), fy = (float)(gy - iy);
    float top = grey_at(b, ix, iy) * (1.0f - fx) + grey_at(b, ix + 1, iy) * fx;
    float bot = grey_at(b, ix, iy + 1) * (1.0f - fx) + grey_at(b, ix + 1, iy + 1) * fx;
    return top * (1.0f - fy) + bot * fy;
}

// Soft sampler: the grey value at every module centre (taken through H, read between pixels), then each module
// is sharpened against its four neighbours (blur smears a module into the next: sharp 0.5 undoes about one pixel
// of it) and compared with the binariser's local threshold plus `bias` grey levels. Needs b->grey / b->thr.
static void sample_soft(const QrBin *b, const double *H, int size, float sharp, float bias, QrCode *q) {
    static uint8_t g[QR_MAX_SIZE * QR_MAX_SIZE], t[QR_MAX_SIZE * QR_MAX_SIZE];
    int bh = (b->h + b->blk - 1) / b->blk;
    q->size = size;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            double u, v;
            homog_map(H, x + 0.5, y + 0.5, &u, &v);
            float s = grey_soft(b, u, v);
            int bx = (int)floor(u) / b->blk, by = (int)floor(v) / b->blk;
            bx = bx < 0 ? 0 : bx >= b->bw ? b->bw - 1 : bx;
            by = by < 0 ? 0 : by >= bh ? bh - 1 : by;
            g[y * size + x] = (uint8_t)(s < 0.0f ? 0.0f : s > 255.0f ? 255.0f : s + 0.5f);
            t[y * size + x] = b->thr[by * b->bw + bx];
        }
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            int n = 0, sum = 0, c = g[y * size + x];
            if (x > 0) { sum += g[y * size + x - 1]; n++; }
            if (x < size - 1) { sum += g[y * size + x + 1]; n++; }
            if (y > 0) { sum += g[(y - 1) * size + x]; n++; }
            if (y < size - 1) { sum += g[(y + 1) * size + x]; n++; }
            float v = (float)c + sharp * ((float)c - (float)sum / (float)n);
            q->m[y * size + x] = v < (float)t[y * size + x] + bias;
        }
}

static int try_version(const QrBin *b, const QrFinder *tl, const QrFinder *tr, const QrFinder *bl,
                       float ms, int ver, int align, QrCode *q, uint8_t *out, int cap,
                       int *outLen) {
    int size = qr_size(ver);
    double s = size, k = (s - 10.0) / (s - 7.0), H[8];
    double src[4][2] = { { 3.5, 3.5 }, { s - 3.5, 3.5 }, { 3.5, s - 3.5 }, { s - 3.5, s - 3.5 } };
    double x0 = tl->x, y0 = tl->y, x1 = tr->x, y1 = tr->y, x2 = bl->x, y2 = bl->y;
    double dst[4][2] = { { x0, y0 }, { x1, y1 }, { x2, y2 }, { x1 + x2 - x0, y1 + y2 - y0 } };
    if (align && ver >= 2) {   // bottom-right alignment pattern centre: module (s-6.5, s-6.5)
        double px = x0 + k * (x1 - x0) + k * (x2 - x0);
        double py = y0 + k * (y1 - y0) + k * (y2 - y0), ax = 0.0, ay = 0.0;
        if (!find_alignment(b, px, py, ms, &ax, &ay)) return -1;
        src[3][0] = src[3][1] = s - 6.5;
        dst[3][0] = ax;
        dst[3][1] = ay;
    }
    if (!homog_solve(src, dst, H)) return -1;
    // Soft sampling first, then the old point vote. Passes: sharpening strength and threshold shift (grey levels).
    static const struct { float sharp, bias; } soft[5] = { { 0.6f, 0.0f }, { 0.3f, 0.0f }, { 0.6f, -12.0f },
                                                         { 0.6f, 12.0f }, { 1.0f, 0.0f } };
    int r = -1, nsoft = b->grey && b->thr ? 5 : 0;
    for (int pass = 0; pass <= nsoft; pass++) {
        if (pass < nsoft) sample_soft(b, H, size, soft[pass].sharp, soft[pass].bias, q);
        else sample_binary(b, H, size, ms, q);
        r = qr_decode_grid(q, out, cap, outLen);
        if (r != -1) return r;   // decoded, or the version information says the size guess was wrong
    }
    return r;
}

// Try one version with the alignment pattern (else the parallelogram corner). 0 = decoded;
// *hint = the version the version-information blocks read, if they disagree.
static int try_both(const QrBin *b, const QrFinder *tl, const QrFinder *tr, const QrFinder *bl,
                    float ms, int ver, uint8_t *out, int cap, int *outLen, int *hint) {
    static QrCode q;
    for (int align = ver >= 2; align >= 0; align--) {
        int r = try_version(b, tl, tr, bl, ms, ver, align, &q, out, cap, outLen);
        if (r == 0) return 0;
        if (r == -2) *hint = q.ver;
    }
    return -1;
}

// Version information read straight from the finders' surroundings (needs no size guess):
// the 6x3 blocks sit 7..5 modules from the top-right and bottom-left finder centres.
static int read_version_near(const QrBin *b, const QrFinder *tl, const QrFinder *tr,
                             const QrFinder *bl, float tilt) {
    float lx = hypotf(tr->x - tl->x, tr->y - tl->y), ly = hypotf(bl->x - tl->x, bl->y - tl->y);
    if (lx < 1.0f || ly < 1.0f) return -1;
    float ux = (tr->x - tl->x) / lx, uy = (tr->y - tl->y) / lx;
    float vx = (bl->x - tl->x) / ly, vy = (bl->y - tl->y) / ly;
    for (int c = 0; c < 2; c++) {
        const QrFinder *f = c ? bl : tr;
        float ms = f->ms * tilt;
        int d = (int)(ms * 0.34f);
        uint32_t bits = 0;
        for (int i = 0; i < 18; i++) {
            float dx = c ? (float)(i / 3 - 3) : (float)(i % 3 - 7);
            float dy = c ? (float)(i % 3 - 7) : (float)(i / 3 - 3);
            float px = f->x + (dx * ux + dy * vx) * ms, py = f->y + (dx * uy + dy * vy) * ms;
            int ix = (int)floorf(px), iy = (int)floorf(py), n = 0;
            for (int j = -1; j <= 1; j++)
                for (int k = -1; k <= 1; k++) n += dark(b, ix + k * d, iy + j * d);
            bits |= (uint32_t)(n >= 5) << i;
        }
        int v = qr_version_decode(bits);
        if (v >= 7) return v;
    }
    return -1;
}

int qr_grid_try(const QrBin *b, const QrFinder *tl, const QrFinder *tr, const QrFinder *bl,
                uint8_t *out, int cap, int *outLen) {
    static const int steps[5] = { 0, -1, 1, -2, 2 };
    int tried[QR_MAX_VER + 1];
    // Finder run lengths are taken along the picture rows / columns: undo the code's tilt.
    float ang = atan2f(tr->y - tl->y, tr->x - tl->x);
    float tilt = fmaxf(fabsf(cosf(ang)), fabsf(sinf(ang)));
    float ms = (tl->ms + tr->ms + bl->ms) / 3.0f * tilt;
    float dim = (hypotf(tr->x - tl->x, tr->y - tl->y) + hypotf(bl->x - tl->x, bl->y - tl->y)) *
                0.5f / ms + 7.0f;
    int v0 = (int)floorf((dim - 17.0f) / 4.0f + 0.5f);
    memset(tried, 0, sizeof tried);
    int vi = read_version_near(b, tl, tr, bl, tilt), hint = 0;
    if (vi > 0) {   // the code says which version it is: believe it first
        tried[vi] = 1;
        if (try_both(b, tl, tr, bl, ms, vi, out, cap, outLen, &hint) == 0) return 0;
    }
    for (int i = 0; i < 5; i++) {
        int ver = v0 + steps[i];
        hint = 0;
        if (ver < 1 || ver > QR_MAX_VER || tried[ver]) continue;
        tried[ver] = 1;
        if (try_both(b, tl, tr, bl, ms, ver, out, cap, outLen, &hint) == 0) return 0;
        if (hint >= 1 && hint <= QR_MAX_VER && !tried[hint]) {   // the code says which it is
            tried[hint] = 1;
            if (try_both(b, tl, tr, bl, ms, hint, out, cap, outLen, &hint) == 0) return 0;
        }
    }
    return -1;
}
