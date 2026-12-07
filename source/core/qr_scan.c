// qr_scan.c - QR decoder, picture stage: local-threshold binarisation, finder pattern search
// (1:1:3:1:1 runs on rows, confirmed down the column and across again), then the best
// right-angled triples of finders go to qr_grid.c for sampling and decoding.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "qr_int.h"

#define BLK 8          // binarisation block (px)
#define MIN_CONTRAST 24
#define MAX_FINDERS 128

int qr_scan_work_size(int w, int h) {
    int bw = (w + BLK - 1) / BLK, bh = (h + BLK - 1) / BLK;
    return w * h + 3 * bw * bh;
}

// grey -> bin (1 = dark). Each block's threshold is the middle of the darkest and brightest
// pixel in the 5x5 blocks around it; a flat neighbourhood (no edge) uses the picture-wide
// threshold, so plain paper or screen glare does not turn into speckle. 0 = no contrast at all.
static int binarise(const uint8_t *g, int w, int h, uint8_t *bin, uint8_t *bmin, uint8_t *bmax,
                    uint8_t *thr) {
    int bw = (w + BLK - 1) / BLK, bh = (h + BLK - 1) / BLK;
    long sum = 0, nsum = 0;
    int hist[256], minc = MIN_CONTRAST, acc = 0;
    memset(hist, 0, sizeof hist);
    for (int by = 0; by < bh; by++)
        for (int bx = 0; bx < bw; bx++) {
            int lo = 255, hi = 0;
            for (int y = by * BLK; y < by * BLK + BLK && y < h; y++)
                for (int x = bx * BLK; x < bx * BLK + BLK && x < w; x++) {
                    int v = g[y * w + x];
                    if (v < lo) lo = v;
                    if (v > hi) hi = v;
                }
            bmin[by * bw + bx] = (uint8_t)lo;
            bmax[by * bw + bx] = (uint8_t)hi;
            hist[hi - lo]++;
        }
    // Edge contrast = the 90th percentile block range; sensor noise in a flat area spans
    // well under half of that, so below half counts as flat.
    for (int r = 255; r >= 0; r--)
        if ((acc += hist[r]) * 10 >= bw * bh) { minc = r / 2 > minc ? r / 2 : minc; break; }
    for (int i = 0; i < bw * bh; i++)
        if (bmax[i] - bmin[i] >= minc) { sum += (bmin[i] + bmax[i]) / 2; nsum++; }
    if (nsum == 0) return 0;
    int global = (int)(sum / nsum);
    for (int by = 0; by < bh; by++)
        for (int bx = 0; bx < bw; bx++) {
            int lo = 255, hi = 0;
            for (int j = by - 2; j <= by + 2; j++)
                for (int i = bx - 2; i <= bx + 2; i++) {
                    if (i < 0 || j < 0 || i >= bw || j >= bh) continue;
                    if (bmin[j * bw + i] < lo) lo = bmin[j * bw + i];
                    if (bmax[j * bw + i] > hi) hi = bmax[j * bw + i];
                }
            thr[by * bw + bx] = (uint8_t)(hi - lo >= minc ? (lo + hi) / 2 : global);
        }
    for (int y = 0; y < h; y++) {
        const uint8_t *t = thr + (y / BLK) * bw;
        for (int x = 0; x < w; x++) bin[y * w + x] = g[y * w + x] < t[x / BLK];
    }
    return 1;
}

// Do five run lengths look like a finder cross-section (1:1:3:1:1)?
static int finder_ratio(const int *c) {
    int total = c[0] + c[1] + c[2] + c[3] + c[4];
    if (total < 7) return 0;
    float u = (float)total / 7.0f, tol = u * 0.6f;
    return fabsf((float)c[0] - u) < tol && fabsf((float)c[1] - u) < tol &&
           fabsf((float)c[3] - u) < tol && fabsf((float)c[4] - u) < tol &&
           fabsf((float)c[2] - 3.0f * u) < 2.5f * tol;
}

// Run lengths through (x,y) along (dx,dy): the dark centre run, the light ring, the dark ring,
// each way; outer runs stop at `cap`. Writes c[5] and the centre's mid position along the
// line (offset from x,y). 0 if (x,y) is not dark or a run is missing.
static int cross(const uint8_t *bin, int w, int h, int x, int y, int dx, int dy, int cap, int *c,
                 float *mid) {
    int a[3] = { 0, 0, 0 }, b[3] = { 0, 0, 0 };
    if (!bin[y * w + x]) return 0;
    for (int s = 0; s < 2; s++) {
        int *r = s ? b : a, sx = s ? dx : -dx, sy = s ? dy : -dy, px = x, py = y;
        for (int k = 0; k < 3; k++) {
            int want = k != 1;   // dark, light, dark
            while (px >= 0 && py >= 0 && px < w && py < h && bin[py * w + px] == want &&
                   (k == 0 || r[k] < cap)) {
                r[k]++;
                px += sx;
                py += sy;
            }
            if (r[k] == 0 || (k > 0 && r[k] >= cap)) return 0;
        }
    }
    c[0] = a[2]; c[1] = a[1]; c[2] = a[0] + b[0] - 1; c[3] = b[1]; c[4] = b[2];
    *mid = (float)(b[0] - a[0]) * 0.5f;
    return finder_ratio(c);
}

static int s_nf;
static QrFinder s_f[MAX_FINDERS];

// Confirm a row hit at (cx, y): down the column, then across again at the refined row.
static void confirm(const uint8_t *bin, int w, int h, float cx, int y, int total) {
    int c[5], tv, th;
    float mid;
    int x = (int)cx;
    if (!cross(bin, w, h, x, y, 0, 1, total * 2, c, &mid)) return;
    tv = c[0] + c[1] + c[2] + c[3] + c[4];
    if (tv * 2 < total || tv > total * 2) return;
    int yy = (int)((float)y + mid + 0.5f);
    if (yy < 0 || yy >= h || !cross(bin, w, h, x, yy, 1, 0, total * 2, c, &mid)) return;
    th = c[0] + c[1] + c[2] + c[3] + c[4];
    float fx = (float)x + mid + 0.5f, fy = (float)yy + 0.5f, ms = (float)(tv + th) / 14.0f;
    for (int i = 0; i < s_nf; i++) {   // same finder seen on another row: merge
        QrFinder *f = &s_f[i];
        float d = hypotf(f->x - fx, f->y - fy);
        if (d < f->ms * 2.0f && ms < f->ms * 1.6f && ms * 1.6f > f->ms) {
            f->x = (f->x * (float)f->n + fx) / (float)(f->n + 1);
            f->y = (f->y * (float)f->n + fy) / (float)(f->n + 1);
            f->ms = (f->ms * (float)f->n + ms) / (float)(f->n + 1);
            f->n++;
            return;
        }
    }
    if (s_nf == MAX_FINDERS) {   // full: drop one-row hits the scan has long passed (speckle)
        int k = 0;
        for (int i = 0; i < s_nf; i++)
            if (s_f[i].n > 1 || s_f[i].y + s_f[i].ms * 4.0f > (float)y) s_f[k++] = s_f[i];
        s_nf = k;
    }
    if (s_nf < MAX_FINDERS) s_f[s_nf++] = (QrFinder){ fx, fy, ms, 1 };
}

static void find_finders(const uint8_t *bin, int w, int h) {
    s_nf = 0;
    for (int y = 0; y < h; y++) {
        const uint8_t *row = bin + y * w;
        int c[5] = { 0, 0, 0, 0, 0 }, n = 0, x = 0;
        // runs as they end; c[] holds the last five, the newest at c[4]
        while (x < w) {
            int col = row[x], len = 0;
            while (x < w && row[x] == col) { x++; len++; }
            memmove(c, c + 1, 4 * sizeof c[0]);
            c[4] = len;
            n++;
            if (col == 1 && n >= 5 && finder_ratio(c)) {
                int total = c[0] + c[1] + c[2] + c[3] + c[4];
                confirm(bin, w, h, (float)(x - c[4] - c[3]) - (float)c[2] * 0.5f, y, total);
            }
        }
    }
}

typedef struct { int a, b, c; float score; } Triple;

static int cmp_triple(const void *p, const void *q) {
    float d = ((const Triple *)p)->score - ((const Triple *)q)->score;
    return d < 0.0f ? -1 : d > 0.0f;
}

int qr_scan(const uint8_t *grey, int w, int h, uint8_t *work, uint8_t *out, int cap, int *outLen) {
    static Triple tri[64];
    int bw = (w + BLK - 1) / BLK, bh = (h + BLK - 1) / BLK, nt = 0;
    uint8_t *bin = work, *bmin = work + w * h, *bmax = bmin + bw * bh, *thr = bmax + bw * bh;
    if (w < 21 || h < 21 || !binarise(grey, w, h, bin, bmin, bmax, thr)) return -1;
    find_finders(bin, w, h);
    int keep = 0;   // a real finder's centre spans several rows; one-row hits are speckle
    for (int i = 0; i < s_nf; i++)
        if (s_f[i].n >= 2) s_f[keep++] = s_f[i];
    s_nf = keep;
    // Right-angled, nearly isosceles triples of similar module size, best first.
    for (int i = 0; i < s_nf; i++)
        for (int j = i + 1; j < s_nf; j++)
            for (int k = j + 1; k < s_nf; k++) {
                const QrFinder *f[3] = { &s_f[i], &s_f[j], &s_f[k] };
                float lo = fminf(f[0]->ms, fminf(f[1]->ms, f[2]->ms));
                float hi = fmaxf(f[0]->ms, fmaxf(f[1]->ms, f[2]->ms));
                if (hi > lo * 1.5f) continue;
                float d[3] = { hypotf(f[1]->x - f[2]->x, f[1]->y - f[2]->y),   // opposite 0
                               hypotf(f[0]->x - f[2]->x, f[0]->y - f[2]->y),   // opposite 1
                               hypotf(f[0]->x - f[1]->x, f[0]->y - f[1]->y) }; // opposite 2
                int corner = d[0] > d[1] ? (d[0] > d[2] ? 0 : 2) : (d[1] > d[2] ? 1 : 2);
                float a = d[(corner + 1) % 3], b = d[(corner + 2) % 3], c = d[corner];
                float ms = (lo + hi) * 0.5f;
                if (fminf(a, b) < ms * 12.0f || fminf(a, b) / fmaxf(a, b) < 0.7f) continue;
                float rt = c * c / (a * a + b * b);
                if (rt < 0.75f || rt > 1.3f) continue;
                float score = fabsf(1.0f - fminf(a, b) / fmaxf(a, b)) + fabsf(1.0f - rt) +
                              (hi - lo) / hi;
                int idx[3] = { i, j, k };
                Triple t = { idx[corner], idx[(corner + 1) % 3], idx[(corner + 2) % 3], score };
                if (nt < 64) { tri[nt++] = t; continue; }
                int worst = 0;   // full: replace the worst if this one is better
                for (int m = 1; m < nt; m++)
                    if (tri[m].score > tri[worst].score) worst = m;
                if (score < tri[worst].score) tri[worst] = t;
            }
    qsort(tri, (size_t)nt, sizeof tri[0], cmp_triple);
    for (int t = 0; t < nt && t < 6; t++) {
        const QrFinder *tl = &s_f[tri[t].a], *p = &s_f[tri[t].b], *q = &s_f[tri[t].c];
        // TR is the one that makes (TR-TL) x (BL-TL) positive (y grows downwards)
        float cr = (p->x - tl->x) * (q->y - tl->y) - (p->y - tl->y) * (q->x - tl->x);
        const QrFinder *tr = cr > 0.0f ? p : q, *bl = cr > 0.0f ? q : p;
        QrBin b = { bin, w, h, grey, thr, bw, BLK };
        if (qr_grid_try(&b, tl, tr, bl, out, cap, outLen) == 0) return 0;
    }
    return -1;
}
