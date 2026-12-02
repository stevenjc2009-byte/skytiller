// qr_enc.c - QR encoder: one byte or alphanumeric segment -> codewords (+ Reed-Solomon,
// interleaved) -> grid, best of the 8 masks by penalty score.
#include <string.h>
#include "qr_int.h"

static const char s_alnum[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";

int qr_is_alnum(int c) {
    return c != 0 && strchr(s_alnum, c) != NULL;
}
static int alnum_val(int c) { return (int)(strchr(s_alnum, c) - s_alnum); }

typedef struct {
    uint8_t *buf;
    int bits, cap;   // cap in bits
} BitW;

static void put_bits(BitW *w, uint32_t v, int n) {
    for (int i = n - 1; i >= 0; i--, w->bits++) {
        if (w->bits >= w->cap) return;
        if ((v >> i) & 1) w->buf[w->bits >> 3] |= (uint8_t)(0x80 >> (w->bits & 7));
    }
}

static int payload_bits(int mode, int len) {
    return mode == 2 ? len / 2 * 11 + (len % 2) * 6 : len * 8;
}

int qr_encode(const uint8_t *data, int len, int mode, int minEcl, int minVer, int maxVer,
              int mask, QrCode *out) {
    static uint8_t cw[QR_MAX_DATA], all[QR_MAX_CODEWORDS];
    uint8_t ecc[QR_MAX_ECC];
    int m4, ver = -1, ecl = minEcl;
    if (!data || len < 0 || minEcl < 0 || minEcl > 3 || minVer < 1 || maxVer > QR_MAX_VER ||
        minVer > maxVer || mask < -1 || mask > 7)
        return -1;
    if (mode == QR_MODE_AUTO) {
        mode = QR_MODE_ALNUM;
        for (int i = 0; i < len; i++)
            if (!qr_is_alnum(data[i])) { mode = QR_MODE_BYTE; break; }
    }
    if (mode == QR_MODE_ALNUM) {
        for (int i = 0; i < len; i++)
            if (!qr_is_alnum(data[i])) return -1;
    } else if (mode != QR_MODE_BYTE) return -1;
    m4 = mode == QR_MODE_ALNUM ? 2 : 4;
    for (int v = minVer; v <= maxVer && ver < 0; v++) {
        int cc = qr_count_bits(m4, v);
        if (len >= (1 << cc)) continue;
        if (4 + cc + payload_bits(m4, len) <= qr_data_codewords(v, minEcl) * 8) ver = v;
    }
    if (ver < 0) return -1;
    {
        int need = 4 + qr_count_bits(m4, ver) + payload_bits(m4, len);
        for (int e = minEcl + 1; e <= QR_ECL_H; e++)   // more ECC for free in the same size
            if (need <= qr_data_codewords(ver, e) * 8) ecl = e;
    }
    // Data codewords: mode, count, payload, terminator, pad to a byte, pad bytes EC 11.
    int ndata = qr_data_codewords(ver, ecl);
    BitW w = { cw, 0, ndata * 8 };
    memset(cw, 0, (size_t)ndata);
    put_bits(&w, (uint32_t)m4, 4);
    put_bits(&w, (uint32_t)len, qr_count_bits(m4, ver));
    if (m4 == 2) {
        for (int i = 0; i + 1 < len; i += 2)
            put_bits(&w, (uint32_t)(alnum_val(data[i]) * 45 + alnum_val(data[i + 1])), 11);
        if (len % 2) put_bits(&w, (uint32_t)alnum_val(data[len - 1]), 6);
    } else {
        for (int i = 0; i < len; i++) put_bits(&w, data[i], 8);
    }
    put_bits(&w, 0, 4);
    w.bits = (w.bits + 7) & ~7;
    for (int i = w.bits / 8, k = 0; i < ndata; i++, k++) cw[i] = k % 2 ? 0x11 : 0xEC;
    // Blocks: the short ones first; interleave data bytes, then ECC bytes, column by column.
    int nb = qr_num_blocks(ver, ecl), ne = qr_ecc_per_block(ver, ecl), raw = qr_raw_codewords(ver);
    int nshort = nb - raw % nb, shortLen = raw / nb - ne, n = 0;
    for (int i = 0; i <= shortLen; i++)
        for (int b = 0, off = 0; b < nb; b++) {
            int bl = shortLen + (b >= nshort);
            if (i < bl) all[n++] = cw[off + i];
            off += bl;
        }
    for (int b = 0, off = 0; b < nb; b++) {
        int bl = shortLen + (b >= nshort);
        qr_rs_encode(cw + off, bl, ne, ecc);
        for (int i = 0; i < ne; i++) all[ndata + i * nb + b] = ecc[i];
        off += bl;
    }
    // Grid: patterns, data bits in reading order (remainder bits stay light), then the mask.
    int size = qr_size(ver), npos;
    out->ver = ver;
    out->size = size;
    out->ecl = ecl;
    qr_draw_patterns(ver, out->m);
    qr_function_map(ver, g_qrFn);
    npos = qr_data_positions(ver, g_qrFn, g_qrPos);
    for (int i = 0; i < npos && i < raw * 8; i++)
        out->m[g_qrPos[i]] = (uint8_t)((all[i >> 3] >> (7 - (i & 7))) & 1);
    qr_put_version(ver, out->m);
    int best = mask, lo = mask < 0 ? 0 : mask, hi = mask < 0 ? 7 : mask;
    long bestP = -1;
    for (int k = lo; k <= hi; k++) {
        for (int i = 0; i < npos; i++) {
            int x = g_qrPos[i] % size, y = g_qrPos[i] / size;
            out->m[g_qrPos[i]] ^= (uint8_t)qr_mask_bit(k, x, y);
        }
        qr_put_format(size, out->m, ecl, k);
        long p = qr_penalty(size, out->m);
        if (bestP < 0 || p < bestP) { bestP = p; best = k; }
        for (int i = 0; i < npos; i++) {   // undo
            int x = g_qrPos[i] % size, y = g_qrPos[i] / size;
            out->m[g_qrPos[i]] ^= (uint8_t)qr_mask_bit(k, x, y);
        }
    }
    for (int i = 0; i < npos; i++) {
        int x = g_qrPos[i] % size, y = g_qrPos[i] / size;
        out->m[g_qrPos[i]] ^= (uint8_t)qr_mask_bit(best, x, y);
    }
    qr_put_format(size, out->m, ecl, best);
    out->mask = best;
    return 0;
}
