// qr.h - QR Code (ISO/IEC 18004 model 2) encoder and decoder, written from scratch.
// Encoder: numeric-free subset (byte and alphanumeric segments), versions 1..40, ECC L/M/Q/H,
// all 8 masks with the standard penalty score. Decoder: from a module grid (qr_decode_grid)
// or from a grey camera picture (qr_scan: binarise, find the three finder patterns, sample the
// grid through a perspective transform, unmask, Reed-Solomon correct). Reads numeric,
// alphanumeric and byte segments (ECI / structured-append headers skipped).
// Files: qr_rs.c (GF(256) Reed-Solomon), qr_tables.c (capacities, BCH format / version info),
// qr_matrix.c (function patterns, placement, masks), qr_enc.c, qr_dec.c (grid -> bytes),
// qr_scan.c (picture -> finder patterns), qr_grid.c (finders -> grid -> bytes).
#ifndef SKY_QR_H
#define SKY_QR_H

#include <stdint.h>

#define QR_MAX_VER 40
#define QR_MAX_SIZE (QR_MAX_VER * 4 + 17)   // 177 modules a side
#define QR_MAX_DATA 2956                    // data codewords of version 40-L

enum { QR_ECL_L = 0, QR_ECL_M, QR_ECL_Q, QR_ECL_H };
enum { QR_MODE_AUTO = 0, QR_MODE_BYTE, QR_MODE_ALNUM };

typedef struct {
    int ver;     // 1..40
    int size;    // ver * 4 + 17
    int ecl;     // QR_ECL_*
    int mask;    // 0..7
    uint8_t m[QR_MAX_SIZE * QR_MAX_SIZE];   // m[y * size + x]: 1 = dark module
} QrCode;

// Encode len bytes as one segment. mode QR_MODE_AUTO picks alphanumeric when every byte is in
// the 45-character set (0-9 A-Z space $%*+-./:), else byte mode. Picks the smallest version in
// minVer..maxVer that fits at minEcl, then raises the ECC level while it still fits in that
// version. mask -1 = best by penalty, 0..7 forces one. Returns 0, or -1 (does not fit / bad args).
int qr_encode(const uint8_t *data, int len, int mode, int minEcl, int minVer, int maxVer,
              int mask, QrCode *out);

// Decode a sampled module grid (qr->size, qr->m; ver/ecl/mask are filled in from the
// format / version information). Writes up to cap bytes of the payload to out and its length
// to *outLen. Returns 0, or -1 (format unreadable, too many errors, bad segment data).
int qr_decode_grid(QrCode *qr, uint8_t *out, int cap, int *outLen);

// Find and decode one QR code in a grey picture (w x h, 0 = black, row stride w).
// work: caller memory of qr_scan_work_size(w, h) bytes (the binarised picture + tables).
// Returns 0 (payload in out / *outLen), -1 none found or unreadable.
int qr_scan_work_size(int w, int h);

// Most alphanumeric characters a code of this version (1..40) and ECC level can hold; 0 for bad arguments.
int qr_alnum_capacity(int ver, int ecl);
int qr_scan(const uint8_t *grey, int w, int h, uint8_t *work, uint8_t *out, int cap, int *outLen);

// Statistics of the last successful qr_scan / qr_decode_grid (for logs and tests).
typedef struct {
    int ver, ecl, mask;
    int corrected;   // Reed-Solomon byte errors fixed
} QrInfo;
extern QrInfo g_qrInfo;

// Is c in the alphanumeric set?
int qr_is_alnum(int c);

#endif
