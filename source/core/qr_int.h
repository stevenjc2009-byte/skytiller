// qr_int.h - internals shared by the qr_*.c files (see qr.h).
#ifndef SKY_QR_INT_H
#define SKY_QR_INT_H

#include <stdint.h>
#include "qr.h"

#define QR_MAX_ECC 30        // ECC codewords per block, any version / level
#define QR_MAX_CODEWORDS 3706   // all codewords of version 40

// qr_rs.c - Reed-Solomon over GF(256), polynomial x^8+x^4+x^3+x^2+1, generator roots a^0..
void qr_rs_encode(const uint8_t *data, int n, int ecc, uint8_t *out);   // out: ecc bytes
// Correct a block of n bytes (data then ecc) in place. Returns bytes fixed, -1 uncorrectable.
int qr_rs_correct(uint8_t *block, int n, int ecc);

// qr_tables.c
int qr_size(int ver);
int qr_raw_codewords(int ver);              // codewords the grid holds (data + ecc)
int qr_ecc_per_block(int ver, int ecl);
int qr_num_blocks(int ver, int ecl);
int qr_data_codewords(int ver, int ecl);
int qr_align_pos(int ver, int *pos);        // centre coordinates (<= 7), returns how many
int qr_count_bits(int mode, int ver);       // character-count field width (mode = 1,2,4,8)
uint32_t qr_format_bits(int ecl, int mask); // 15 bits, mask pattern 0x5412 applied
uint32_t qr_version_bits(int ver);          // 18 bits (ver >= 7)
// Closest valid word (Hamming distance <= 3); -1 if none that close.
int qr_format_decode(uint32_t bits, int *ecl, int *mask);
int qr_version_decode(uint32_t bits);

// qr_matrix.c
// fn[y * size + x] = 1 on finder / separator / timing / alignment / format / version modules.
void qr_function_map(int ver, uint8_t *fn);
// Draw the fixed patterns of `ver` into m (format / version areas left to qr_put_format).
void qr_draw_patterns(int ver, uint8_t *m);
void qr_put_format(int size, uint8_t *m, int ecl, int mask);
void qr_put_version(int ver, uint8_t *m);
// Module of format bit i (0..14) in copy 0 (round the top-left finder) or 1 (split TR / BL),
// and of version bit i (0..17) in copy 0 (top-right block) or 1 (bottom-left block).
void qr_format_xy(int size, int copy, int i, int *x, int *y);
void qr_version_xy(int size, int copy, int i, int *x, int *y);
int qr_mask_bit(int mask, int x, int y);    // 1 = this module is inverted by the mask
// Module indices (y * size + x) of the data bits in reading order. Returns how many.
int qr_data_positions(int ver, const uint8_t *fn, uint16_t *pos);
long qr_penalty(int size, const uint8_t *m);

// qr_scan.c / qr_grid.c
typedef struct { float x, y, ms; int n; } QrFinder;   // centre (px), module size, rows merged
// Binarised picture, 1 = dark. grey / thr (one threshold per blk x blk block, bw blocks a row) let the
// sampler read soft values between pixels; NULL = binary only.
typedef struct { const uint8_t *bin; int w, h; const uint8_t *grey, *thr; int bw, blk; } QrBin;
// Sample and decode the code whose top-left / top-right / bottom-left finders these are.
int qr_grid_try(const QrBin *b, const QrFinder *tl, const QrFinder *tr, const QrFinder *bl,
                uint8_t *out, int cap, int *outLen);

// Shared work buffers (single-threaded use of the encoder / decoder at a time).
extern uint8_t g_qrFn[QR_MAX_SIZE * QR_MAX_SIZE];
extern uint16_t g_qrPos[QR_MAX_SIZE * QR_MAX_SIZE];

#endif
