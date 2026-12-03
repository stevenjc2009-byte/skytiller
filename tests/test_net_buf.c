// test_net_buf.c - net_buf.h: bounded little-endian writer / reader, sticky error flag.
#include <math.h>
#include <string.h>
#include "t.h"
#include "net/net_buf.h"

TEST(net_buf_roundtrip_and_layout) {
    uint8_t b[64];
    NetW w;
    NetR r;
    char s[8];
    nw_init(&w, b, sizeof b);
    nw_u8(&w, 0xAB); nw_u16(&w, 0x1234); nw_u32(&w, 0xA1B2C3D4u); nw_u64(&w, 0x0102030405060708ull);
    nw_f32(&w, -1.5f); nw_f64(&w, 3.25e100); nw_str(&w, "HELLO", 255);
    CHECK(!w.err && w.n == 1 + 2 + 4 + 8 + 4 + 8 + 6);
    CHECK(b[1] == 0x34 && b[2] == 0x12);                       // little endian
    CHECK(b[3] == 0xD4 && b[6] == 0xA1 && b[7] == 0x08 && b[14] == 0x01);
    nr_init(&r, b, w.n);
    CHECK(nr_u8(&r) == 0xAB && nr_u16(&r) == 0x1234 && nr_u32(&r) == 0xA1B2C3D4u);
    CHECK(nr_u64(&r) == 0x0102030405060708ull);
    CHECK(nr_f32(&r) == -1.5f && nr_f64(&r) == 3.25e100);
    nr_str(&r, s, sizeof s);
    CHECK(strcmp(s, "HELLO") == 0 && !r.err && nr_left(&r) == 0);
    nr_u8(&r);                                                  // one past the end
    CHECK(r.err);
}

TEST(net_buf_writer_overflow_is_sticky_and_writes_nothing_past_cap) {
    uint8_t b[8];
    NetW w;
    memset(b, 0x77, sizeof b);
    nw_init(&w, b, 6);
    nw_u32(&w, 1);
    CHECK(!w.err && w.n == 4);
    nw_u32(&w, 2);                    // does not fit: nothing written, err set
    CHECK(w.err && w.n == 4 && b[4] == 0x77 && b[5] == 0x77);
    nw_u8(&w, 9);                     // sticky: even a byte that would fit is refused
    CHECK(w.err && w.n == 4 && b[4] == 0x77);
    nw_init(&w, NULL, 100);           // no buffer = no room
    nw_u8(&w, 1);
    CHECK(w.err);
    nw_init(&w, b, 3);
    nw_str(&w, "ABCDEF", 255);        // length byte + 6 does not fit
    CHECK(w.err && b[7] == 0x77);
}

TEST(net_buf_reader_refuses_nan_inf_and_short) {
    uint8_t b[16];
    NetW w;
    NetR r;
    float fv[3] = { NAN, INFINITY, -INFINITY };
    double dv[3] = { NAN, INFINITY, -INFINITY };
    for (int i = 0; i < 3; i++) {
        nw_init(&w, b, sizeof b);
        nw_f32(&w, fv[i]);
        nr_init(&r, b, w.n);
        CHECK(nr_f32(&r) == 0.0f && r.err);
        nw_init(&w, b, sizeof b);
        nw_f64(&w, dv[i]);
        nr_init(&r, b, w.n);
        CHECK(nr_f64(&r) == 0.0 && r.err);
    }
    nw_init(&w, b, sizeof b);
    nw_u32(&w, 7);
    nr_init(&r, b, 3);                // short input: every read refused, value 0
    CHECK(nr_u32(&r) == 0 && r.err && r.n == 0);
    CHECK(nr_u8(&r) == 0);            // sticky, even though a byte is there
}

TEST(net_buf_str_keeps_printable_ascii_and_ends_with_zero) {
    uint8_t b[32];
    NetW w;
    NetR r;
    char d[6];
    nw_init(&w, b, sizeof b);
    nw_u8(&w, 9);
    nw_bytes(&w, "A\x01" "B\xFF" "C\n" "def", 9);
    nr_init(&r, b, w.n);
    memset(d, 'x', sizeof d);
    nr_str(&r, d, sizeof d);          // junk dropped, cut to size 5 + 0
    CHECK(!r.err && strcmp(d, "ABCde") == 0);
    CHECK(nr_left(&r) == 0);          // the whole string was consumed anyway
    nw_init(&w, b, sizeof b);
    nw_str(&w, "TWELVECHARS!", 5);    // writer cuts at max
    CHECK(b[0] == 5 && w.n == 6);
    nw_init(&w, b, sizeof b);
    nw_u8(&w, 20);                    // string longer than what follows
    nr_init(&r, b, 5);
    nr_str(&r, d, sizeof d);
    CHECK(r.err && d[0] == 0);
}
