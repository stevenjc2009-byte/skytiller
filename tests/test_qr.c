// test_qr.c - the from-scratch QR encoder / decoder (source/core/qr_*.c): grid round trips at
// every version and level, Reed-Solomon repair of damaged modules, the picture scanner under
// rotation / scale / blur / noise / perspective / low contrast, garbage rejected, and codes
// made by another encoder (Python `qrcode` 7.4, saved as PGM in tests/fixtures).
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_qr_util.h"
#include "core/qr_int.h"

static QrCode s_q, s_g;
static uint8_t s_img[QRT_MAX_W * QRT_MAX_H];
static uint8_t s_out[4400];   // version 40-L holds 4296 alphanumeric characters
static unsigned s_r = 12345u;
static unsigned rnd(unsigned n) {
    s_r = s_r * 1103515245u + 12345u;
    return (s_r >> 8) % n;
}

static const char s_al[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";

TEST(qr_rs_corrects_up_to_half_the_ecc) {
    uint8_t blk[60], orig[60];
    for (int trial = 0; trial < 20; trial++) {
        int nd = 20 + (int)rnd(20), ne = 2 * (5 + (int)rnd(10));
        for (int i = 0; i < nd; i++) blk[i] = (uint8_t)rnd(256);
        qr_rs_encode(blk, nd, ne, blk + nd);
        memcpy(orig, blk, (size_t)(nd + ne));
        int nerr = ne / 2;
        for (int k = 0; k < nerr; k++) blk[rnd((unsigned)(nd + ne))] ^= (uint8_t)(1 + rnd(255));
        CHECK(qr_rs_correct(blk, nd + ne, ne) >= 0);
        CHECK(memcmp(blk, orig, (size_t)(nd + ne)) == 0);
    }
}

// Every version 1..40 at every level: full-capacity byte and alphanumeric payloads.
TEST(qr_grid_round_trip_all_versions) {
    static uint8_t data[4400];   // alphanumeric loads run to 4296 characters
    int bad = 0;
    for (int v = 1; v <= QR_MAX_VER; v++)
        for (int e = 0; e < 4; e++) {
            int dc = qr_data_codewords(v, e), len = 0;
            int nb = (dc * 8 - 4 - qr_count_bits(4, v)) / 8;   // byte mode capacity
            for (int i = 0; i < nb; i++) data[i] = (uint8_t)rnd(256);
            if (qr_encode(data, nb, QR_MODE_BYTE, e, v, v, -1, &s_q) != 0 || s_q.ver != v) bad++;
            s_g.size = s_q.size;
            memcpy(s_g.m, s_q.m, sizeof s_q.m);
            if (qr_decode_grid(&s_g, s_out, sizeof s_out, &len) != 0 || len != nb ||
                memcmp(s_out, data, (size_t)nb) != 0 || s_g.ecl != e)
                bad++;
            int bits = dc * 8 - 4 - qr_count_bits(2, v);   // alphanumeric capacity
            int na = 2 * (bits / 11) + (bits % 11 >= 6);
            for (int i = 0; i < na; i++) data[i] = (uint8_t)s_al[rnd(45)];
            if (qr_encode(data, na, QR_MODE_AUTO, e, v, v, (v + e) % 8, &s_q) != 0 ||
                s_q.mask != (v + e) % 8)
                bad++;
            if (qr_decode_grid(&s_q, s_out, sizeof s_out, &len) != 0 || len != na ||
                memcmp(s_out, data, (size_t)na) != 0)
                bad++;
        }
    CHECK_MSG(bad == 0, "%d grid round trips failed", bad);
    // one byte over the version-40-L capacity does not fit anywhere
    CHECK(qr_encode(data, 2954, QR_MODE_BYTE, QR_ECL_L, 1, 40, -1, &s_q) == -1);
}

// Damaged modules: up to a few percent of the data area flipped, Reed-Solomon repairs it.
TEST(qr_grid_damage_repaired_by_ecc) {
    const char *msg = "SKYT1:DAMAGED MODULES ARE REPAIRED BY REED-SOLOMON";
    int len = 0, n = (int)strlen(msg);
    for (int e = 0; e < 4; e++) {
        CHECK(qr_encode((const uint8_t *)msg, n, QR_MODE_ALNUM, e, 5, 5, -1, &s_q) == 0);
        qr_function_map(5, g_qrFn);
        int flips = 6 + 6 * e, done = 0;   // a dozen byte errors at H, a few at L
        while (done < flips) {
            int p = (int)rnd((unsigned)(s_q.size * s_q.size));
            if (g_qrFn[p]) continue;   // data area only: the format bits have their own BCH
            s_q.m[p] ^= 1;
            done++;
        }
        CHECK(qr_decode_grid(&s_q, s_out, sizeof s_out, &len) == 0);
        CHECK(len == n && memcmp(s_out, msg, (size_t)n) == 0);
        CHECK_MSG(g_qrInfo.corrected > 0, "ecl %d: corrected %d", e, g_qrInfo.corrected);
    }
    // Wrecked: a third of the modules flipped -> refused, not garbage.
    CHECK(qr_encode((const uint8_t *)msg, n, QR_MODE_ALNUM, QR_ECL_L, 5, 5, -1, &s_q) == 0);
    for (int i = 0; i < s_q.size * s_q.size; i++)
        if (rnd(3) == 0) s_q.m[i] ^= 1;
    CHECK(qr_decode_grid(&s_q, s_out, sizeof s_out, &len) != 0);
}

typedef struct { int ver, ecl; QrtView v; int w, h; } ScanCase;

TEST(qr_scan_pictures) {
    static const ScanCase cases[] = {
        { 1, 1, { 6.0f, 0.0f, 0.0f, 0, 0.0f, 1.0f, 1 }, 320, 240 },
        { 2, 0, { 4.0f, 90.0f, 0.0f, 0, 4.0f, 1.0f, 2 }, 320, 240 },
        { 3, 3, { 5.0f, 180.0f, 0.0f, 1, 6.0f, 0.8f, 3 }, 320, 240 },
        { 4, 1, { 4.0f, 12.0f, 0.0f, 0, 8.0f, 0.6f, 4 }, 400, 240 },
        { 5, 2, { 3.0f, -20.0f, 0.15f, 1, 5.0f, 0.7f, 5 }, 400, 240 },
        { 7, 1, { 4.0f, 33.0f, 0.0f, 1, 6.0f, 0.5f, 6 }, 640, 480 },
        { 10, 0, { 3.5f, -8.0f, 0.2f, 1, 6.0f, 0.8f, 7 }, 640, 480 },
        { 13, 1, { 3.0f, 0.0f, 0.0f, 0, 0.0f, 1.0f, 8 }, 400, 240 },   // the 3DS share screen
        { 15, 1, { 4.0f, 5.0f, 0.1f, 1, 4.0f, 0.9f, 9 }, 640, 480 },
        { 20, 3, { 4.0f, -3.0f, 0.0f, 1, 3.0f, 0.9f, 10 }, 640, 480 },
        { 25, 0, { 3.5f, 2.0f, 0.05f, 0, 3.0f, 1.0f, 11 }, 640, 480 },
        { 6, 1, { 2.0f, 0.0f, 0.0f, 0, 0.0f, 1.0f, 12 }, 320, 240 },   // 2 px modules, clean
        { 8, 2, { 5.0f, 270.0f, 0.0f, 2, 4.0f, 0.4f, 13 }, 640, 480 },
    };
    static uint8_t data[1400];
    int nc = (int)(sizeof cases / sizeof cases[0]);
    for (int c = 0; c < nc; c++) {
        const ScanCase *k = &cases[c];
        int len = 0, n = qr_data_codewords(k->ver, k->ecl) * 8 / 6 - 8;   // a full alnum load
        if (n > (int)sizeof data) n = (int)sizeof data;
        for (int i = 0; i < n; i++) data[i] = (uint8_t)s_al[rnd(45)];
        CHECK(qr_encode(data, n, QR_MODE_ALNUM, k->ecl, k->ver, k->ver, -1, &s_q) == 0);
        qrt_render(&s_q, &k->v, s_img, k->w, k->h);
        int r = qrt_scan(s_img, k->w, k->h, s_out, sizeof s_out, &len);
        CHECK_MSG(r == 0 && len == n && memcmp(s_out, data, (size_t)n) == 0,
                  "case %d (v%d, ms %.1f, %.0f deg): rc %d len %d/%d", c, k->ver,
                  (double)k->v.ms, (double)k->v.ang, r, len, n);
        CHECK(r != 0 || g_qrInfo.ver == k->ver);
    }
}

// Pictures with no code in them: blank, noise, a lone finder-like square. Nothing found.
TEST(qr_scan_rejects_garbage) {
    int len = 0;
    memset(s_img, 200, 320 * 240);
    CHECK(qrt_scan(s_img, 320, 240, s_out, sizeof s_out, &len) == -1);
    for (int i = 0; i < 320 * 240; i++) s_img[i] = (uint8_t)rnd(256);
    CHECK(qrt_scan(s_img, 320, 240, s_out, sizeof s_out, &len) == -1);
    // only the three finders of a code (data area blanked): found but undecodable
    CHECK(qr_encode((const uint8_t *)"HELLO", 5, QR_MODE_AUTO, QR_ECL_L, 3, 3, -1, &s_q) == 0);
    qr_function_map(3, g_qrFn);
    for (int i = 0; i < s_q.size * s_q.size; i++)
        if (!g_qrFn[i]) s_q.m[i] = 0;
    QrtView v = { 5.0f, 10.0f, 0.0f, 0, 2.0f, 1.0f, 1 };
    qrt_render(&s_q, &v, s_img, 320, 240);
    CHECK(qrt_scan(s_img, 320, 240, s_out, sizeof s_out, &len) == -1);
    CHECK(qrt_scan(s_img, 10, 10, s_out, sizeof s_out, &len) == -1);   // too small to hold one
}

// Codes from a different encoder (Python qrcode 7.4: make_image(), box 4 / 3, border 4; the
// _rot picture was rotated 17 deg, blurred, greyed and noised with OpenCV).
TEST(qr_scan_python_qrcode_fixtures) {
    static const struct { const char *file, *text; int ver; } fx[] = {
        { "tests/fixtures/qr_pyqrcode_v2m.pgm", "SKYT1:HELLO-WORLD-0123", 2 },
        { "tests/fixtures/qr_pyqrcode_v4q.pgm", "https://example.com/some/path?x=1", 4 },
        { "tests/fixtures/qr_pyqrcode_v4q_rot.pgm", "https://example.com/some/path?x=1", 4 },
    };
    for (int i = 0; i < 3; i++) {
        int w = 0, h = 0, len = 0, n = (int)strlen(fx[i].text);
        CHECK_MSG(qrt_read_pgm(fx[i].file, s_img, sizeof s_img, &w, &h) == 0, "%s", fx[i].file);
        int r = qrt_scan(s_img, w, h, s_out, sizeof s_out, &len);
        CHECK_MSG(r == 0 && len == n && memcmp(s_out, fx[i].text, (size_t)n) == 0,
                  "%s: rc %d", fx[i].file, r);
        CHECK(g_qrInfo.ver == fx[i].ver);
    }
}
