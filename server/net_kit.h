// net_kit.h - header-only fake clients wired straight to a NetRelay, no sockets, no loss.
// Used by tests/test_net_relay.c and by the server's --selftest. Time is a plain ms counter.
#ifndef SKY_NET_KIT_H
#define SKY_NET_KIT_H

#include <stdlib.h>
#include <string.h>
#include "net/net_relay.h"
#include "net/net_link.h"
#include "net/net_buf.h"

#define KIT_CLIENTS 6
#define KIT_QUEUE 512
#define KIT_LOG 256
#define KIT_KEEP 96

typedef struct { uint8_t type; uint16_t len; uint8_t d[KIT_KEEP]; } KitMsg;
typedef struct { uint64_t addr; uint16_t n; uint8_t d[NET_MTU + 8]; } KitDgram;

typedef struct Kit Kit;
typedef struct {
    Kit *kit;
    uint64_t addr;
    NetLink *link;
    char name[NET_NAME_LEN];
    uint32_t cid;
    int active, player, pad, refused, welcomed;
    double wtime;
    uint8_t warp;
    KitMsg log[KIT_LOG];
    int nlog;                         // total received (log keeps the last KIT_LOG)
    int cnt[NM_COUNT + 1];
} KitClient;

struct Kit {
    NetRelay *relay;
    uint32_t now;
    KitClient c[KIT_CLIENTS];
    KitDgram q[KIT_QUEUE];
    int nq;
    uint32_t sentBytes, sentCount, lastSent;
    int dropAll;                      // 1 = relay output goes nowhere
    int logLines;
    char lastLog[160];
};

static inline void kit_send_cb(void *user, uint64_t addr, const void *d, size_t n) {
    Kit *k = (Kit *)user;
    k->sentBytes += (uint32_t)n;
    k->sentCount++;
    k->lastSent = (uint32_t)n;
    if (k->dropAll || n > NET_MTU || k->nq >= KIT_QUEUE) return;
    k->q[k->nq].addr = addr;
    k->q[k->nq].n = (uint16_t)n;
    memcpy(k->q[k->nq].d, d, n);
    k->nq++;
}

static inline void kit_log_cb(void *user, const char *line) {
    Kit *k = (Kit *)user;
    k->logLines++;
    strncpy(k->lastLog, line, sizeof k->lastLog - 1);
}

static inline Kit *kit_new(const char *code, uint32_t seed) {
    Kit *k = (Kit *)calloc(1, sizeof *k);
    int i;
    if (!k) return NULL;
    k->now = 1000;
    k->relay = relay_new(code, seed, kit_send_cb, kit_log_cb, k);
    for (i = 0; i < KIT_CLIENTS; i++) k->c[i].link = netlink_new();
    if (!k->relay || !k->c[0].link || !k->c[KIT_CLIENTS - 1].link) return NULL;
    return k;
}

static inline void kit_free(Kit *k) {
    int i;
    if (!k) return;
    for (i = 0; i < KIT_CLIENTS; i++) netlink_free(k->c[i].link);
    relay_free(k->relay);
    free(k);
}

static inline void kc_deliver(KitClient *c, const uint8_t *d, size_t n, uint32_t now) {
    uint8_t type;
    const uint8_t *p;
    size_t len;
    if (netlink_take(c->link, d, n, now) < 0) return;
    while (netlink_next(c->link, &type, &p, &len)) {
        KitMsg *m = &c->log[c->nlog % KIT_LOG];
        NetR rd;
        m->type = type;
        m->len = (uint16_t)len;
        memcpy(m->d, p, len < KIT_KEEP ? len : KIT_KEEP);
        c->nlog++;
        if (type <= NM_COUNT) c->cnt[type]++;
        nr_init(&rd, p, len);
        if (type == NM_WELCOME) {
            uint32_t tok = nr_u32(&rd);
            c->player = nr_u8(&rd);
            c->pad = nr_u8(&rd);
            c->wtime = nr_f64(&rd);
            if (!rd.err) { netlink_set_token(c->link, tok); c->welcomed = 1; }
        } else if (type == NM_REFUSE) {
            c->refused = nr_u8(&rd);
        } else if (type == NM_CLOCK) {
            nr_u32(&rd);
            c->wtime = nr_f64(&rd);
            c->warp = nr_u8(&rd);
        }
    }
}

static inline void kit_out_cb(void *user, const void *d, size_t n) {
    KitClient *c = (KitClient *)user;
    relay_take(c->kit->relay, c->addr, d, n, c->kit->now);
}

// Add a client (not yet joined). Returns it.
static inline KitClient *kit_client(Kit *k, uint64_t addr, const char *name, uint32_t cid) {
    int i;
    for (i = 0; i < KIT_CLIENTS; i++) {
        KitClient *c = &k->c[i];
        if (c->active) continue;
        c->kit = k;
        c->addr = addr;
        c->cid = cid;
        c->active = 1;
        c->player = c->pad = c->refused = c->welcomed = c->nlog = 0;
        memset(c->cnt, 0, sizeof c->cnt);
        strncpy(c->name, name, NET_NAME_LEN - 1);
        c->name[NET_NAME_LEN - 1] = 0;
        netlink_reset(c->link, 0, k->now);
        return c;
    }
    return NULL;
}

static inline void kc_hello_with(KitClient *c, uint16_t ver, const char *code, uint8_t wantPad) {
    uint8_t b[64];
    NetW w;
    nw_init(&w, b, sizeof b);
    nw_u16(&w, ver);
    nw_str(&w, c->name, NET_NAME_LEN - 1);
    nw_str(&w, code, NET_CODE_LEN - 1);
    nw_u32(&w, c->cid);
    nw_u8(&w, wantPad);
    netlink_put(c->link, NM_HELLO, b, w.n, 1);
}
static inline void kc_hello(KitClient *c, const char *code) { kc_hello_with(c, NET_PROTO_VER, code, 0); }

static inline int kc_send(KitClient *c, uint8_t type, const void *d, size_t n, int reliable) {
    return netlink_put(c->link, type, d, n, reliable);
}

// Run the world for ms milliseconds in 10 ms steps: clients send, relay steps, replies delivered.
static inline void kit_run(Kit *k, uint32_t ms) {
    uint32_t t;
    for (t = 0; t < ms; t += 10) {
        int i, j;
        k->now += 10;
        for (i = 0; i < KIT_CLIENTS; i++)
            if (k->c[i].active) netlink_flush(k->c[i].link, k->now, 8, kit_out_cb, &k->c[i]);
        relay_step(k->relay, k->now);
        for (j = 0; j < k->nq; j++)
            for (i = 0; i < KIT_CLIENTS; i++)
                if (k->c[i].active && k->c[i].addr == k->q[j].addr) kc_deliver(&k->c[i], k->q[j].d, k->q[j].n, k->now);
        k->nq = 0;
    }
}

// Last message of a type in a client's log, or NULL.
static inline const KitMsg *kc_last(const KitClient *c, uint8_t type) {
    int i, n = c->nlog < KIT_LOG ? c->nlog : KIT_LOG;
    for (i = 1; i <= n; i++) {
        const KitMsg *m = &c->log[(c->nlog - i) % KIT_LOG];
        if (m->type == type) return m;
    }
    return NULL;
}

static inline uint32_t kit_u32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

// A minimal craft payload: u32 uid, u32 version, then filler (the relay stores it opaque).
static inline size_t kit_craft(uint8_t *b, uint32_t uid, uint32_t ver, size_t total) {
    size_t i;
    for (i = 0; i < total; i++) b[i] = (uint8_t)(uid * 7 + i);
    b[0] = (uint8_t)uid; b[1] = (uint8_t)(uid >> 8); b[2] = (uint8_t)(uid >> 16); b[3] = (uint8_t)(uid >> 24);
    b[4] = (uint8_t)ver; b[5] = (uint8_t)(ver >> 8); b[6] = (uint8_t)(ver >> 16); b[7] = (uint8_t)(ver >> 24);
    return total;
}

static inline void kc_warp(KitClient *c, uint8_t want, uint8_t can, double stop, uint8_t scene) {
    uint8_t b[16];
    NetW w;
    nw_init(&w, b, sizeof b);
    nw_u8(&w, want); nw_u8(&w, can); nw_f64(&w, stop); nw_u8(&w, scene);
    netlink_put(c->link, NM_WARP, b, w.n, 1);
}

#endif
