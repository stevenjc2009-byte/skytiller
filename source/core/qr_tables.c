// qr_tables.c - QR capacity tables (ISO/IEC 18004 table 9), alignment pattern positions and
// the BCH-coded format (15,5) and version (18,6) information words.
#include "qr_int.h"

// ECC codewords per block and number of blocks, [ecl L,M,Q,H][version 1..40].
static const uint8_t s_eccPerBlock[4][40] = {
    { 7, 10, 15, 20, 26, 18, 20, 24, 30, 18, 20, 24, 26, 30, 22, 24, 28, 30, 28, 28,
      28, 28, 30, 30, 26, 28, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30 },
    { 10, 16, 26, 18, 24, 16, 18, 22, 22, 26, 30, 22, 22, 24, 24, 28, 28, 26, 26, 26,
      26, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28 },
    { 13, 22, 18, 26, 18, 24, 18, 22, 20, 24, 28, 26, 24, 20, 30, 24, 28, 28, 26, 30,
      28, 30, 30, 30, 30, 28, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30 },
    { 17, 28, 22, 16, 22, 28, 26, 26, 24, 28, 24, 28, 22, 24, 24, 30, 28, 28, 26, 28,
      30, 24, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30 },
};
static const uint8_t s_numBlocks[4][40] = {
    { 1, 1, 1, 1, 1, 2, 2, 2, 2, 4, 4, 4, 4, 4, 6, 6, 6, 6, 7, 8,
      8, 9, 9, 10, 12, 12, 12, 13, 14, 15, 16, 17, 18, 19, 19, 20, 21, 22, 24, 25 },
    { 1, 1, 1, 2, 2, 4, 4, 4, 5, 5, 5, 8, 9, 9, 10, 10, 11, 13, 14, 16,
      17, 17, 18, 20, 21, 23, 25, 26, 28, 29, 31, 33, 35, 37, 38, 40, 43, 45, 47, 49 },
    { 1, 1, 2, 2, 4, 4, 6, 6, 8, 8, 8, 10, 12, 16, 12, 17, 16, 18, 21, 20,
      23, 23, 25, 27, 29, 34, 34, 35, 38, 40, 43, 45, 48, 51, 53, 56, 59, 62, 65, 68 },
    { 1, 1, 2, 4, 4, 4, 5, 6, 8, 8, 11, 11, 16, 16, 18, 16, 19, 21, 25, 25,
      25, 34, 30, 32, 35, 37, 40, 42, 45, 48, 51, 54, 57, 60, 63, 66, 70, 74, 77, 81 },
};

int qr_size(int ver) { return ver * 4 + 17; }

int qr_raw_codewords(int ver) {
    int bits = (16 * ver + 128) * ver + 64;   // all modules minus finders, timing, format
    if (ver >= 2) {
        int na = ver / 7 + 2;
        bits -= (25 * na - 10) * na - 55;     // alignment patterns (less their timing overlap)
        if (ver >= 7) bits -= 36;             // two version blocks
    }
    return bits / 8;
}

int qr_ecc_per_block(int ver, int ecl) { return s_eccPerBlock[ecl][ver - 1]; }
int qr_num_blocks(int ver, int ecl) { return s_numBlocks[ecl][ver - 1]; }

int qr_data_codewords(int ver, int ecl) {
    return qr_raw_codewords(ver) - qr_ecc_per_block(ver, ecl) * qr_num_blocks(ver, ecl);
}

int qr_align_pos(int ver, int *pos) {
    if (ver < 2) return 0;
    int na = ver / 7 + 2, size = qr_size(ver);
    int step = ver == 32 ? 26 : (ver * 4 + na * 2 + 1) / (na * 2 - 2) * 2;
    pos[0] = 6;
    for (int i = na - 1, p = size - 7; i >= 1; i--, p -= step) pos[i] = p;
    return na;
}

int qr_count_bits(int mode, int ver) {
    int k = ver < 10 ? 0 : ver < 27 ? 1 : 2;
    switch (mode) {
    case 1: return (const int[]){ 10, 12, 14 }[k];   // numeric
    case 2: return (const int[]){ 9, 11, 13 }[k];    // alphanumeric
    case 4: return (const int[]){ 8, 16, 16 }[k];    // byte
    case 8: return (const int[]){ 8, 10, 12 }[k];    // kanji
    default: return 0;
    }
}

static const int s_eclBits[4] = { 1, 0, 3, 2 };   // L M Q H as written in the format word

uint32_t qr_format_bits(int ecl, int mask) {
    uint32_t data = (uint32_t)(s_eclBits[ecl] << 3 | mask), rem = data;
    for (int i = 0; i < 10; i++) rem = (rem << 1) ^ ((rem >> 9) * 0x537u);
    return ((data << 10) | (rem & 0x3FFu)) ^ 0x5412u;
}

uint32_t qr_version_bits(int ver) {
    uint32_t rem = (uint32_t)ver;
    for (int i = 0; i < 12; i++) rem = (rem << 1) ^ ((rem >> 11) * 0x1F25u);
    return ((uint32_t)ver << 12) | (rem & 0xFFFu);
}

static int popcount32(uint32_t v) {
    int n = 0;
    while (v) { v &= v - 1; n++; }
    return n;
}

int qr_format_decode(uint32_t bits, int *ecl, int *mask) {
    int best = 99;
    for (int e = 0; e < 4; e++)
        for (int k = 0; k < 8; k++) {
            int d = popcount32((bits ^ qr_format_bits(e, k)) & 0x7FFFu);
            if (d < best) { best = d; *ecl = e; *mask = k; }
        }
    return best <= 3 ? best : -1;
}

int qr_version_decode(uint32_t bits) {
    int best = 99, ver = -1;
    for (int v = 7; v <= QR_MAX_VER; v++) {
        int d = popcount32((bits ^ qr_version_bits(v)) & 0x3FFFFu);
        if (d < best) { best = d; ver = v; }
    }
    return best <= 3 ? ver : -1;
}

// Most alphanumeric characters one code of this version / ECC level holds (0 = bad arguments).
int qr_alnum_capacity(int ver, int ecl) {
    if (ver < 1 || ver > QR_MAX_VER || ecl < QR_ECL_L || ecl > QR_ECL_H) return 0;
    int bits = qr_data_codewords(ver, ecl) * 8 - 4 - qr_count_bits(2, ver);
    return bits < 0 ? 0 : bits / 11 * 2 + (bits % 11 >= 6);
}
