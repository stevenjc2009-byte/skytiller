// net_buf.h - bounded byte writer / reader for network messages (little endian, fixed width).
// The first overrun sets err and every later call does nothing (reads return 0), so callers check
// err once at the end. Host-compilable.
#ifndef SKY_NET_BUF_H
#define SKY_NET_BUF_H

#include <stddef.h>
#include <stdint.h>

typedef struct { uint8_t *p; size_t cap, n; int err; } NetW;
typedef struct { const uint8_t *p; size_t cap, n; int err; } NetR;

void nw_init(NetW *w, void *buf, size_t cap);
void nw_u8(NetW *w, uint8_t v);
void nw_u16(NetW *w, uint16_t v);
void nw_u32(NetW *w, uint32_t v);
void nw_u64(NetW *w, uint64_t v);
void nw_f32(NetW *w, float v);
void nw_f64(NetW *w, double v);
void nw_bytes(NetW *w, const void *src, size_t n);
void nw_str(NetW *w, const char *s, size_t max);   // length byte + at most max bytes (max <= 255)

void nr_init(NetR *r, const void *buf, size_t n);
uint8_t nr_u8(NetR *r);
uint16_t nr_u16(NetR *r);
uint32_t nr_u32(NetR *r);
uint64_t nr_u64(NetR *r);
float nr_f32(NetR *r);      // NaN / infinity set err and return 0
double nr_f64(NetR *r);     // same
void nr_bytes(NetR *r, void *dst, size_t n);
void nr_str(NetR *r, char *dst, size_t size);      // always ends with 0; only printable ASCII kept
size_t nr_left(const NetR *r);

#endif
