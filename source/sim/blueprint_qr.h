// blueprint_qr.h - a design as QR code text and back (builder SHARE AS QR / SCAN QR).
// Text: "SKYT1:" + base45 (RFC 9285 alphabet = the QR alphanumeric set, so the code uses the
// dense alphanumeric mode and any phone reader shows plain text) of a packed bit stream:
//   4 bits format (2; 3 = a design in several pieces, 4 = a painted design: as 3 and after each
//   part 1 bit "painted" then 4 bits paint (paint.h); 5 = patterned paint: the whole 6-bit paint
//   byte; 6 = a design with a flipped part (vertical flip); see blueprint_qr.c), 7 bits parts-1, 4 bits name length, 7 bits per name character, then
//   per part: 8 bits part id (PartId, append-only so ids are stable); parts after the root:
//   1 bit "parent is the part before" else 7 bits parent, 3 bits attach; every part:
//   1 bit flip, 1 bit "same stage as the part before" else 7 bits stage+1, 1 bit "offset
//   non-zero" then 21 bits signed offset in 1/8192 m, 1 bit "own size" then 11 + 11 bits
//   sizeW / sizeH in 1/128 m, 1 bit "part empty" then 10 bits emptyFrac in 1/1023; zero
//   bits to a byte; CRC-16/CCITT. Format 1 (2026-12-02 first release: 6-bit counts and
//   parents, no size / fill bits) is still read.
// Not versioned (decided 2026-12-07, auqr): a tank hung on the side of a tank is still format 2 (text version 2). Release
// 0.3.1 reads and flies it; only a new field earns a new format number (paint = 4, pattern = 5, flip = 6).
// Decoding checks everything blueprint_load() checks, plus the CRC, the exact length, the
// format number and that every part id is a buildable part.
#ifndef SKY_BLUEPRINT_QR_H
#define SKY_BLUEPRINT_QR_H

#include "craft.h"
#include "../core/qr.h"

#define BPQR_PREFIX "SKYT1:"
#define BPQR_TEXT_MAX 2200   // 120 parts (CRAFT_MAX_PARTS) at worst ~1394 bytes (blueprint_qr.c PACK_MAX 1400) -> ~2100 characters

// Design -> text (NUL-terminated). `name` overrides bp->name when not NULL (spaces become
// '_'). Returns the length, or -1 (no parts / too many / does not fit `cap`).
int bpqr_pack(const Craft *bp, const char *name, char *text, int cap);

// Text -> design (laid out, ready for the builder). Returns 0, or -1 (anything wrong:
// bp is left cleared).
int bpqr_unpack(const char *text, int len, Craft *bp);

// Design -> QR code no bigger than version maxVer: the lowest version that fits at ECC
// level M (raised to Q / H while it still fits), else at level L. Returns 0, or -1.
int bpqr_make_code(const Craft *bp, const char *name, int maxVer, QrCode *out);

// Why bpqr_make_code(bp, name, maxVer) would fail, with the exact sizes (decided 2026-12-07, auqr): a design that
// does not fit is REFUSED with its size, never split or squeezed (a new packing would need a new format number, and
// the reader does not join several codes). The most that ever fits is what version maxVer holds, about 1590
// characters at version 23 (the top screen's limit), well under what PACK_MAX would let a 120-part design take.
typedef struct {
    int reason;     // BPQR_FIT_*
    int bytes;      // packed size incl. CRC (TOO_BIG: what it would take; 0 when the parts are refused first)
    int chars;      // its text length (prefix + base45)
    int maxChars;   // most characters version maxVer holds (ECC level L, the smallest)
} BpqrFit;
enum { BPQR_FIT_OK = 0, BPQR_FIT_EMPTY, BPQR_FIT_TOO_MANY, BPQR_FIT_BAD_PART, BPQR_FIT_TOO_BIG };
int bpqr_fit(const Craft *bp, const char *name, int maxVer, BpqrFit *fit);   // returns fit->reason

#endif
