// net_relay_save.c - world.sav: versioned, checksummed, loaded all-or-nothing.
//
// Layout: "SKYR" u8 version u8 0 u16 0 | f64 time | u8 nslot, per slot: u8 id, name[NET_NAME_LEN],
// u32 clientId, u8 pad, u8 scene | u8 ncraft, per craft: u8 owner, u8 first, u16 len, bytes |
// u8 nflag, per flag: u8 body, f64 ang, label[RL_LABEL] | u32 crc32 of everything before it.
// Nobody is "connected" in a saved file; load restores seats and crafts only.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "net/net_relay_int.h"

#define SAVE_VER 1

uint32_t relay_crc32(const void *p, size_t n) {
    static uint32_t tab[256];
    static int ready;
    const uint8_t *b = (const uint8_t *)p;
    uint32_t c = 0xFFFFFFFFu;
    size_t i;
    if (!ready) {                                   // 1 KB table, built once (the save is checked 60000 times in the fuzz test)
        uint32_t v;
        int k;
        for (v = 0; v < 256; v++) {
            uint32_t x = v;
            for (k = 0; k < 8; k++) x = (x >> 1) ^ (0xEDB88320u & (0u - (x & 1u)));
            tab[v] = x;
        }
        ready = 1;
    }
    for (i = 0; i < n; i++) c = tab[(c ^ b[i]) & 0xFFu] ^ (c >> 8);
    return ~c;
}

static int has_nul(const char *s, size_t n) { return memchr(s, 0, n) != NULL; }

size_t relay_save(const NetRelay *r, void *buf, size_t cap) {
    size_t need = 0;
    NetW w;
    uint8_t *tmp;
    int i, n;
    for (i = 0; i < RL_CRAFTS; i++) if (r->craft[i].data) need += 4 + r->craft[i].len;
    need += 8 + 8 + 1 + (size_t)NET_PLAYERS * (1 + NET_NAME_LEN + 4 + 2) + 1 + 1 + (size_t)RL_FLAGS * (1 + 8 + RL_LABEL) + 4 + 16;
    if (!buf) return need;
    if (cap < need) return 0;
    tmp = (uint8_t *)buf;
    nw_init(&w, tmp, cap);
    nw_u8(&w, 'S'); nw_u8(&w, 'K'); nw_u8(&w, 'Y'); nw_u8(&w, 'R');
    nw_u8(&w, SAVE_VER); nw_u8(&w, 0); nw_u16(&w, 0);
    nw_f64(&w, r->time);
    for (n = 0, i = 1; i <= NET_PLAYERS; i++) n += r->slot[i].used;
    nw_u8(&w, (uint8_t)n);
    for (i = 1; i <= NET_PLAYERS; i++) {
        const RlSlot *s = &r->slot[i];
        if (!s->used) continue;
        nw_u8(&w, (uint8_t)i);
        nw_bytes(&w, s->name, NET_NAME_LEN);
        nw_u32(&w, s->clientId);
        nw_u8(&w, s->pad);
        nw_u8(&w, NET_SCENE_LOBBY);                  // nobody is anywhere in a saved world
    }
    nw_u8(&w, (uint8_t)relay_crafts(r));
    for (i = 0; i < RL_CRAFTS; i++) {
        const RlCraft *c = &r->craft[i];
        if (!c->data) continue;
        nw_u8(&w, c->owner);
        nw_u8(&w, c->first);
        nw_u16(&w, c->len);
        nw_bytes(&w, c->data, c->len);
    }
    for (n = 0, i = 0; i < RL_FLAGS; i++) n += r->flag[i].used;
    nw_u8(&w, (uint8_t)n);
    for (i = 0; i < RL_FLAGS; i++) {
        const RlFlag *f = &r->flag[i];
        if (!f->used) continue;
        nw_u8(&w, f->body);
        nw_f64(&w, f->ang);
        nw_bytes(&w, f->label, RL_LABEL);
    }
    if (w.err) return 0;
    nw_u32(&w, relay_crc32(tmp, w.n));
    return w.err ? 0 : w.n;
}

int relay_load(NetRelay *r, const void *buf, size_t n) {
    NetR rd;
    const uint8_t *b = (const uint8_t *)buf;
    uint8_t magic[4];
    double t;
    int ns, nc, nf, i;
    struct { uint8_t id, pad, scene; uint32_t cid; char name[NET_NAME_LEN]; } sl[NET_PLAYERS];
    RlCraft cr[RL_CRAFTS];
    RlFlag fl[RL_FLAGS];
    uint32_t crc;
    int ok = 0;
    if (!r || !b || n < 20 || relay_players(r) != 0) return -1;
    crc = (uint32_t)b[n - 4] | (uint32_t)b[n - 3] << 8 | (uint32_t)b[n - 2] << 16 | (uint32_t)b[n - 1] << 24;
    if (relay_crc32(b, n - 4) != crc) return -1;
    memset(cr, 0, sizeof cr);
    memset(fl, 0, sizeof fl);
    nr_init(&rd, b, n - 4);
    nr_bytes(&rd, magic, 4);
    if (rd.err || memcmp(magic, "SKYR", 4) != 0) return -1;
    if (nr_u8(&rd) != SAVE_VER || nr_u8(&rd) != 0 || nr_u16(&rd) != 0) return -1;
    t = nr_f64(&rd);
    if (rd.err || !(t >= 0) || t > 1e12) return -1;
    ns = nr_u8(&rd);
    if (rd.err || ns > NET_PLAYERS) return -1;
    for (i = 0; i < ns; i++) {
        sl[i].id = nr_u8(&rd);
        nr_bytes(&rd, sl[i].name, NET_NAME_LEN);
        sl[i].cid = nr_u32(&rd);
        sl[i].pad = nr_u8(&rd);
        sl[i].scene = nr_u8(&rd);
        if (rd.err || sl[i].id < 1 || sl[i].id > NET_PLAYERS || !has_nul(sl[i].name, NET_NAME_LEN) || sl[i].pad >= NET_PLAYERS) return -1;
        if (sl[i].scene > NET_SCENE_FLY || !sl[i].name[0]) return -1;
        if (i && sl[i].id == sl[i - 1].id) return -1;
    }
    nc = nr_u8(&rd);
    if (rd.err || nc > RL_CRAFTS) return -1;
    for (i = 0; i < nc; i++) {
        uint16_t len;
        uint32_t uid;
        int j;
        cr[i].owner = nr_u8(&rd);
        cr[i].first = nr_u8(&rd);
        len = nr_u16(&rd);
        if (rd.err || len < 8 || len > NET_MSG_MAX || nr_left(&rd) < len) goto done;
        cr[i].data = (uint8_t *)malloc(len);
        if (!cr[i].data) goto done;
        nr_bytes(&rd, cr[i].data, len);
        cr[i].len = len;
        uid = (uint32_t)cr[i].data[0] | (uint32_t)cr[i].data[1] << 8 | (uint32_t)cr[i].data[2] << 16 | (uint32_t)cr[i].data[3] << 24;
        cr[i].uid = uid;
        if (cr[i].owner < 1 || cr[i].owner > NET_PLAYERS || cr[i].first > NET_PLAYERS) goto done;
        for (j = 0; j < i; j++) if (cr[j].uid == uid) goto done;
    }
    nf = nr_u8(&rd);
    if (rd.err || nf > RL_FLAGS) goto done;
    for (i = 0; i < nf; i++) {
        fl[i].used = 1;
        fl[i].body = nr_u8(&rd);
        fl[i].ang = nr_f64(&rd);
        nr_bytes(&rd, fl[i].label, RL_LABEL);
        if (rd.err || !has_nul(fl[i].label, RL_LABEL)) goto done;
    }
    if (rd.err || nr_left(&rd) != 0) goto done;
    ok = 1;
done:
    if (!ok) {
        for (i = 0; i < RL_CRAFTS; i++) free(cr[i].data);
        return -1;
    }
    for (i = 0; i < RL_CRAFTS; i++) { free(r->craft[i].data); r->craft[i] = cr[i]; }
    memcpy(r->flag, fl, sizeof fl);
    r->nflag = nf;
    for (i = 1; i <= NET_PLAYERS; i++) {
        RlSlot *s = &r->slot[i];
        s->used = 0; s->connected = 0; s->established = 0;
        s->name[0] = 0; s->clientId = 0; s->pad = 0; s->scene = 0;
    }
    for (i = 0; i < ns; i++) {
        RlSlot *s = &r->slot[sl[i].id];
        s->used = 1;
        memcpy(s->name, sl[i].name, NET_NAME_LEN);
        s->clientId = sl[i].cid;
        s->pad = sl[i].pad;
        s->scene = NET_SCENE_LOBBY;
    }
    r->time = t;
    r->dirty = 0;
    return 0;
}
