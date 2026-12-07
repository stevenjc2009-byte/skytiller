// blueprint_qr.c - a design packed into QR code text and back (format: blueprint_qr.h).
#include <math.h>
#include <string.h>
#include "blueprint_qr.h"
#include "blueprint.h"
#include "blueprint_join.h"
#include "parts.h"
#include "paint.h"
#include "part_flip.h"
#include "simint.h"

#define POS_SCALE 1024.0f
#define POS_BITS 20
#define FORMAT 6        // 6 = a part turned upside down (written only then): as 5 (part_flip.h); 1 = up to 64 parts, no sizes (still read); 2 = 7-bit indices + sizes;
                        // 3 = several pieces (written only then): root flag + place of each root;
                        // 4 = painted (written only then): format 3 plus the paint of each part (4 bits:
                        //     colour + stripe); 5 = a pattern past the stripe (written only then): as 4,
                        //     the whole paint byte in 6 bits (bits 6..7 are always 0, paint.h)
#define PACK_MAX 1400   // bytes; 120 worst-case parts need ~1364 painted (format 4), ~1394 patterned (5)
#define OFF_SCALE 8192.0f   // offsets to 0.00012 m, as fine as the slot files keep them
#define OFF_BITS 21
#define SIZE_SCALE 128.0f   // part width / height to 1/128 m, 11 bits = up to 16 m
#define SIZE_BITS 11
#define FILL_BITS 10        // emptyFrac in 1/1023

_Static_assert(CRAFT_MAX_PARTS <= 128, "QR format 2 keeps part counts / indices in 7 bits");

static int idx_bits(int fmt) { return fmt == 1 ? 6 : 7; }
static int paint_bits(int fmt) { return fmt >= 5 ? 6 : 4; }

// Format 5 only when a part has a pattern a format-4 reader would lose: older games still read the rest.
static int patterned(const Craft *bp) {
    for (int i = 0; i < bp->nparts; i++)
        if (paint_pattern(bp->parts[i].paint) > PAT_STRIPE) return 1;
    return 0;
}

static uint32_t q_size(float v) {
    float q = roundf(v * SIZE_SCALE);
    return q < 0.0f ? 0u : q > (float)((1 << SIZE_BITS) - 1) ? (1u << SIZE_BITS) - 1u : (uint32_t)q;
}

static const char s_b45[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";

typedef struct {
    uint8_t *buf;
    int pos, cap;   // bits
} Bits;

static void put(Bits *b, uint32_t v, int n) {   // past the cap nothing is written but pos keeps counting: the size a design needs
    for (int i = n - 1; i >= 0; i--, b->pos++)
        if (b->pos < b->cap && ((v >> i) & 1u)) b->buf[b->pos >> 3] |= (uint8_t)(0x80 >> (b->pos & 7));
}

static int get(Bits *b, int n, uint32_t *v) {
    if (b->pos + n > b->cap) return 0;
    *v = 0;
    for (int i = 0; i < n; i++, b->pos++)
        *v = (*v << 1) | (uint32_t)((b->buf[b->pos >> 3] >> (7 - (b->pos & 7))) & 1);
    return 1;
}

static unsigned crc16(const uint8_t *d, int n) {
    unsigned c = 0xFFFF;
    for (int i = 0; i < n; i++) {
        c ^= (unsigned)d[i] << 8;
        for (int k = 0; k < 8; k++) c = ((c << 1) ^ ((c & 0x8000) ? 0x1021u : 0u)) & 0xFFFFu;
    }
    return c;
}

static int name_char_ok(int c) { return c > 0x20 && c < 0x7F; }

// Bit stream of the design (+ CRC) into out; returns bytes, or PKR_EMPTY (no parts / too many), PKR_BAD (a part
// the format cannot hold) or PKR_BIG (more than PACK_MAX bytes; *need = the bytes it would take, CRC included).
enum { PKR_EMPTY = -1, PKR_BAD = -2, PKR_BIG = -3 };
static int pack_bytes(const Craft *bp, const char *name, uint8_t *out, int *need) {
    Bits b = { out, 0, PACK_MAX * 8 };
    char nm[sizeof bp->name];
    int n = bp->nparts, len, fmt = craft_has_vflip(bp) ? 6 : craft_painted(bp) ? (patterned(bp) ? 5 : 4) : bpj_pieces(bp, NULL) > 1 ? 3 : 2;
    if (n < 1 || n > CRAFT_MAX_PARTS) return PKR_EMPTY;
    memset(out, 0, PACK_MAX);
    const char *src = name ? name : bp->name;
    memset(nm, 0, sizeof nm);
    for (len = 0; len < (int)sizeof nm - 1 && src[len]; len++) nm[len] = src[len];
    for (len = 0; nm[len]; len++)
        if (!name_char_ok((unsigned char)nm[len])) nm[len] = '_';
    put(&b, (uint32_t)fmt, 4);
    put(&b, (uint32_t)(n - 1), idx_bits(fmt));
    put(&b, (uint32_t)len, 4);
    for (int i = 0; i < len; i++) put(&b, (uint32_t)nm[i], 7);
    for (int i = 0; i < n; i++) {
        const Part *p = &bp->parts[i];
        float q = roundf(p->attOff * OFF_SCALE);
        if (!part_buildable(p->def) || p->stage < -1 || p->stage >= CRAFT_MAX_PARTS ||
            !isfinite(p->attOff) || fabsf(q) > 64.0f * OFF_SCALE)
            return PKR_BAD;
        put(&b, p->def, 8);
        if (fmt >= 3) {
            if (i > 0) put(&b, p->parent < 0, 1);
            if (p->parent < 0) {
                if (fabsf(p->x) > 200.0f || fabsf(p->y) > 200.0f) return PKR_BAD;
                put(&b, (uint32_t)lroundf(p->x * POS_SCALE) & ((1u << POS_BITS) - 1u), POS_BITS);
                put(&b, (uint32_t)lroundf(p->y * POS_SCALE) & ((1u << POS_BITS) - 1u), POS_BITS);
            }
        }
        if (p->parent >= 0) {
            if ( p->parent >= i || p->attach > ATT_SIDE_R) return PKR_BAD;
            put(&b, p->parent == i - 1, 1);
            if (p->parent != i - 1) put(&b, (uint32_t)p->parent, idx_bits(fmt));
            put(&b, p->attach, 3);
        }
        put(&b, p->flip != 0, 1);
        int same = i > 0 && p->stage == bp->parts[i - 1].stage;
        put(&b, (uint32_t)same, 1);
        if (!same) put(&b, (uint32_t)(p->stage + 1), 7);
        put(&b, q != 0.0f, 1);
        if (q != 0.0f) put(&b, (uint32_t)(int32_t)q & ((1u << OFF_BITS) - 1u), OFF_BITS);
        uint32_t sw = q_size(p->sizeW), sh = q_size(p->sizeH);
        put(&b, sw || sh, 1);
        if (sw || sh) { put(&b, sw, SIZE_BITS); put(&b, sh, SIZE_BITS); }
        uint32_t ef = (uint32_t)roundf(fminf(fmaxf(p->emptyFrac, 0.0f), 1.0f) * 1023.0f);
        put(&b, ef != 0, 1);
        if (ef) put(&b, ef, FILL_BITS);
        if (fmt >= 4) {
            if (!paint_ok(p->paint)) return PKR_BAD;
            put(&b, p->paint != 0, 1);
            if (p->paint) put(&b, p->paint, paint_bits(fmt));   // format 4: no pattern past the stripe
        }
    }
    int bytes = (b.pos + 7) / 8;
    if (need) *need = bytes + 2;
    if (bytes + 2 > PACK_MAX) return PKR_BIG;
    unsigned c = crc16(out, bytes);
    out[bytes] = (uint8_t)(c >> 8);
    out[bytes + 1] = (uint8_t)c;
    return bytes + 2;
}

int bpqr_pack(const Craft *bp, const char *name, char *text, int cap) {
    static uint8_t raw[PACK_MAX];
    int n = pack_bytes(bp, name, raw, NULL), k = (int)strlen(BPQR_PREFIX);
    if (n < 0 || k + (n / 2) * 3 + (n % 2) * 2 + 1 > cap) return -1;
    memcpy(text, BPQR_PREFIX, (size_t)k);
    for (int i = 0; i < n; i += 2) {
        unsigned v = i + 1 < n ? (unsigned)raw[i] * 256u + raw[i + 1] : raw[i];
        int chars = i + 1 < n ? 3 : 2;
        for (int c = 0; c < chars; c++, v /= 45) text[k++] = s_b45[v % 45];
    }
    text[k] = 0;
    return k;
}

static int b45_val(int c) {
    const char *p = c ? strchr(s_b45, c) : NULL;
    return p ? (int)(p - s_b45) : -1;
}

// Base45 text -> bytes; returns the byte count or -1.
static int unbase45(const char *t, int len, uint8_t *out, int cap) {
    int n = 0;
    if (len % 3 == 1) return -1;
    for (int i = 0; i < len; i += 3) {
        int chars = len - i >= 3 ? 3 : 2;
        unsigned v = 0, m = 1;
        for (int c = 0; c < chars; c++, m *= 45) {
            int d = b45_val((unsigned char)t[i + c]);
            if (d < 0) return -1;
            v += (unsigned)d * m;
        }
        if (v > (chars == 3 ? 0xFFFFu : 0xFFu) || n + chars - 1 > cap) return -1;
        if (chars == 3) out[n++] = (uint8_t)(v >> 8);
        out[n++] = (uint8_t)v;
    }
    return n;
}

static float unpos(uint32_t v) {
    return (float)((int32_t)(v << (32 - POS_BITS)) >> (32 - POS_BITS)) / POS_SCALE;
}

static int unpack_parts(Bits *b, Craft *bp, int n, int fmt) {
    for (int i = 0; i < n; i++) {
        Part *p = &bp->parts[i];
        uint32_t def, v, parent = 0, attach = ATT_ROOT, flip, same, stage, nz, off = 0;
        uint32_t root = i == 0, rx = 0, ry = 0;
        if (!get(b, 8, &def) || def >= P_COUNT || !part_buildable((int)def)) return -1;
        if (fmt >= 3 && ((i > 0 && !get(b, 1, &root)) ||
                         (root && (!get(b, POS_BITS, &rx) || !get(b, POS_BITS, &ry)))))
            return -1;
        if (!root) {
            if (!get(b, 1, &v)) return -1;
            if (v) parent = (uint32_t)(i - 1);
            else if (!get(b, idx_bits(fmt), &parent) || (int)parent >= i) return -1;
            if (!get(b, 3, &attach) || attach > ATT_SIDE_R) return -1;
        }
        if (!get(b, 1, &flip) || !get(b, 1, &same)) return -1;
        if (same && i == 0) return -1;
        if (same) stage = (uint32_t)(bp->parts[i - 1].stage + 1);
        else if (!get(b, 7, &stage) || stage > CRAFT_MAX_PARTS) return -1;
        if (!get(b, 1, &nz) || (nz && !get(b, OFF_BITS, &off))) return -1;
        int32_t q = (int32_t)(off << (32 - OFF_BITS)) >> (32 - OFF_BITS);   // sign-extend
        if (nz && (q == 0 || q > 64 * 8192 || q < -64 * 8192)) return -1;   // |offset| <= 64 m
        uint32_t sized = 0, sw = 0, sh = 0, filled = 0, ef = 0;
        if (fmt >= 2) {
            if (!get(b, 1, &sized) || (sized && (!get(b, SIZE_BITS, &sw) || !get(b, SIZE_BITS, &sh))))
                return -1;
            if (sized && sw == 0 && sh == 0) return -1;   // the packer writes no flag for that
            if (!get(b, 1, &filled) || (filled && (!get(b, FILL_BITS, &ef) || ef == 0 || ef > 1023)))
                return -1;
        }
        uint32_t painted = 0, paint = 0;
        if (fmt >= 4 && (!get(b, 1, &painted) || (painted && (!get(b, paint_bits(fmt), &paint) || paint == 0 || !paint_ok(paint)))))
            return -1;
        memset(p, 0, sizeof *p);
        p->def = (uint8_t)def;
        p->paint = (uint8_t)paint;
        p->parent = (int8_t)(root ? -1 : (int)parent);
        p->attach = (uint8_t)attach;
        p->x = unpos(rx);   // only a root keeps these: the layout places the rest
        p->y = unpos(ry);
        if (root && (fabsf(p->x) > 200.0f || fabsf(p->y) > 200.0f)) return -1;   // as the save refuses
        p->flip = (uint8_t)flip;
        if (flip_legacy_clear(FLIPSRC_QR, fmt)) flip_clear_part(p);   // before format 5 a stack flip was a left-right mirror
        p->attOff = (float)q / OFF_SCALE;
        p->stage = (int8_t)((int)stage - 1);
        p->sizeW = (float)sw / SIZE_SCALE;
        p->sizeH = (float)sh / SIZE_SCALE;
        p->emptyFrac = (float)ef / 1023.0f;
        // a size or fill only means something on the part kinds the builder lets you resize / fill: the
        // text loader drops the rest, so a hand-made code must not give an engine a 9 m box either
        if (!part_resizable(def)) p->sizeW = p->sizeH = 0.0f;
        else if (g_parts[def].kind == PK_SHELL) {   // part_set_size's shell limits
            if (p->sizeW > 0.0f) p->sizeW = clampf(p->sizeW, 0.5f, 2.4f);
            if (p->sizeH > 0.0f) p->sizeH = clampf(p->sizeH, SHELL_H_MIN, FAIRING_MAX_H);
        }
        if (!part_fillable(def)) p->emptyFrac = 0.0f;
        part_size_normalise(p);
        p->fuel = part_fill0(p);
        p->temp = SIM_T_SPAWN;
        p->exposed = 1.0f;
    }
    return 0;
}

int bpqr_unpack(const char *text, int len, Craft *bp) {
    static uint8_t raw[PACK_MAX];
    int k = (int)strlen(BPQR_PREFIX), n;
    uint32_t fmt, np, nl, ch;
    blueprint_clear(bp);
    if (!text || len < k || memcmp(text, BPQR_PREFIX, (size_t)k) != 0) return -1;
    n = unbase45(text + k, len - k, raw, PACK_MAX);
    if (n < 3 || crc16(raw, n - 2) != ((unsigned)raw[n - 2] << 8 | raw[n - 1])) return -1;
    Bits b = { raw, 0, (n - 2) * 8 };
    if (!get(&b, 4, &fmt) || fmt < 1 || fmt > FORMAT || !get(&b, idx_bits((int)fmt), &np) ||
        (int)np + 1 > CRAFT_MAX_PARTS || !get(&b, 4, &nl))
        return -1;
    for (uint32_t i = 0; i < nl; i++) {
        if (!get(&b, 7, &ch) || !name_char_ok((int)ch)) { blueprint_clear(bp); return -1; }
        bp->name[i] = (char)ch;
    }
    bp->name[nl] = 0;
    if (nl == 0) strcpy(bp->name, "ROCKET");
    if (unpack_parts(&b, bp, (int)np + 1, (int)fmt) != 0 ||
        (b.cap - b.pos) >= 8) {   // the stream must end in this last byte
        blueprint_clear(bp);
        return -1;
    }
    uint32_t pad;
    if (b.cap > b.pos && (!get(&b, b.cap - b.pos, &pad) || pad != 0)) {
        blueprint_clear(bp);
        return -1;
    }
    bp->nparts = (int)np + 1;
    blueprint_layout(bp);
    return 0;
}

int bpqr_make_code(const Craft *bp, const char *name, int maxVer, QrCode *out) {
    static char text[BPQR_TEXT_MAX];
    int n = bpqr_pack(bp, name, text, (int)sizeof text);
    if (n < 0) return -1;
    if (qr_encode((const uint8_t *)text, n, QR_MODE_ALNUM, QR_ECL_M, 1, maxVer, -1, out) == 0)
        return 0;
    return qr_encode((const uint8_t *)text, n, QR_MODE_ALNUM, QR_ECL_L, 1, maxVer, -1, out);
}

// Why a design has no code (the builder shows it), with the exact sizes. Same limits as bpqr_make_code.
int bpqr_fit(const Craft *bp, const char *name, int maxVer, BpqrFit *fit) {
    static uint8_t raw[PACK_MAX];
    BpqrFit f = { BPQR_FIT_OK, 0, 0, 0 };
    int need = 0, n = pack_bytes(bp, name, raw, &need), k = (int)strlen(BPQR_PREFIX);
    f.maxChars = qr_alnum_capacity(maxVer, QR_ECL_L);
    if (n == PKR_EMPTY) f.reason = bp->nparts > CRAFT_MAX_PARTS ? BPQR_FIT_TOO_MANY : BPQR_FIT_EMPTY;
    else if (n == PKR_BAD) f.reason = BPQR_FIT_BAD_PART;
    else {
        f.bytes = need;
        f.chars = k + (need / 2) * 3 + (need % 2) * 2;
        if (f.chars > f.maxChars) f.reason = BPQR_FIT_TOO_BIG;
    }
    if (fit) *fit = f;
    return f.reason;
}
