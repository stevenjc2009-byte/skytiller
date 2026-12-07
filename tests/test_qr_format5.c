// test_qr_format5.c - QR format 5 (NET_PROTO_VER 4 bump, 2026-12-07): the whole paint byte (colour + the
// six patterns) travels in a shared design. Format 5 is written only when a part has a pattern past the
// stripe, so every design an older game could read still packs as format 4 / 3 / 2; old codes still scan.
#include <stdio.h>
#include <string.h>
#include "t.h"
#include "sim/blueprint.h"
#include "sim/blueprint_qr.h"
#include "sim/paint.h"
#include "../source/game/demo.h"

static Craft s_a, s_b;
static char s_t[BPQR_TEXT_MAX], s_m[BPQR_TEXT_MAX];
static QrCode s_q;
static const char k_b45[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";

static void pod_tank(Craft *c) {
    blueprint_clear(c);
    blueprint_place_root(c, P_POD1);
    blueprint_attach(c, P_TANK_1x2, 0, ATT_BOTTOM, 0.0f, 0);
    strcpy(c->name, "PAT");
}

static int b45_dec(const char *t, int len, uint8_t *o) {
    int n = 0;
    for (int i = 0; i < len; i += 3) {
        int chars = len - i >= 3 ? 3 : 2;
        unsigned v = 0, m = 1;
        for (int c = 0; c < chars; c++, m *= 45) v += (unsigned)(strchr(k_b45, t[i + c]) - k_b45) * m;
        if (chars == 3) o[n++] = (uint8_t)(v >> 8);
        o[n++] = (uint8_t)v;
    }
    return n;
}

static int b45_enc_crc(uint8_t *raw, int n, char *out) {
    unsigned crc = 0xFFFF;
    int k = 6;
    for (int i = 0; i < n - 2; i++) {
        crc ^= (unsigned)raw[i] << 8;
        for (int j = 0; j < 8; j++) crc = ((crc << 1) ^ ((crc & 0x8000) ? 0x1021u : 0u)) & 0xFFFFu;
    }
    raw[n - 2] = (uint8_t)(crc >> 8);
    raw[n - 1] = (uint8_t)crc;
    memcpy(out, "SKYT1:", 6);
    for (int i = 0; i < n; i += 2) {
        unsigned v = i + 1 < n ? (unsigned)raw[i] * 256u + raw[i + 1] : raw[i];
        int chars = i + 1 < n ? 3 : 2;
        for (int c = 0; c < chars; c++, v /= 45) out[k++] = k_b45[v % 45];
    }
    out[k] = 0;
    return k;
}

static int fmt_of(const char *t) {
    uint8_t raw[8];
    b45_dec(t + 6, 3, raw);
    return raw[0] >> 4;
}

// Every paint byte 0..63 on a tank: what paint_ok() allows comes back exactly, the rest is refused.
TEST(qr5_every_paint_byte_round_trips) {
    for (int v = 0; v < 64; v++) {
        pod_tank(&s_a);
        s_a.parts[1].paint = (uint8_t)v;
        int n = bpqr_pack(&s_a, NULL, s_t, (int)sizeof s_t);
        if (!paint_ok((unsigned)v)) { CHECK_MSG(n == -1, "paint %d packed", v); continue; }
        CHECK_MSG(n > 0 && bpqr_unpack(s_t, n, &s_b) == 0, "paint %d", v);
        CHECK_MSG(s_b.parts[1].paint == v && s_b.parts[0].paint == 0, "paint %d came back as %d", v, s_b.parts[1].paint);
        int want = v == 0 ? 2 : paint_pattern((uint8_t)v) > PAT_STRIPE ? 5 : 4;
        CHECK_MSG(n > 0 && fmt_of(s_t) == want, "paint %d: format %d, want %d", v, n > 0 ? fmt_of(s_t) : -1, want);
    }
}

// A format-4 code written by 0.3.x (pod + tank, tank RED + STRIPE): still scans, same paint.
#define OLD_QR4 "SKYT1:/48YF8448000000000DC0993R4"
TEST(qr5_old_format_4_code_still_scans) {
    pod_tank(&s_a);
    s_a.parts[1].paint = (uint8_t)(1 | PAINT_STRIPE);
    CHECK(bpqr_pack(&s_a, NULL, s_t, (int)sizeof s_t) > 0);
    CHECK_MSG(strcmp(s_t, OLD_QR4) == 0, "packs as %s", s_t);              // unpatterned paint: still format 4
    CHECK(fmt_of(OLD_QR4) == 4);
    CHECK(bpqr_unpack(OLD_QR4, (int)strlen(OLD_QR4), &s_b) == 0);
    CHECK(s_b.nparts == 2 && s_b.parts[1].paint == (1 | PAINT_STRIPE) && s_b.parts[0].paint == 0);
}

// A hand-made format-5 code with a paint byte no game writes: refused on reading, not only on packing.
TEST(qr5_bad_paint_in_a_code_refused) {
    static const int bad[] = { 0, 8, 16, 24, 32, 40, 48, 49, 55, 56, 63 };
    uint8_t raw[64];
    blueprint_clear(&s_a);
    blueprint_place_root(&s_a, P_POD1);
    strcpy(s_a.name, "OLD");
    s_a.parts[0].paint = paint_make(3, PAT_CHECKER);
    int len = bpqr_pack(&s_a, NULL, s_t, (int)sizeof s_t);
    CHECK(len > 0 && fmt_of(s_t) == 5);
    for (int k = -1; k < (int)(sizeof bad / sizeof bad[0]); k++) {
        int v = k < 0 ? paint_make(6, PAT_PATCHES) : bad[k];       // -1: the helper itself, a legal value
        int n = b45_dec(s_t + 6, len - 6, raw);
        // 4 format, 7 count, 4 name length, 3 x 7 name; part: 8 id, 40 place, 1 flip, 1 same, 7 stage,
        // 1 offset, 1 size, 1 fill, 1 painted, then 6 paint
        int at = 4 + 7 + 4 + 21 + 8 + 40 + 1 + 1 + 7 + 1 + 1 + 1 + 1;
        for (int b = 0; b < 6; b++, at++) {
            uint8_t bit = (uint8_t)(0x80 >> (at & 7));
            raw[at >> 3] = (uint8_t)((raw[at >> 3] & ~bit) | ((v >> (5 - b)) & 1 ? bit : 0));
        }
        int m = b45_enc_crc(raw, n, s_m);
        if (k < 0) CHECK(bpqr_unpack(s_m, m, &s_b) == 0 && s_b.parts[0].paint == v);
        else CHECK_MSG(bpqr_unpack(s_m, m, &s_b) == -1 && s_b.nparts == 0, "paint %d read", v);
    }
}

// Every part with a far parent, its own stage, offset, size and fill (as test_blueprint_qr.c design_worst_sized).
static void worst(Craft *bp, int n) {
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
}

// Capacity, printed for the record: the biggest demo rocket and the widest possible stream (CRAFT_MAX_PARTS
// parts, every field at its widest), each painted unpatterned (format 4) and with the last pattern on every
// part (format 5). Both must still pack and decode exactly.
TEST(qr5_capacity_largest_craft) {
    static const int paints[2] = { 15, 47 };      // colour 7 + STRIPE (format 4), colour 7 + PATCHES (format 5)
    for (int d = 0; d < 2; d++)
        for (int k = 0; k < 2; k++) {
            if (d == 0) { blueprint_clear(&s_a); demo_big_rocket(&s_a, CRAFT_MAX_PARTS); }
            else worst(&s_a, CRAFT_MAX_PARTS);
            for (int i = 0; i < s_a.nparts; i++) {
                Part *p = &s_a.parts[i];
                p->sizeW = 1.0f + (float)(i % 7) * 0.25f;
                p->sizeH = 2.0f + (float)(i % 5) * 0.5f;
                p->emptyFrac = (float)(i % 9 + 1) / 10.0f;
                p->paint = (uint8_t)paints[k];
            }
            blueprint_layout(&s_a);
            int n = bpqr_pack(&s_a, NULL, s_t, (int)sizeof s_t);
            int v23 = bpqr_make_code(&s_a, NULL, 23, &s_q) == 0 ? s_q.ver : -1;
            int v40 = bpqr_make_code(&s_a, NULL, 40, &s_q) == 0 ? s_q.ver : -1;
            printf("  qr capacity: %s %d parts paint %d: format %d, %d chars (~%d bytes), QR v%d (maxVer 23: v%d), %d modules\n",
                   d ? "worst" : "demo", s_a.nparts, paints[k], n > 0 ? fmt_of(s_t) : -1, n, n > 0 ? (n - 6) * 2 / 3 : -1,
                   v40, v23, v40 > 0 ? (v40 * 4 + 17) * (v40 * 4 + 17) : 0);
            CHECK_MSG(n > 0 && bpqr_unpack(s_t, n, &s_b) == 0 && s_b.nparts == s_a.nparts, "paint %d: pack %d", paints[k], n);
            CHECK(n > 0 && s_b.parts[s_a.nparts - 1].paint == paints[k]);
            CHECK(n > 0 && n < BPQR_TEXT_MAX);
        }
}
