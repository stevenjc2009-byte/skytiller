// net_buf.c - bounded little-endian byte writer / reader (net_buf.h). Host-compilable.
#include <math.h>
#include <string.h>
#include "net/net_buf.h"

void nw_init(NetW *w, void *buf, size_t cap) {
    w->p = (uint8_t *)buf;
    w->cap = buf ? cap : 0;
    w->n = 0;
    w->err = 0;
}

// k writable bytes at the end, or NULL (and err set) when they do not fit.
static uint8_t *wtake(NetW *w, size_t k) {
    uint8_t *q;
    if (w->err) return NULL;
    if (k > w->cap - w->n) { w->err = 1; return NULL; }
    q = w->p + w->n;
    w->n += k;
    return q;
}

void nw_u8(NetW *w, uint8_t v) {
    uint8_t *q = wtake(w, 1);
    if (q) q[0] = v;
}
void nw_u16(NetW *w, uint16_t v) {
    uint8_t *q = wtake(w, 2);
    if (!q) return;
    q[0] = (uint8_t)v; q[1] = (uint8_t)(v >> 8);
}
void nw_u32(NetW *w, uint32_t v) {
    uint8_t *q = wtake(w, 4);
    if (!q) return;
    for (int i = 0; i < 4; i++) q[i] = (uint8_t)(v >> (8 * i));
}
void nw_u64(NetW *w, uint64_t v) {
    uint8_t *q = wtake(w, 8);
    if (!q) return;
    for (int i = 0; i < 8; i++) q[i] = (uint8_t)(v >> (8 * i));
}
void nw_f32(NetW *w, float v) {
    uint32_t u;
    memcpy(&u, &v, 4);
    nw_u32(w, u);
}
void nw_f64(NetW *w, double v) {
    uint64_t u;
    memcpy(&u, &v, 8);
    nw_u64(w, u);
}
void nw_bytes(NetW *w, const void *src, size_t n) {
    uint8_t *q = wtake(w, n);
    if (q && n) memcpy(q, src, n);
}
void nw_str(NetW *w, const char *s, size_t max) {
    size_t len = 0;
    if (max > 255) max = 255;
    while (s && len < max && s[len]) len++;
    nw_u8(w, (uint8_t)len);
    nw_bytes(w, s, len);
}

void nr_init(NetR *r, const void *buf, size_t n) {
    r->p = (const uint8_t *)buf;
    r->cap = buf ? n : 0;
    r->n = 0;
    r->err = 0;
}

static const uint8_t *rtake(NetR *r, size_t k) {
    const uint8_t *q;
    if (r->err) return NULL;
    if (k > r->cap - r->n) { r->err = 1; return NULL; }
    q = r->p + r->n;
    r->n += k;
    return q;
}

uint8_t nr_u8(NetR *r) {
    const uint8_t *q = rtake(r, 1);
    return q ? q[0] : 0;
}
uint16_t nr_u16(NetR *r) {
    const uint8_t *q = rtake(r, 2);
    return q ? (uint16_t)(q[0] | (q[1] << 8)) : 0;
}
uint32_t nr_u32(NetR *r) {
    const uint8_t *q = rtake(r, 4);
    uint32_t v = 0;
    if (q) for (int i = 0; i < 4; i++) v |= (uint32_t)q[i] << (8 * i);
    return v;
}
uint64_t nr_u64(NetR *r) {
    const uint8_t *q = rtake(r, 8);
    uint64_t v = 0;
    if (q) for (int i = 0; i < 8; i++) v |= (uint64_t)q[i] << (8 * i);
    return v;
}
float nr_f32(NetR *r) {
    uint32_t u = nr_u32(r);
    float v;
    memcpy(&v, &u, 4);
    if (r->err) return 0.0f;
    if (!isfinite(v)) { r->err = 1; return 0.0f; }
    return v;
}
double nr_f64(NetR *r) {
    uint64_t u = nr_u64(r);
    double v;
    memcpy(&v, &u, 8);
    if (r->err) return 0.0;
    if (!isfinite(v)) { r->err = 1; return 0.0; }
    return v;
}
void nr_bytes(NetR *r, void *dst, size_t n) {
    const uint8_t *q = rtake(r, n);
    if (q && n) memcpy(dst, q, n);
    else if (n) memset(dst, 0, n);
}
void nr_str(NetR *r, char *dst, size_t size) {
    size_t len = nr_u8(r), o = 0;
    const uint8_t *q = rtake(r, len);
    if (size == 0) return;
    if (q)
        for (size_t i = 0; i < len && o + 1 < size; i++)
            if (q[i] >= 32 && q[i] < 127) dst[o++] = (char)q[i];
    dst[o] = 0;
}
size_t nr_left(const NetR *r) { return r->cap - r->n; }
