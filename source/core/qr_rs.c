// qr_rs.c - Reed-Solomon codes over GF(256) for QR (field polynomial 0x11D, generator
// roots a^0 .. a^(ecc-1)). Encoding: polynomial division by the generator. Decoding:
// syndromes, Berlekamp-Massey error locator, Chien search, Forney magnitudes.
#include <string.h>
#include "qr_int.h"

static uint8_t s_exp[512], s_log[256];
static int s_ready;

static void gf_init(void) {
    int x = 1;
    if (s_ready) return;
    for (int i = 0; i < 255; i++) {
        s_exp[i] = (uint8_t)x;
        s_log[x] = (uint8_t)i;
        x <<= 1;
        if (x & 0x100) x ^= 0x11D;
    }
    for (int i = 255; i < 512; i++) s_exp[i] = s_exp[i - 255];
    s_ready = 1;
}

static uint8_t gmul(uint8_t a, uint8_t b) {
    if (!a || !b) return 0;
    return s_exp[s_log[a] + s_log[b]];
}
static uint8_t gdiv(uint8_t a, uint8_t b) {   // b != 0
    if (!a) return 0;
    return s_exp[s_log[a] + 255 - s_log[b]];
}
static uint8_t gpow(int e) {   // a^e, any e >= 0
    return s_exp[e % 255];
}

// Generator polynomial (x - a^0)(x - a^1)...(x - a^(ecc-1)), highest power first, monic:
// g[0] = 1, g[1..ecc].
static void rs_generator(int ecc, uint8_t *g) {
    memset(g, 0, (size_t)ecc + 1);
    g[0] = 1;
    for (int i = 0; i < ecc; i++) {
        uint8_t r = gpow(i);
        for (int j = i + 1; j > 0; j--) g[j] = (uint8_t)(g[j] ^ gmul(g[j - 1], r));
    }
}

void qr_rs_encode(const uint8_t *data, int n, int ecc, uint8_t *out) {
    uint8_t g[QR_MAX_ECC + 1];
    gf_init();
    rs_generator(ecc, g);
    memset(out, 0, (size_t)ecc);
    for (int i = 0; i < n; i++) {   // long division: out = remainder of data * x^ecc / g
        uint8_t f = (uint8_t)(data[i] ^ out[0]);
        memmove(out, out + 1, (size_t)ecc - 1);
        out[ecc - 1] = 0;
        for (int j = 0; j < ecc; j++) out[j] = (uint8_t)(out[j] ^ gmul(g[j + 1], f));
    }
}

// Evaluate the received word (block[0] = coefficient of x^(n-1)) at x.
static uint8_t poly_eval_block(const uint8_t *block, int n, uint8_t x) {
    uint8_t y = 0;
    for (int i = 0; i < n; i++) y = (uint8_t)(gmul(y, x) ^ block[i]);
    return y;
}

int qr_rs_correct(uint8_t *block, int n, int ecc) {
    uint8_t S[QR_MAX_ECC], C[QR_MAX_ECC + 2], B[QR_MAX_ECC + 2], T[QR_MAX_ECC + 2];
    uint8_t omega[QR_MAX_ECC + 1];
    int pos[QR_MAX_ECC];
    int L = 0, m = 1, any = 0, nerr = 0;
    uint8_t b = 1;
    gf_init();
    if (n <= ecc || n > 255 || ecc > QR_MAX_ECC) return -1;
    for (int j = 0; j < ecc; j++) {
        S[j] = poly_eval_block(block, n, gpow(j));
        any |= S[j];
    }
    if (!any) return 0;
    // Berlekamp-Massey: C(x) = error locator, C[0] = 1, lowest power first.
    memset(C, 0, sizeof C);
    memset(B, 0, sizeof B);
    C[0] = B[0] = 1;
    for (int k = 0; k < ecc; k++) {
        uint8_t d = S[k];
        for (int i = 1; i <= L; i++) d = (uint8_t)(d ^ gmul(C[i], S[k - i]));
        if (d == 0) { m++; continue; }
        uint8_t coef = gdiv(d, b);
        if (2 * L <= k) {
            memcpy(T, C, sizeof C);
            for (int i = 0; i + m <= ecc + 1; i++) C[i + m] = (uint8_t)(C[i + m] ^ gmul(coef, B[i]));
            L = k + 1 - L;
            memcpy(B, T, sizeof B);
            b = d;
            m = 1;
        } else {
            for (int i = 0; i + m <= ecc + 1; i++) C[i + m] = (uint8_t)(C[i + m] ^ gmul(coef, B[i]));
            m++;
        }
    }
    if (2 * L > ecc) return -1;
    // Chien search: error at x^e (byte n-1-e) where C(a^-e) = 0.
    for (int e = 0; e < n; e++) {
        uint8_t xinv = gpow(255 - e % 255), y = 0;
        for (int i = L; i >= 0; i--) y = (uint8_t)(gmul(y, xinv) ^ C[i]);
        if (y == 0) {
            if (nerr >= L) return -1;
            pos[nerr++] = e;
        }
    }
    if (nerr != L) return -1;
    // Omega(x) = S(x) C(x) mod x^ecc
    for (int i = 0; i < ecc; i++) {
        uint8_t v = 0;
        for (int j = 0; j <= i && j <= L; j++) v = (uint8_t)(v ^ gmul(C[j], S[i - j]));
        omega[i] = v;
    }
    // Forney (first root a^0): e = X * Omega(X^-1) / C'(X^-1)
    for (int k = 0; k < nerr; k++) {
        uint8_t X = gpow(pos[k]), xinv = gpow(255 - pos[k] % 255), num = 0, den = 0;
        for (int i = ecc - 1; i >= 0; i--) num = (uint8_t)(gmul(num, xinv) ^ omega[i]);
        for (int i = 1; i <= L; i += 2) {   // formal derivative: odd terms only
            uint8_t t = C[i];
            for (int j = 0; j < i - 1; j++) t = gmul(t, xinv);
            den = (uint8_t)(den ^ t);
        }
        if (den == 0) return -1;
        block[n - 1 - pos[k]] ^= gmul(X, gdiv(num, den));
    }
    for (int j = 0; j < ecc; j++)
        if (poly_eval_block(block, n, gpow(j)) != 0) return -1;
    return nerr;
}
