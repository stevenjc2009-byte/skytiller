// qr_matrix.c - QR grid layout: function patterns, format / version information placement,
// data-bit reading order, the 8 masks and the mask penalty score.
#include <stdlib.h>
#include <string.h>
#include "qr_int.h"

uint8_t g_qrFn[QR_MAX_SIZE * QR_MAX_SIZE];
uint16_t g_qrPos[QR_MAX_SIZE * QR_MAX_SIZE];

static void fill(uint8_t *a, int size, int x0, int y0, int w, int h, uint8_t v) {
    for (int y = y0; y < y0 + h; y++)
        for (int x = x0; x < x0 + w; x++)
            if (x >= 0 && y >= 0 && x < size && y < size) a[y * size + x] = v;
}

// Alignment pattern centres, skipping the three that would sit on finder patterns.
static int align_centres(int ver, int *cx, int *cy) {
    int pos[7], n = qr_align_pos(ver, pos), k = 0;
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++) {
            if ((i == 0 && j == 0) || (i == 0 && j == n - 1) || (i == n - 1 && j == 0)) continue;
            cx[k] = pos[i];
            cy[k] = pos[j];
            k++;
        }
    return k;
}

void qr_function_map(int ver, uint8_t *fn) {
    int size = qr_size(ver), cx[49], cy[49], na = align_centres(ver, cx, cy);
    memset(fn, 0, (size_t)(size * size));
    fill(fn, size, 0, 0, 9, 9, 1);              // finder + separator + format (top-left)
    fill(fn, size, size - 8, 0, 8, 9, 1);       // top-right + format row
    fill(fn, size, 0, size - 8, 9, 8, 1);       // bottom-left + format column + dark module
    fill(fn, size, 6, 0, 1, size, 1);           // timing
    fill(fn, size, 0, 6, size, 1, 1);
    for (int i = 0; i < na; i++) fill(fn, size, cx[i] - 2, cy[i] - 2, 5, 5, 1);
    if (ver >= 7) {
        fill(fn, size, size - 11, 0, 3, 6, 1);
        fill(fn, size, 0, size - 11, 6, 3, 1);
    }
}

static void finder(uint8_t *m, int size, int cx, int cy) {
    for (int dy = -4; dy <= 4; dy++)
        for (int dx = -4; dx <= 4; dx++) {
            int x = cx + dx, y = cy + dy, d = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
            if (x >= 0 && y >= 0 && x < size && y < size) m[y * size + x] = d != 2 && d != 4;
        }
}

void qr_draw_patterns(int ver, uint8_t *m) {
    int size = qr_size(ver), cx[49], cy[49], na = align_centres(ver, cx, cy);
    memset(m, 0, (size_t)(size * size));
    for (int i = 0; i < size; i++) {
        m[6 * size + i] = (uint8_t)(i % 2 == 0);
        m[i * size + 6] = (uint8_t)(i % 2 == 0);
    }
    finder(m, size, 3, 3);
    finder(m, size, size - 4, 3);
    finder(m, size, 3, size - 4);
    for (int k = 0; k < na; k++)
        for (int dy = -2; dy <= 2; dy++)
            for (int dx = -2; dx <= 2; dx++) {
                int d = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
                m[(cy[k] + dy) * size + cx[k] + dx] = d != 1;
            }
}

void qr_format_xy(int size, int copy, int i, int *x, int *y) {
    if (copy == 0) {
        if (i < 6) { *x = 8; *y = i; }
        else if (i < 8) { *x = 8; *y = i + 1; }
        else if (i == 8) { *x = 7; *y = 8; }
        else { *x = 14 - i; *y = 8; }
    } else {
        if (i < 8) { *x = size - 1 - i; *y = 8; }
        else { *x = 8; *y = size - 15 + i; }
    }
}

void qr_version_xy(int size, int copy, int i, int *x, int *y) {
    int a = size - 11 + i % 3, b = i / 3;
    if (copy == 0) { *x = a; *y = b; }   // top-right block
    else { *x = b; *y = a; }             // bottom-left block
}

void qr_put_format(int size, uint8_t *m, int ecl, int mask) {
    uint32_t bits = qr_format_bits(ecl, mask);
    for (int c = 0; c < 2; c++)
        for (int i = 0; i < 15; i++) {
            int x, y;
            qr_format_xy(size, c, i, &x, &y);
            m[y * size + x] = (uint8_t)((bits >> i) & 1);
        }
    m[(size - 8) * size + 8] = 1;   // the always-dark module
}

void qr_put_version(int ver, uint8_t *m) {
    int size = qr_size(ver);
    uint32_t bits;
    if (ver < 7) return;
    bits = qr_version_bits(ver);
    for (int c = 0; c < 2; c++)
        for (int i = 0; i < 18; i++) {
            int x, y;
            qr_version_xy(size, c, i, &x, &y);
            m[y * size + x] = (uint8_t)((bits >> i) & 1);
        }
}

int qr_mask_bit(int mask, int x, int y) {
    switch (mask) {
    case 0: return (x + y) % 2 == 0;
    case 1: return y % 2 == 0;
    case 2: return x % 3 == 0;
    case 3: return (x + y) % 3 == 0;
    case 4: return (y / 2 + x / 3) % 2 == 0;
    case 5: return x * y % 2 + x * y % 3 == 0;
    case 6: return (x * y % 2 + x * y % 3) % 2 == 0;
    default: return ((x + y) % 2 + x * y % 3) % 2 == 0;
    }
}

// Two-module-wide columns from the right edge, zig-zagging up then down; column 6 (timing)
// is skipped. Within a pair the right module comes first.
int qr_data_positions(int ver, const uint8_t *fn, uint16_t *pos) {
    int size = qr_size(ver), n = 0;
    for (int right = size - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        int up = ((right + 1) & 2) == 0;
        for (int v = 0; v < size; v++) {
            int y = up ? size - 1 - v : v;
            for (int j = 0; j < 2; j++) {
                int x = right - j;
                if (!fn[y * size + x]) pos[n++] = (uint16_t)(y * size + x);
            }
        }
    }
    return n;
}

// One line (row or column) of the penalty: runs of 5+ (N1) and finder look-alikes (N3).
static long line_penalty(const uint8_t *m, int start, int step, int size) {
    long p = 0;
    int run = 1;
    for (int i = 1; i <= size; i++) {
        if (i < size && m[start + i * step] == m[start + (i - 1) * step]) { run++; continue; }
        if (run >= 5) p += 3 + run - 5;
        run = 1;
    }
    // 1:1:3:1:1 dark-light pattern with 4 light modules on one side (outside counts as light)
    for (int i = -4; i + 7 <= size + 4; i++) {
        static const uint8_t pat[7] = { 1, 0, 1, 1, 1, 0, 1 };
        int ok = 1;
        for (int k = 0; k < 7 && ok; k++) {
            int j = i + k;
            int v = j >= 0 && j < size ? m[start + j * step] : 0;
            ok = v == pat[k];
        }
        if (!ok) continue;
        int before = 1, after = 1;
        for (int k = 1; k <= 4; k++) {
            int a = i - k, b = i + 6 + k;
            if (a >= 0 && a < size && m[start + a * step]) before = 0;
            if (b >= 0 && b < size && m[start + b * step]) after = 0;
        }
        if (before || after) p += 40;
    }
    return p;
}

long qr_penalty(int size, const uint8_t *m) {
    long p = 0, dark = 0, total = (long)size * size;
    for (int i = 0; i < size; i++) {
        p += line_penalty(m, i * size, 1, size);
        p += line_penalty(m, i, size, size);
    }
    for (int y = 0; y + 1 < size; y++)
        for (int x = 0; x + 1 < size; x++) {
            uint8_t c = m[y * size + x];
            if (c == m[y * size + x + 1] && c == m[(y + 1) * size + x] && c == m[(y + 1) * size + x + 1])
                p += 3;
        }
    for (long i = 0; i < total; i++) dark += m[i];
    long dev = labs(dark * 20 - total * 10);   // |percent dark - 50| * total / 5
    p += 10 * (dev / total);
    return p;
}
