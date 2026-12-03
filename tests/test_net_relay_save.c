// test_net_relay_save.c - relay: save, load, damaged saves, checksummed fuzz.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include "net/net_relay_int.h"
#include "../server/net_kit.h"
#include "test_net_relay_util.h"

static void fill_world(Kit *k, KitClient **pa, KitClient **pb) {
    uint8_t buf[64];
    NetW w;
    int i;
    KitClient *a = rt_join(k, 100, "Ann", 11), *b = rt_join(k, 200, "Bob", 22);
    rt_send_craft(a, 1000001, 4, 700);
    rt_send_craft(a, 1000002, 1, 20);
    rt_send_craft(b, 2000001, 2, 3000);
    kc_warp(a, 3, 255, 1e300, NET_SCENE_FLY);
    for (i = 0; i < 3; i++) {
        nw_init(&w, buf, sizeof buf);
        nw_u8(&w, (uint8_t)i); nw_f64(&w, 1.5 * i); nw_str(&w, "flag", 23);
        kc_send(b, NM_FLAG, buf, w.n, 1);
    }
    kit_run(k, 1500);
    *pa = a; *pb = b;
}

TEST(relay_save_roundtrip) {
    Kit *k = kit_new("", 3), *k2 = kit_new("", 8);
    KitClient *a, *b, *a2;
    size_t need, n;
    static uint8_t buf[200000], buf2[200000];
    double t;
    fill_world(k, &a, &b);
    need = relay_save(k->relay, NULL, 0);
    CHECK(need > 0 && need < sizeof buf);
    n = relay_save(k->relay, buf, sizeof buf);
    CHECK(n > 0 && n <= need);
    CHECK(relay_save(k->relay, buf2, n - 1) == 0);        // too small: fail, not overflow
    t = relay_time(k->relay);
    CHECK(relay_load(k->relay, buf, n) == -1);            // players connected: refused
    CHECK(relay_load(k2->relay, buf, n) == 0);
    CHECK(relay_players(k2->relay) == 0 && relay_crafts(k2->relay) == 3);
    CHECK(relay_time(k2->relay) == t);
    {
        size_t n2 = relay_save(k2->relay, buf2, sizeof buf2);
        CHECK(n2 == n && memcmp(buf, buf2, n) == 0);      // load then save gives the same bytes
    }
    a2 = rt_join(k2, 500, "Ann", 11);                        // her seat and her crafts are there
    CHECK(a2->player == 1);
    CHECK(a2->cnt[NM_CRAFT] == 3 && a2->cnt[NM_FLAG] == 3);
    CHECK(kc_last(a2, NM_CRAFT) != NULL);
    kit_run(k2, 2000);
    CHECK(relay_time(k2->relay) > t + 1.5);
    kit_free(k);
    kit_free(k2);
}

TEST(relay_load_refuses_every_damage) {
    Kit *k = kit_new("", 3), *k2 = kit_new("", 8);
    KitClient *a, *b;
    static uint8_t buf[200000], mod[200000], keep[200000], now2[200000];
    size_t n, i, keepN;
    int bad = 0;
    fill_world(k, &a, &b);
    n = relay_save(k->relay, buf, sizeof buf);
    (void)a; (void)b;
    CHECK(relay_load(k2->relay, buf, n) == 0);
    keepN = relay_save(k2->relay, keep, sizeof keep);
    for (i = 0; i < n; i++) {                              // every byte flipped: the checksum catches it
        memcpy(mod, buf, n);
        mod[i] ^= 0xFF;
        if (relay_load(k2->relay, mod, n) != -1) bad++;
        mod[i] = (uint8_t)(buf[i] ^ 0x01);
        if (relay_load(k2->relay, mod, n) != -1) bad++;
    }
    CHECK(bad == 0);
    for (i = 0; i < n; i++) if (relay_load(k2->relay, buf, i) != -1) bad++;       // every truncation
    CHECK(bad == 0);
    memcpy(mod, buf, n); mod[n] = 0;
    CHECK(relay_load(k2->relay, mod, n + 1) == -1);
    CHECK(relay_load(k2->relay, NULL, 0) == -1);
    {
        size_t m = relay_save(k2->relay, now2, sizeof now2);       // refusals left it untouched
        CHECK(m == keepN && memcmp(now2, keep, m) == 0);
    }
    kit_free(k);
    kit_free(k2);
}

static void fix_crc(uint8_t *b, size_t n) {
    uint32_t c = relay_crc32(b, n - 4);
    b[n - 4] = (uint8_t)c; b[n - 3] = (uint8_t)(c >> 8); b[n - 2] = (uint8_t)(c >> 16); b[n - 1] = (uint8_t)(c >> 24);
}

static void put_u16(uint8_t *b, size_t at, unsigned v) { b[at] = (uint8_t)v; b[at + 1] = (uint8_t)(v >> 8); }

// hand-built save: no players, one craft of the given length (uid 7), no flags, sealed
static size_t tiny_save(uint8_t *b, unsigned owner, unsigned first, unsigned len) {
    size_t n = 0, i;
    memcpy(b, "SKYR", 4); n = 4;
    b[n++] = 1; b[n++] = 0; b[n++] = 0; b[n++] = 0;
    for (i = 0; i < 8; i++) b[n++] = 0;                    // time 0.0
    b[n++] = 0;                                            // no players
    b[n++] = 1;                                            // one craft
    b[n++] = (uint8_t)owner; b[n++] = (uint8_t)first;
    put_u16(b, n, len); n += 2;
    memset(b + n, 0, len); b[n] = 7; n += len;
    b[n++] = 0;                                            // no flags
    n += 4;
    fix_crc(b, n);
    return n;
}

TEST(relay_load_refuses_sealed_damage) {
    Kit *k = kit_new("", 3), *k2 = kit_new("", 8);
    KitClient *a, *b;
    static uint8_t buf[200000], mod[200000];
    size_t n, c0, c1, l0;
    fill_world(k, &a, &b);
    (void)a; (void)b;
    n = relay_save(k->relay, buf, sizeof buf);
    c0 = 17 + 2 * (1 + NET_NAME_LEN + 4 + 2) + 1;         // first craft record: owner, first, u16 len, bytes
    l0 = (size_t)buf[c0 + 2] | (size_t)buf[c0 + 3] << 8;
    c1 = c0 + 4 + l0;
    CHECK(relay_load(k2->relay, buf, n) == 0);
    memcpy(mod, buf, n - 4); mod[n - 4] = 0; n += 1; fix_crc(mod, n);      // one byte too many inside the seal
    CHECK(relay_load(k2->relay, mod, n) == -1);
    n -= 1;
    memcpy(mod, buf, n); mod[c0] = 0; fix_crc(mod, n);                       // owner 0
    CHECK(relay_load(k2->relay, mod, n) == -1);
    memcpy(mod, buf, n); mod[c0] = 5; fix_crc(mod, n);                       // owner 5
    CHECK(relay_load(k2->relay, mod, n) == -1);
    memcpy(mod, buf, n); mod[c0 + 1] = 5; fix_crc(mod, n);                   // first 5
    CHECK(relay_load(k2->relay, mod, n) == -1);
    memcpy(mod, buf, n); memcpy(mod + c1 + 4, buf + c0 + 4, 4); fix_crc(mod, n);   // two crafts, one uid
    CHECK(relay_load(k2->relay, mod, n) == -1);
    memcpy(mod, buf, n); fix_crc(mod, n);
    CHECK(relay_load(k2->relay, mod, n) == 0);                               // untouched copy still loads
    n = tiny_save(mod, 1, 0, 8);
    CHECK(relay_load(k2->relay, mod, n) == 0);                               // the builder makes a good save
    n = tiny_save(mod, 1, 0, 7);
    CHECK(relay_load(k2->relay, mod, n) == -1);                              // craft shorter than 8
    n = tiny_save(mod, 1, 0, 4);
    CHECK(relay_load(k2->relay, mod, n) == -1);
    n = tiny_save(mod, 1, 0, NET_MSG_MAX + 1);
    CHECK(relay_load(k2->relay, mod, n) == -1);                              // longer than a message
    n = tiny_save(mod, 1, 0, NET_MSG_MAX);
    CHECK(relay_load(k2->relay, mod, n) == 0);
    kit_free(k);
    kit_free(k2);
}

TEST(relay_load_fuzz_with_valid_checksum) {
    Kit *k = kit_new("", 3), *k2 = kit_new("", 8);
    KitClient *a, *b;
    static uint8_t buf[200000], mod[200000], before[200000], after[200000], again[200000];
    size_t n, nb;
    int it, accepted = 0, refused = 0, broken = 0;
    fill_world(k, &a, &b);
    n = relay_save(k->relay, buf, sizeof buf);
    CHECK(relay_load(k2->relay, buf, n) == 0);
    for (it = 0; it < 8000; it++) {
        int m = 1 + (int)(rt_rnd() % 4), j;
        size_t len = n;
        memcpy(mod, buf, n);
        for (j = 0; j < m; j++) {
            size_t pos = rt_rnd() % (n - 4);
            switch (rt_rnd() % 4) {
            case 0: mod[pos] ^= (uint8_t)(1u << (rt_rnd() % 8)); break;
            case 1: mod[pos] = (uint8_t)rt_rnd(); break;
            case 2: mod[pos] = 0xFF; break;
            default: mod[pos] = 0; break;
            }
        }
        if (rt_rnd() % 8 == 0) len = n - 4 - (rt_rnd() % 40);       // cut and re-seal
        if (len < 8) len = 8;
        if (len != n) { /* shorter: put a crc at the new end */ }
        fix_crc(mod, len);
        nb = relay_save(k2->relay, before, sizeof before);
        if (relay_load(k2->relay, mod, len) == 0) {
            size_t na;
            accepted++;
            na = relay_save(k2->relay, after, sizeof after);
            if (na == 0 || relay_crafts(k2->relay) > RL_CRAFTS || relay_players(k2->relay) != 0) broken++;
            else {                                               // what it accepted must save and load again
                Kit *k3 = kit_new("", 1);
                if (relay_load(k3->relay, after, na) != 0) broken++;
                else if (relay_save(k3->relay, again, sizeof again) != na || memcmp(again, after, na) != 0) broken++;
                kit_free(k3);
            }
            relay_load(k2->relay, buf, n);                        // back to the good state (players 0)
            (void)nb;
        } else {
            size_t na;
            refused++;
            na = relay_save(k2->relay, after, sizeof after);
            if (na != nb || memcmp(before, after, na) != 0) broken++;   // a refused load changed nothing
        }
    }
    printf("relay load fuzz: %d accepted, %d refused, %d broken\n", accepted, refused, broken);
    CHECK(broken == 0);
    CHECK(refused > 1000);
    kit_free(k);
    kit_free(k2);
}
