// test_audit_auqr.c - QR scanner tolerance, share-size limits, blueprint .bak fallback, remove_all (agent auqr)
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "test_qr_util.h"
#include "sim/blueprint.h"
#include "sim/blueprint_qr.h"
#include "sim/paint.h"

static Craft s_a;
static QrCode s_q;
static uint8_t s_img[QRT_MAX_W * QRT_MAX_H];

// A craft with many parts and wide fields: a big code (v13 at 25-char name).
static void design_worst(Craft *bp, int n) {
    blueprint_clear(bp);
    for (int i = 0; i < n; i++) {
        Part *p = &bp->parts[i];
        memset(p, 0, sizeof *p);
        p->def = (uint8_t)(i % 3 == 0 ? P_TANK_2x1 : i % 3 == 1 ? P_FIN : P_SOLAR_TILE);
        p->parent = (int8_t)(i == 0 ? -1 : i / 2);
        p->attach = (uint8_t)(i == 0 ? ATT_ROOT : ATT_SIDE_L + i % 2);
        p->flip = (uint8_t)(i % 2);
        p->stage = (int8_t)(i % 2 ? i : -1);
        p->attOff = i == 0 ? 0.0f : -63.9f + (float)(i % 75) * 1.7f;
    }
    bp->nparts = n;
    snprintf(bp->name, sizeof bp->name, "WORST_CASE");
    blueprint_layout(bp);
}

// Render the current s_q at module size ms (blur 1, noise 4) over `n` seeds; returns how many decode to the original text.
static int scan_count(float ms, float ang, float persp, int n) {
    static uint8_t out[BPQR_TEXT_MAX];
    int ok = 0;
    for (int seed = 1; seed <= n; seed++) {
        QrtView v = { ms, ang, persp, 1, 4.0f, 0.8f, (unsigned)seed };
        int len = 0;
        qrt_render(&s_q, &v, s_img, 640, 480);
        if (qrt_scan(s_img, 640, 480, out, sizeof out, &len) == 0 && len > 0) ok++;
    }
    return ok;
}

// Item 2: 3.0 px per module (the 3DS camera at arm's length) used to fail a few percent of the time on flat codes.
TEST(auqr_scan_small_module_small_code) {
    tf_ref2(&s_a);
    CHECK(bpqr_make_code(&s_a, NULL, 25, &s_q) == 0);
    CHECK(scan_count(3.5f, 0.0f, 0.0f, 40) == 40);
    CHECK(scan_count(3.0f, 0.0f, 0.0f, 40) == 40);
    CHECK(scan_count(2.5f, 0.0f, 0.0f, 40) >= 38);
    CHECK(scan_count(3.0f, -15.0f, 0.1f, 40) >= 39);
}

TEST(auqr_scan_small_module_big_code) {
    design_worst(&s_a, 40);
    CHECK(bpqr_make_code(&s_a, NULL, 25, &s_q) == 0);
    CHECK(s_q.ver >= 10);
    CHECK(scan_count(3.5f, 0.0f, 0.0f, 40) == 40);
    CHECK(scan_count(3.0f, 0.0f, 0.0f, 40) == 40);
    CHECK(scan_count(2.5f, 0.0f, 0.0f, 40) >= 38);
    CHECK(scan_count(3.0f, -15.0f, 0.1f, 40) >= 39);
    CHECK(scan_count(2.5f, -15.0f, 0.1f, 40) >= 36);
}

// Item 1. A craft of n parts that all carry every optional field (own size, fill, offset, stage, flip, paint): ~93 bits a part.
static void design_heavy(Craft *bp, int n) {
    design_worst(bp, n);
    for (int i = 0; i < n; i++) {
        Part *p = &bp->parts[i];
        p->parent = (int8_t)(i % 2 ? i - 1 : -1);   // every second part a piece of its own: 40 bits of place each
        p->attach = (uint8_t)(p->parent < 0 ? ATT_ROOT : ATT_SIDE_L + i % 2);
        p->x = (float)(i / 2) * 3.0f - 90.0f;
        p->y = (float)(i % 6);
        p->sizeW = 1.0f + (float)(i % 7) * 0.1f;
        p->sizeH = 2.0f + (float)(i % 5) * 0.1f;
        p->emptyFrac = 0.1f + (float)(i % 9) * 0.05f;
        p->paint = paint_make(1 + i % 7, 1);
        p->stage = (int8_t)(i % 40);
    }
    blueprint_layout(bp);
}

// The largest legal craft (120 parts, every field) packs to more than PACK_MAX: it is refused with the exact size,
// not with a bare "no".
TEST(auqr_fit_largest_craft_refused_with_size) {
    static char text[BPQR_TEXT_MAX];
    BpqrFit f;
    design_heavy(&s_a, CRAFT_MAX_PARTS);
    CHECK(bpqr_pack(&s_a, NULL, text, sizeof text) == -1);
    CHECK(bpqr_make_code(&s_a, NULL, 23, &s_q) == -1);
    CHECK(bpqr_fit(&s_a, NULL, 23, &f) == BPQR_FIT_TOO_BIG);
    CHECK_MSG(f.bytes > 1500, "bytes %d", f.bytes);   // not capped at the buffer size: what it really takes
    CHECK(f.chars == 6 + (f.bytes / 2) * 3 + (f.bytes % 2) * 2);
    CHECK(f.maxChars > 1500 && f.maxChars < 1700);   // version 23, level L
    CHECK(f.chars > f.maxChars);
}

// Designs that pack but are too big for the screen's version 23 give the same answer as bpqr_make_code, with the
// right numbers, for every size from 1 to 120 parts and for both versions the builder tries.
TEST(auqr_fit_matches_make_code) {
    static char text[BPQR_TEXT_MAX];
    static QrCode q;
    int fits13 = 0, fits23 = 0, tooBig = 0, packFail = 0;
    for (int n = 1; n <= CRAFT_MAX_PARTS; n++) {
        design_heavy(&s_a, n);
        int len = bpqr_pack(&s_a, NULL, text, sizeof text);
        for (int mv = 13; mv <= 23; mv += 10) {
            BpqrFit f;
            int fit = bpqr_fit(&s_a, NULL, mv, &f) == BPQR_FIT_OK, made = bpqr_make_code(&s_a, NULL, mv, &q) == 0;
            if (fit != made) { CHECK_MSG(0, "n=%d maxVer=%d: fit %d but make_code %d", n, mv, fit, made); return; }
            if (len > 0) CHECK_MSG(f.chars == len, "n=%d: fit chars %d, pack %d", n, f.chars, len);
            if (mv == 13) fits13 += fit; else fits23 += fit;
        }
        if (len < 0) packFail++;
        else if (len > qr_alnum_capacity(23, QR_ECL_L)) tooBig++;
    }
    CHECK(fits13 > 10 && fits13 < fits23);   // some designs need the 23
    CHECK(fits23 > fits13 && fits23 < CRAFT_MAX_PARTS);
    CHECK(tooBig > 0 && packFail > 0);   // both kinds of "too big" exist
}

TEST(auqr_fit_other_reasons) {
    BpqrFit f;
    blueprint_clear(&s_a);
    CHECK(bpqr_fit(&s_a, NULL, 23, &f) == BPQR_FIT_EMPTY);
    design_worst(&s_a, 5);
    CHECK(bpqr_fit(&s_a, NULL, 23, &f) == BPQR_FIT_OK && f.bytes > 0 && f.chars <= f.maxChars);
    s_a.parts[3].def = 250;   // not a part
    CHECK(bpqr_fit(&s_a, NULL, 23, &f) == BPQR_FIT_BAD_PART);
    CHECK(bpqr_fit(&s_a, NULL, 23, NULL) == BPQR_FIT_BAD_PART);   // no result struct needed
}

TEST(auqr_alnum_capacity_known_values) {   // ISO 18004 table: version 1-L 25, 10-L 395, 40-L 4296 alphanumeric characters
    CHECK(qr_alnum_capacity(1, QR_ECL_L) == 25);
    CHECK(qr_alnum_capacity(1, QR_ECL_H) == 10);
    CHECK(qr_alnum_capacity(10, QR_ECL_L) == 395);
    CHECK(qr_alnum_capacity(40, QR_ECL_L) == 4296);
    CHECK(qr_alnum_capacity(0, QR_ECL_L) == 0 && qr_alnum_capacity(41, QR_ECL_L) == 0);
}

// Item 4: blueprint_load falls back to path.bak when the main file is cut off or damaged.
#define BK "build-host/auqr_bak.txt"
static void bk_clean(void) {
    remove(BK); remove(BK ".tmp"); remove(BK ".bak");
}
static void bk_copy(const char *from, const char *to, int cutHalf) {   // copy `from` to `to`, optionally only its first half
    static char buf[16384];
    FILE *f = fopen(from, "rb");
    size_t n = f ? fread(buf, 1, sizeof buf, f) : 0;
    if (f) fclose(f);
    if (cutHalf) n /= 2;
    f = fopen(to, "wb");
    if (f) { fwrite(buf, 1, n, f); fclose(f); }
}
static int bk_make(const char *name, int nparts) {   // a design of nparts parts saved at BK
    design_worst(&s_a, nparts);
    for (int i = 0; i < nparts; i++) s_a.parts[i].attOff = 0.0f;   // a craft of sane height: the loader refuses a part 200 m from the root
    blueprint_layout(&s_a);
    snprintf(s_a.name, sizeof s_a.name, "%s", name);
    return blueprint_save(&s_a, BK);
}

TEST(auqr_load_falls_back_to_bak_when_main_is_cut_off) {
    static Craft got;
    bk_clean();
    CHECK(bk_make("OLDONE", 6) == 0);
    bk_copy(BK, BK ".bak", 0);                 // the .bak write_atomic keeps: the previous good save
    CHECK(bk_make("NEWONE", 9) == 0);
    bk_copy(BK, BK, 1);                          // the new save cut off half way
    CHECK(blueprint_load(&got, BK) == 0);
    CHECK(got.nparts == 6 && strcmp(got.name, "OLDONE") == 0);
    bk_clean();
}

TEST(auqr_load_main_cut_off_and_no_bak_fails_cleanly) {
    static Craft got;
    bk_clean();
    CHECK(bk_make("LONELY", 9) == 0);
    bk_copy(BK, BK, 1);
    got.nparts = 5;
    CHECK(blueprint_load(&got, BK) == -1);
    CHECK(got.nparts == 0);
    bk_clean();
}

TEST(auqr_load_both_cut_off_fails) {
    static Craft got;
    bk_clean();
    CHECK(bk_make("BOTH", 9) == 0);
    bk_copy(BK, BK, 1);
    bk_copy(BK, BK ".bak", 0);   // the cut-off copy as the .bak too
    CHECK(blueprint_load(&got, BK) == -1 && got.nparts == 0);
    bk_clean();
}

TEST(auqr_load_prefers_good_main_over_bak_and_tmp_over_bak) {
    static Craft got;
    bk_clean();
    CHECK(bk_make("OLDONE", 6) == 0);
    bk_copy(BK, BK ".bak", 0);
    CHECK(bk_make("NEWONE", 9) == 0);
    CHECK(blueprint_load(&got, BK) == 0 && got.nparts == 9);   // a good main wins over the .bak
    remove(BK);                                                 // main gone (cut off between remove and rename): the .tmp
    CHECK(bk_make("TMPONE", 7) == 0);
    bk_copy(BK, BK ".tmp", 0);
    remove(BK);
    CHECK(blueprint_load(&got, BK) == 0 && got.nparts == 7 && strcmp(got.name, "TMPONE") == 0);
    remove(BK ".tmp");                                          // only the .bak left
    CHECK(blueprint_load(&got, BK) == 0 && got.nparts == 6 && strcmp(got.name, "OLDONE") == 0);
    bk_clean();
}

// Item 3: a tank hung on the side of a tank stays version 2 / QR format 2 (no bump), and round-trips.
TEST(auqr_tank_on_tank_stays_format_2) {
    static char text[BPQR_TEXT_MAX];
    static Craft got;
    blueprint_clear(&s_a);
    for (int i = 0; i < 3; i++) {
        Part *p = &s_a.parts[i];
        memset(p, 0, sizeof *p);
        p->def = P_TANK_2x1;
        p->parent = (int8_t)(i == 0 ? -1 : 0);
        p->attach = (uint8_t)(i == 0 ? ATT_ROOT : i == 1 ? ATT_SIDE_L : ATT_SIDE_R);   // both hung on the side of tank 0
        p->stage = -1;
    }
    s_a.nparts = 3;
    snprintf(s_a.name, sizeof s_a.name, "TANKTANK");
    blueprint_layout(&s_a);
    CHECK(blueprint_text_ver(&s_a) == 2);
    int n = bpqr_pack(&s_a, NULL, text, sizeof text);
    CHECK(n > 0);
    static const char b45[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";
    int v = (int)(strchr(b45, text[6]) - b45) + 45 * (int)(strchr(b45, text[7]) - b45) + 2025 * (int)(strchr(b45, text[8]) - b45);
    CHECK((v >> 12) == 2);   // the first 4 bits of the stream: the format number
    CHECK(bpqr_unpack(text, n, &got) == 0 && got.nparts == 3 && got.parts[1].parent == 0 && got.parts[2].attach == ATT_SIDE_R);
}
