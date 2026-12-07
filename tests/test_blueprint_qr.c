// test_blueprint_qr.c - designs as QR text (source/sim/blueprint_qr.c): round trips, the whole
// chain design -> code -> camera picture -> scan -> design, the largest design still fits one
// code, and damaged / hostile payloads are refused with the design left empty.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "test_flight_util.h"
#include "test_qr_util.h"
#include "sim/blueprint.h"
#include "sim/blueprint_qr.h"

static Craft s_a, s_b;
static void put_bits_fwd(uint8_t *d, int pos, int n, unsigned v);
static void set_crc_fwd(uint8_t *d, int n);
static int b45_enc_fwd(const uint8_t *d, int n, char *t);
static char s_txt[BPQR_TEXT_MAX];
static QrCode s_q;
static uint8_t s_img[QRT_MAX_W * QRT_MAX_H];

static int same_design(const Craft *a, const Craft *b) {
    if (a->nparts != b->nparts) return 0;
    for (int i = 0; i < a->nparts; i++) {
        const Part *p = &a->parts[i], *q = &b->parts[i];
        if (p->def != q->def || p->parent != q->parent || p->attach != q->attach ||
            (p->flip != 0) != (q->flip != 0) || p->stage != q->stage ||
            fabsf(p->attOff - q->attOff) > 0.0005f || fabsf(p->x - q->x) > 0.001f ||
            fabsf(p->y - q->y) > 0.001f || fabsf(p->sizeW - q->sizeW) > 0.004f ||
            fabsf(p->sizeH - q->sizeH) > 0.004f || fabsf(p->emptyFrac - q->emptyFrac) > 0.001f)
            return 0;
    }
    return 1;
}

// Radial boosters, fins, a side stack and hand-set stages on top of the reference rocket.
static void design_busy(Craft *bp) {
    tf_ref2(bp);
    int tank = tf_find(bp, P_TANK_2x8);
    blueprint_attach(bp, P_FIN, tank, ATT_SIDE_R, 1.3712f, 1);
    blueprint_attach(bp, P_CHUTE_RADIAL, 4, ATT_SIDE_L, -0.4567f, 1);
    blueprint_set_stage(bp, bp->nparts - 1, 3);
    snprintf(bp->name, sizeof bp->name, "BUSY_ROCKET-2");
}

// Every part with a parent far back, its own stage and an offset: the worst case per part.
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
        p->attOff = i == 0 ? 0.0f : -63.9f + (float)(i % 75) * 1.7f;   // stays inside +-64 m
    }
    bp->nparts = n;
    snprintf(bp->name, sizeof bp->name, "WORST_CASE");
    blueprint_layout(bp);
}

// As design_worst, plus every part with its own size and a part-empty fill: the widest stream.
static void design_worst_sized(Craft *bp, int n) {
    design_worst(bp, n);
    for (int i = 0; i < n; i++) {
        bp->parts[i].def = P_TANK_2x1;   // only a tank keeps a size and a fill in a code (aubld 2026-12-07), so the widest stream is all tanks
        bp->parts[i].sizeW = 1.0f + (float)(i % 7) * 0.25f;
        bp->parts[i].sizeH = 2.0f + (float)(i % 5) * 0.5f;
        bp->parts[i].emptyFrac = (float)(i % 9 + 1) / 10.0f;
    }
    blueprint_layout(bp);
}

TEST(bpqr_text_round_trip) {
    int n;
    tf_ref2(&s_a);
    n = bpqr_pack(&s_a, "MY ROCKET", s_txt, sizeof s_txt);
    CHECK(n > 0 && strncmp(s_txt, BPQR_PREFIX, 6) == 0);
    for (int i = 0; i < n; i++) CHECK(qr_is_alnum((unsigned char)s_txt[i]));
    CHECK(bpqr_unpack(s_txt, n, &s_b) == 0);
    CHECK(same_design(&s_a, &s_b));
    CHECK(strcmp(s_b.name, "MY_ROCKET") == 0);   // spaces travel as '_' like the slot files
    design_busy(&s_a);
    n = bpqr_pack(&s_a, NULL, s_txt, sizeof s_txt);
    CHECK(bpqr_unpack(s_txt, n, &s_b) == 0 && same_design(&s_a, &s_b));
    CHECK(strcmp(s_b.name, "BUSY_ROCKET-2") == 0);
    blueprint_clear(&s_a);
    blueprint_place_root(&s_a, P_POD1);   // a lone pod
    n = bpqr_pack(&s_a, "", s_txt, sizeof s_txt);
    CHECK(bpqr_unpack(s_txt, n, &s_b) == 0 && same_design(&s_a, &s_b));
    CHECK(strcmp(s_b.name, "ROCKET") == 0);
    // nothing to share / a too-small buffer
    blueprint_clear(&s_a);
    CHECK(bpqr_pack(&s_a, NULL, s_txt, sizeof s_txt) == -1);
    tf_ref2(&s_a);
    CHECK(bpqr_pack(&s_a, NULL, s_txt, 20) == -1);
}

// Resized tanks, fairing-half sizes and part-empty fills travel in the code (format 2).
TEST(bpqr_sizes_and_fill_round_trip) {
    tf_ref2(&s_a);
    int tank = tf_find(&s_a, P_TANK_2x8);
    part_set_size(&s_a.parts[tank], 2.5f, 6.25f);
    part_set_fill(&s_a.parts[tank], 0.4f);
    blueprint_layout(&s_a);
    int n = bpqr_pack(&s_a, NULL, s_txt, sizeof s_txt);
    CHECK(n > 0 && bpqr_unpack(s_txt, n, &s_b) == 0 && same_design(&s_a, &s_b));
    CHECK(fabsf(s_b.parts[tank].sizeW - 2.5f) < 1e-4f && fabsf(s_b.parts[tank].sizeH - 6.25f) < 1e-4f);
    CHECK(fabsf(part_fill_frac(&s_b.parts[tank]) - 0.4f) < 0.001f);
    float want = part_fill0(&s_a.parts[tank]);
    CHECK_MSG(fabsf(s_b.parts[tank].fuel - want) < 0.01f * want + 0.01f, "fuel %.2f want %.2f",
              (double)s_b.parts[tank].fuel, (double)want);
    // an unresized, full part costs 2 bits, not 32: the plain rocket's text barely grows
    tf_ref2(&s_a);
    int plain = bpqr_pack(&s_a, NULL, s_txt, sizeof s_txt);
    CHECK_MSG(plain > 0 && plain < 120, "plain ref rocket: %d chars", plain);
}

// The most parts a craft can hold, every field at its widest: the text still round-trips; a
// code that will not fit the share screen is refused (the builder says so) instead of cut.
TEST(bpqr_max_parts_round_trip) {
    design_worst_sized(&s_a, CRAFT_MAX_PARTS);
    int n = bpqr_pack(&s_a, NULL, s_txt, sizeof s_txt);
    CHECK_MSG(n > 0, "%d parts: pack rc %d", CRAFT_MAX_PARTS, n);
    CHECK(n > 0 && bpqr_unpack(s_txt, n, &s_b) == 0 && same_design(&s_a, &s_b));
    CHECK(s_b.nparts == CRAFT_MAX_PARTS);
    for (int i = 0; i < CRAFT_MAX_PARTS; i++) s_a.parts[i].paint = 15;   // painted: 5 bits more a part
    n = bpqr_pack(&s_a, NULL, s_txt, sizeof s_txt);
    CHECK_MSG(n > 0, "%d painted parts: pack rc %d", CRAFT_MAX_PARTS, n);
    CHECK(n > 0 && bpqr_unpack(s_txt, n, &s_b) == 0 && s_b.parts[CRAFT_MAX_PARTS - 1].paint == 15);
    CHECK(bpqr_make_code(&s_a, NULL, 5, &s_q) == -1);   // far too big for a version-5 code
}

// A code made by the first release (format 1: 6-bit counts, no size bits) still loads.
TEST(bpqr_reads_format_1) {
    static uint8_t raw[16];
    static char t[64];
    memset(raw, 0, sizeof raw);
    int pos = 0;
#define PB(nb, v) (put_bits_fwd(raw, pos, nb, v), pos += nb)
    PB(4, 1);            // format 1
    PB(6, 1);            // 2 parts
    PB(4, 0);            // no name
    PB(8, P_POD1);       // root: id, flip 0, own stage 0 (+1), no offset
    PB(1, 0); PB(1, 0); PB(7, 1); PB(1, 0);
    PB(8, P_TANK_2x4);   // parent = the part before, bottom, flip 0, same stage, no offset
    PB(1, 1); PB(3, ATT_BOTTOM); PB(1, 0); PB(1, 1); PB(1, 0);
#undef PB
    int nb = (pos + 7) / 8 + 2;
    set_crc_fwd(raw, nb);
    int m = b45_enc_fwd(raw, nb, t);
    CHECK(bpqr_unpack(t, m, &s_b) == 0);
    CHECK(s_b.nparts == 2 && s_b.parts[0].def == P_POD1 && s_b.parts[1].def == P_TANK_2x4);
    CHECK(s_b.parts[1].parent == 0 && s_b.parts[1].attach == ATT_BOTTOM && s_b.parts[1].stage == 0);
    CHECK(s_b.parts[1].sizeW == 0.0f && s_b.parts[1].emptyFrac == 0.0f);
    CHECK(strcmp(s_b.name, "ROCKET") == 0);
}

// 64 worst-case parts (every index, stage and offset field at its widest) still fit one code
// that the share screen can show at 2 px a module (version <= 23); a typical rocket fits at 3 px.
TEST(bpqr_biggest_design_fits_one_code) {
    design_worst(&s_a, 64);
    int n = bpqr_pack(&s_a, NULL, s_txt, sizeof s_txt);
    CHECK(n > 0 && bpqr_unpack(s_txt, n, &s_b) == 0 && same_design(&s_a, &s_b));
    CHECK(bpqr_make_code(&s_a, NULL, 23, &s_q) == 0);
    CHECK_MSG(s_q.ver <= 23, "64 parts: v%d ecl %d (%d chars)", s_q.ver, s_q.ecl, n);
    design_busy(&s_a);
    CHECK(bpqr_make_code(&s_a, NULL, 15, &s_q) == 0 && s_q.ecl >= QR_ECL_M);
    CHECK_MSG(s_q.ver <= 6, "busy design: v%d", s_q.ver);
}

// Design -> code -> picture (as the camera would see it) -> scan -> the same design.
TEST(bpqr_scan_chain) {
    static const QrtView views[3] = {
        { 3.0f, 0.0f, 0.0f, 0, 0.0f, 1.0f, 1 },     // straight off the share screen
        { 4.0f, -15.0f, 0.1f, 1, 6.0f, 0.6f, 2 },   // held at an angle, dim, grainy
        // upside down, 3.5 px a module: the 40-part code is version 13 (69 modules); at 3.0 px with this blur and noise
        // the scanner reads it on 2 of 40 noise seeds before AND after the format-6 bump (seed 3 was one of the lucky ones)
        { 3.5f, 180.0f, 0.0f, 1, 4.0f, 0.8f, 3 },
    };
    static uint8_t out[BPQR_TEXT_MAX];
    for (int d = 0; d < 3; d++) {
        if (d == 0) tf_ref2(&s_a);
        else if (d == 1) design_busy(&s_a);
        else design_worst(&s_a, 40);
        CHECK(bpqr_make_code(&s_a, NULL, d == 2 ? 25 : 15, &s_q) == 0);
        int len = 0;
        qrt_render(&s_q, &views[d], s_img, 640, 480);
        int r = qrt_scan(s_img, 640, 480, out, sizeof out, &len);
        CHECK_MSG(r == 0, "design %d (v%d): scan rc %d", d, s_q.ver, r);
        CHECK(r == 0 && bpqr_unpack((const char *)out, len, &s_b) == 0);
        CHECK(same_design(&s_a, &s_b));
    }
}

// ---- hostile payloads: re-pack the bit stream with a valid CRC around a bad field ----
static const char s_b45[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";
static int b45_dec(const char *t, int len, uint8_t *o) {
    int n = 0;
    for (int i = 0; i < len; i += 3) {
        unsigned v = 0, m = 1;
        for (int c = 0; c < 3 && i + c < len; c++, m *= 45)
            v += (unsigned)(strchr(s_b45, t[i + c]) - s_b45) * m;
        if (len - i >= 3) o[n++] = (uint8_t)(v >> 8);
        o[n++] = (uint8_t)v;
    }
    return n;
}
static int b45_enc(const uint8_t *d, int n, char *t) {
    int k = (int)strlen(BPQR_PREFIX);
    memcpy(t, BPQR_PREFIX, (size_t)k);
    for (int i = 0; i < n; i += 2) {
        unsigned v = i + 1 < n ? d[i] * 256u + d[i + 1] : d[i];
        for (int c = 0; c < (i + 1 < n ? 3 : 2); c++, v /= 45) t[k++] = s_b45[v % 45];
    }
    t[k] = 0;
    return k;
}
static void set_crc(uint8_t *d, int n) {   // CRC-16/CCITT-FALSE over d[0..n-3]
    unsigned c = 0xFFFF;
    for (int i = 0; i < n - 2; i++) {
        c ^= (unsigned)d[i] << 8;
        for (int k = 0; k < 8; k++) c = ((c << 1) ^ ((c & 0x8000) ? 0x1021u : 0u)) & 0xFFFFu;
    }
    d[n - 2] = (uint8_t)(c >> 8);
    d[n - 1] = (uint8_t)c;
}
static void put_bits(uint8_t *d, int pos, int n, unsigned v) {
    for (int i = 0; i < n; i++, pos++) {
        uint8_t bit = (uint8_t)(0x80 >> (pos & 7));
        if ((v >> (n - 1 - i)) & 1u) d[pos >> 3] |= bit;
        else d[pos >> 3] &= (uint8_t)~bit;
    }
}
// Rejected, and the design left empty.
static int refused(const char *t, int n) {
    s_b.nparts = 99;
    return bpqr_unpack(t, n, &s_b) == -1 && s_b.nparts == 0;
}

TEST(bpqr_rejects_bad_payloads) {
    static uint8_t raw[1500], mod[1500];
    static char t2[BPQR_TEXT_MAX];
    blueprint_clear(&s_a);
    blueprint_place_root(&s_a, P_POD1);
    blueprint_attach(&s_a, P_TANK_2x4, 0, ATT_BOTTOM, 0.0f, 0);
    int n = bpqr_pack(&s_a, "AB", s_txt, sizeof s_txt), k = (int)strlen(BPQR_PREFIX);
    int nb = b45_dec(s_txt + k, n - k, raw);
    CHECK(bpqr_unpack(s_txt, n, &s_b) == 0 && s_b.nparts == 2);
    // text-level damage
    CHECK(refused("", 0) && refused("SKYT1:", 6) && refused("HELLO WORLD", 11));
    CHECK(refused("SKYT2:", 6) && refused(s_txt, n - 1) && refused(s_txt, n - 2));
    memcpy(t2, s_txt, (size_t)n);
    t2[n - 1] = 'a';   // not in the base45 alphabet
    CHECK(refused(t2, n));
    memcpy(t2, s_txt, (size_t)n);
    t2[k] = ':', t2[k + 1] = ':', t2[k + 2] = ':';   // a 3-character group over 65535
    CHECK(refused(t2, n));
    int bad = 0;   // every single flipped bit of the packed bytes is caught (CRC)
    for (int bit = 0; bit < nb * 8; bit++) {
        memcpy(mod, raw, (size_t)nb);
        mod[bit >> 3] ^= (uint8_t)(0x80 >> (bit & 7));
        int m = b45_enc(mod, nb, t2);
        bad += !refused(t2, m);
    }
    CHECK_MSG(bad == 0, "%d flipped bits accepted", bad);
    // Valid CRC, bad field. Bit layout of this design (format 2): format 0-3, parts-1 4-10,
    // name length 11-14, "AB" 15-28, part 0: id 29-36, flip 37, same-stage 38, stage 39-45,
    // offset flag 46, size flag 47, fill flag 48; part 1 id 49-56.
    static const struct { int pos, n; unsigned v; } f[] = {
        { 0, 4, 3 },          // unknown format number
        { 0, 4, 0 },          // format 0
        { 4, 7, 5 },          // claims 6 parts: the stream runs out
        { 4, 7, 127 },        // more parts than a craft holds (or the stream runs out)
        { 11, 4, 3 },         // name length eats into the parts
        { 15, 7, 0x20 },      // a space in the name
        { 29, 8, P_ASTRONAUT },   // not a buildable part
        { 29, 8, 250 },       // no such part
        { 47, 1, 1 },         // a size flag with no room for the sizes
        { 49, 8, P_COUNT },   // no such part (second part)
    };
    for (int i = 0; i < (int)(sizeof f / sizeof f[0]); i++) {
        memcpy(mod, raw, (size_t)nb);
        put_bits(mod, f[i].pos, f[i].n, f[i].v);
        set_crc(mod, nb);
        int m = b45_enc(mod, nb, t2);
        CHECK_MSG(refused(t2, m), "field case %d accepted", i);
    }
    // trailing junk after the stream (one extra byte, CRC still valid) is refused
    memcpy(mod, raw, (size_t)nb - 2);
    mod[nb - 2] = 0;
    set_crc(mod, nb + 1);
    int m = b45_enc(mod, nb + 1, t2);
    CHECK(refused(t2, m));
}

// A root placed past 200 m passes the CRC but is refused (the save refuses it too).
TEST(bpqr_rejects_far_root) {
    static uint8_t raw[1500], mod[1500];
    static char t2[BPQR_TEXT_MAX];
    blueprint_clear(&s_a);
    blueprint_place_root(&s_a, P_POD1);
    int t = s_a.nparts++;   // a loose tank, so the code carries root positions
    memset(&s_a.parts[t], 0, sizeof s_a.parts[t]);
    s_a.parts[t].def = P_TANK_2x2;
    s_a.parts[t].parent = -1;
    s_a.parts[t].stage = -1;
    s_a.parts[t].x = 50.0f;
    int n = bpqr_pack(&s_a, "AB", s_txt, sizeof s_txt), k = (int)strlen(BPQR_PREFIX);
    int nb = b45_dec(s_txt + k, n - k, raw);
    CHECK(bpqr_unpack(s_txt, n, &s_b) == 0);
    // format 0-3, parts-1 4-10, name length 11-14, "AB" 15-28, part 0: id 29-36, x 37-56
    static const struct { int units; int ok; } c[] = { { 150, 1 }, { 199, 1 }, { 201, 0 }, { 400, 0 } };
    for (int i = 0; i < 4; i++) {
        memcpy(mod, raw, (size_t)nb);
        put_bits(mod, 37, 20, (unsigned)c[i].units * 1024u);
        set_crc(mod, nb);
        int m = b45_enc(mod, nb, t2);
        if (c[i].ok) CHECK_MSG(bpqr_unpack(t2, m, &s_b) == 0, "%d m refused", c[i].units);
        else CHECK_MSG(refused(t2, m), "%d m accepted", c[i].units);
    }
}

static void put_bits_fwd(uint8_t *d, int pos, int n, unsigned v) { put_bits(d, pos, n, v); }
static void set_crc_fwd(uint8_t *d, int n) { set_crc(d, n); }
static int b45_enc_fwd(const uint8_t *d, int n, char *t) { return b45_enc(d, n, t); }

// A code may carry a tank size outside what the builder can make: it is cut to the builder's limits
// (width 0.6..3 m, length TANK_LEN_MIN..TANK_LEN_MAX); an in-range size comes through untouched.
TEST(bpqr_tank_size_in_a_code_is_kept_within_limits) {
    tf_ref2(&s_a);
    int tank = tf_find(&s_a, P_TANK_2x8);
    CHECK(tank >= 0);
    if (tank < 0) return;
    s_a.parts[tank].sizeW = 3.0f;   // set directly: part_set_size would already clamp it
    s_a.parts[tank].sizeH = 11.5f;
    int n = bpqr_pack(&s_a, NULL, s_txt, sizeof s_txt);
    CHECK(n > 0 && bpqr_unpack(s_txt, n, &s_b) == 0);
    CHECK_NEAR(part_w(&s_b.parts[tank]), 3.0, 0.01);
    CHECK_NEAR(part_h(&s_b.parts[tank]), 11.5, 0.01);
}
