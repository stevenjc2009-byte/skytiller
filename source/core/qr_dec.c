// qr_dec.c - QR decoder, grid stage: format / version information, unmask, codewords,
// de-interleave, Reed-Solomon correction, segment parsing (numeric / alphanumeric / byte).
#include <string.h>
#include "qr_int.h"

QrInfo g_qrInfo;

static const char s_alnum[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";

typedef struct {
    const uint8_t *buf;
    int pos, len;   // bits
} BitR;

static int get_bits(BitR *r, int n, uint32_t *v) {
    if (n < 0 || r->pos + n > r->len) return 0;
    *v = 0;
    for (int i = 0; i < n; i++, r->pos++)
        *v = (*v << 1) | (uint32_t)((r->buf[r->pos >> 3] >> (7 - (r->pos & 7))) & 1);
    return 1;
}

static int read_format(const QrCode *q, int *ecl, int *mask) {
    int best = -1;
    for (int c = 0; c < 2; c++) {
        uint32_t bits = 0;
        int e, k, d;
        for (int i = 0; i < 15; i++) {
            int x, y;
            qr_format_xy(q->size, c, i, &x, &y);
            bits |= (uint32_t)(q->m[y * q->size + x] & 1) << i;
        }
        d = qr_format_decode(bits, &e, &k);
        if (d >= 0 && (best < 0 || d < best)) { best = d; *ecl = e; *mask = k; }
    }
    return best >= 0;
}

// Version from the two version blocks; -1 if neither reads.
static int read_version(const QrCode *q) {
    for (int c = 0; c < 2; c++) {
        uint32_t bits = 0;
        for (int i = 0; i < 18; i++) {
            int x, y;
            qr_version_xy(q->size, c, i, &x, &y);
            bits |= (uint32_t)(q->m[y * q->size + x] & 1) << i;
        }
        int v = qr_version_decode(bits);
        if (v > 0) return v;
    }
    return -1;
}

static int parse_segments(const uint8_t *cw, int n, uint8_t *out, int cap, int *outLen) {
    BitR r = { cw, 0, n * 8 };
    int len = 0;
    uint32_t mode, cnt, v;
    while (get_bits(&r, 4, &mode) && mode != 0) {
        if (mode == 7) {   // ECI: 1, 2 or 3 byte designator, ignored
            if (!get_bits(&r, 8, &v)) return -1;
            if ((v & 0xC0) == 0x80 && !get_bits(&r, 8, &v)) return -1;
            else if ((v & 0xE0) == 0xC0 && !get_bits(&r, 16, &v)) return -1;
            continue;
        }
        if (mode == 3) { if (!get_bits(&r, 16, &v)) return -1; continue; }   // structured append
        if (mode == 5) continue;                                                // FNC1 first
        if (mode == 9) { if (!get_bits(&r, 8, &v)) return -1; continue; }      // FNC1 second
        if (mode != 1 && mode != 2 && mode != 4) return -1;                     // kanji etc.
        if (!get_bits(&r, qr_count_bits((int)mode, g_qrInfo.ver), &cnt)) return -1;
        if (len + (int)cnt > cap) return -1;
        if (mode == 4) {
            for (uint32_t i = 0; i < cnt; i++) {
                if (!get_bits(&r, 8, &v)) return -1;
                out[len++] = (uint8_t)v;
            }
        } else if (mode == 2) {
            for (uint32_t i = 0; i < cnt; i += 2) {
                if (i + 1 < cnt) {
                    if (!get_bits(&r, 11, &v) || v >= 45 * 45) return -1;
                    out[len++] = (uint8_t)s_alnum[v / 45];
                    out[len++] = (uint8_t)s_alnum[v % 45];
                } else {
                    if (!get_bits(&r, 6, &v) || v >= 45) return -1;
                    out[len++] = (uint8_t)s_alnum[v];
                }
            }
        } else {
            for (uint32_t i = 0; i < cnt; i += 3) {
                int digits = cnt - i >= 3 ? 3 : (int)(cnt - i);
                static const int bits[4] = { 0, 4, 7, 10 }, lim[4] = { 0, 10, 100, 1000 };
                if (!get_bits(&r, bits[digits], &v) || (int)v >= lim[digits]) return -1;
                for (int k = digits - 1; k >= 0; k--) {
                    out[len + k] = (uint8_t)('0' + v % 10);
                    v /= 10;
                }
                len += digits;
            }
        }
    }
    *outLen = len;
    return 0;
}

int qr_decode_grid(QrCode *qr, uint8_t *out, int cap, int *outLen) {
    static uint8_t all[QR_MAX_CODEWORDS], cw[QR_MAX_DATA], blk[256];
    int ver, ecl = 0, mask = 0, npos, fixed = 0;
    if (qr->size < 21 || qr->size > QR_MAX_SIZE || (qr->size - 17) % 4 != 0) return -1;
    ver = (qr->size - 17) / 4;
    if (ver >= 7) {
        int v = read_version(qr);
        if (v > 0 && v != ver) { qr->ver = v; return -2; }   // sampled at the wrong size
    }
    if (!read_format(qr, &ecl, &mask)) return -1;
    qr->ver = ver;
    qr->ecl = ecl;
    qr->mask = mask;
    g_qrInfo.ver = ver;
    qr_function_map(ver, g_qrFn);
    npos = qr_data_positions(ver, g_qrFn, g_qrPos);
    int raw = qr_raw_codewords(ver);
    memset(all, 0, (size_t)raw);
    for (int i = 0; i < npos && i < raw * 8; i++) {
        int p = g_qrPos[i], x = p % qr->size, y = p / qr->size;
        if ((qr->m[p] & 1) ^ qr_mask_bit(mask, x, y)) all[i >> 3] |= (uint8_t)(0x80 >> (i & 7));
    }
    int nb = qr_num_blocks(ver, ecl), ne = qr_ecc_per_block(ver, ecl);
    int nshort = nb - raw % nb, shortLen = raw / nb - ne, ndata = qr_data_codewords(ver, ecl);
    for (int b = 0, off = 0; b < nb; b++) {
        int bl = shortLen + (b >= nshort), r;
        for (int i = 0; i < shortLen; i++) blk[i] = all[i * nb + b];
        if (b >= nshort) blk[shortLen] = all[shortLen * nb + b - nshort];
        for (int i = 0; i < ne; i++) blk[bl + i] = all[ndata + i * nb + b];
        r = qr_rs_correct(blk, bl + ne, ne);
        if (r < 0) return -1;
        fixed += r;
        memcpy(cw + off, blk, (size_t)bl);
        off += bl;
    }
    if (parse_segments(cw, ndata, out, cap, outLen) != 0) return -1;
    g_qrInfo.ecl = ecl;
    g_qrInfo.mask = mask;
    g_qrInfo.corrected = fixed;
    return 0;
}
