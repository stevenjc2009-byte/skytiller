// ngcfg_srv.c - the list of saved servers (ngcfg.h).
#include <string.h>
#include "net/ngcfg_int.h"

static int same(const NgServer *s, const char *addr, const char *code) {
    return strcmp(s->addr, addr) == 0 && strcmp(s->code, code) == 0;
}

static int find(const NgCfg *c, const char *addr, const char *code) {
    int i;
    for (i = 0; i < c->nsrv; i++)
        if (same(&c->srv[i], addr, code)) return i;
    return -1;
}

static void put(NgServer *s, const char *addr, const char *code) {
    memset(s, 0, sizeof *s);
    memcpy(s->addr, addr, strlen(addr) + 1);
    memcpy(s->code, code, strlen(code) + 1);
}

int ngcfg_srv_fixed(const NgCfg *c, int i) { return c->baked && i == 0; }

int ngcfg_srv_pick(NgCfg *c, int i) {
    if (i < 0 || i >= c->nsrv) return -1;
    c->pick = i;
    memcpy(c->addr, c->srv[i].addr, sizeof c->addr);
    memcpy(c->code, c->srv[i].code, sizeof c->code);
    return 0;
}

static void none(NgCfg *c) {
    c->pick = -1;
    c->addr[0] = c->code[0] = 0;
}

int ngcfg_srv_add(NgCfg *c) {
    if (c->nsrv - c->baked >= NGCFG_OWN_MAX) return -1;
    memset(&c->srv[c->nsrv], 0, sizeof c->srv[0]);
    ngcfg_srv_pick(c, c->nsrv++);
    return c->pick;
}

int ngcfg_srv_del(NgCfg *c, int i) {
    if (i < 0 || i >= c->nsrv || ngcfg_srv_fixed(c, i)) return -1;
    memmove(&c->srv[i], &c->srv[i + 1], (size_t)(c->nsrv - 1 - i) * sizeof c->srv[0]);
    c->nsrv--;
    if (c->pick > i) c->pick--;
    else if (c->pick == i && ngcfg_srv_pick(c, i < c->nsrv ? i : c->nsrv - 1) < 0) none(c);
    return 0;
}

int ngcfg_srv_edit(NgCfg *c, const char *addr, const char *code) {
    NgServer s;
    if (strlen(addr) >= sizeof s.addr || strlen(code) >= sizeof s.code) return -1;
    put(&s, addr, code);                             // a copy first: addr may be the c->addr that add clears
    if (c->pick >= 0 && same(&c->srv[c->pick], s.addr, s.code)) return 0;
    if ((c->pick < 0 || ngcfg_srv_fixed(c, c->pick)) && ngcfg_srv_add(c) < 0) return -1;
    c->srv[c->pick] = s;
    return ngcfg_srv_pick(c, c->pick);
}

void ngcfg_srv_tidy(NgCfg *c) {
    int i;
    for (i = c->nsrv - 1; i >= 0; i--)
        if (!c->srv[i].addr[0]) ngcfg_srv_del(c, i);
}

// ---- the file ----
void ngcfg_srv_line(NgCfg *c, const char *v) {
    char addr[NGCFG_ADDR_LEN], code[NET_CODE_LEN], t[NGCFG_ADDR_LEN];
    const char *bar = strchr(v, '|');
    size_t al, cl;
    if (!bar || c->nsrv >= NGCFG_OWN_MAX) return;
    al = (size_t)(bar - v);
    cl = strlen(bar + 1);
    if (al >= sizeof addr || cl >= sizeof code) return;
    memcpy(addr, v, al);
    addr[al] = 0;
    memcpy(code, bar + 1, cl + 1);
    memcpy(t, addr, al + 1);
    if (ngcfg_clean_addr(t, sizeof t) != (int)al || !ngcfg_addr_ok(addr)) return;
    memcpy(t, code, cl + 1);
    if (ngcfg_clean_code(t, sizeof t) != (int)cl || find(c, addr, code) >= 0) return;
    put(&c->srv[c->nsrv++], addr, code);
}

void ngcfg_srv_find(NgCfg *c) {
    int i = find(c, c->addr, c->code);
    if (!c->addr[0]) {
        if (ngcfg_srv_pick(c, 0) < 0) none(c);
        return;
    }
    if (i < 0) {                                     // the built-in one, or a file from before the list
        i = c->nsrv < NGCFG_SRV_MAX ? c->nsrv++ : NGCFG_SRV_MAX - 1;
        put(&c->srv[i], c->addr, c->code);
    }
    ngcfg_srv_pick(c, i);
}

void ngcfg_srv_bake(NgCfg *c, const char *addr, const char *code) {
    int i;
    if (c->baked) {                                  // another one than before
        put(&c->srv[0], addr, code);
        if (c->pick == 0) ngcfg_srv_pick(c, 0);
        return;
    }
    i = find(c, addr, code);
    if (i < 0) i = c->nsrv < NGCFG_SRV_MAX ? c->nsrv++ : NGCFG_SRV_MAX - 1;
    memmove(&c->srv[1], &c->srv[0], (size_t)i * sizeof c->srv[0]);
    put(&c->srv[0], addr, code);
    c->baked = 1;
    if (c->pick == i) c->pick = 0;
    else if (c->pick >= 0 && c->pick < i) c->pick++;
    else if (c->pick < 0) ngcfg_srv_pick(c, 0);
}
