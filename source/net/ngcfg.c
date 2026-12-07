// ngcfg.c - see ngcfg.h
#include "net/ngcfg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "net/ngcfg_int.h"

#define FILE_HEAD "skytiller-net 1"
#define FILE_MAX 1024

void ngcfg_defaults(NgCfg *c) {
    memset(c, 0, sizeof *c);
    strcpy(c->name, "PLAYER");
    c->pick = -1;
}

static int is_alnum(int ch) { return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'); }

static int name_ch(int ch) { return is_alnum(ch) || ch == ' ' || ch == '-' || ch == '_'; }
static int code_ch(int ch) { return is_alnum(ch); }
static int addr_ch(int ch) { return is_alnum(ch) || ch == '.' || ch == '-' || ch == ':' || ch == '_'; }

// Keep the allowed characters, at most max of them.
static int clean(char *s, size_t cap, size_t max, int (*ok)(int)) {
    size_t i, o = 0;
    if (!s || cap == 0) return 0;
    if (max > cap - 1) max = cap - 1;
    for (i = 0; s[i] && o < max; i++)
        if (ok((unsigned char)s[i])) s[o++] = s[i];
    s[o] = 0;
    return (int)o;
}

int ngcfg_clean_name(char *s, size_t cap) {
    int n = clean(s, cap, NET_NAME_LEN - 1, name_ch);
    while (n > 0 && s[n - 1] == ' ') s[--n] = 0;
    if (n > 0 && s[0] == ' ') {                     // leading spaces
        int k = 0;
        while (s[k] == ' ') k++;
        memmove(s, s + k, (size_t)(n - k) + 1);
        n -= k;
    }
    return n;
}
int ngcfg_clean_code(char *s, size_t cap) { return clean(s, cap, NET_CODE_LEN - 1, code_ch); }
int ngcfg_clean_addr(char *s, size_t cap) { return clean(s, cap, NGCFG_ADDR_LEN - 1, addr_ch); }

int ngcfg_addr_split(const char *s, char *host, size_t cap, int *port) {
    const char *colon;
    size_t hl, i;
    long p = NET_PORT;
    if (!s || !*s) return -1;
    for (i = 0; s[i]; i++) if (!addr_ch((unsigned char)s[i])) return -1;
    colon = strrchr(s, ':');
    hl = colon ? (size_t)(colon - s) : strlen(s);
    if (hl == 0 || hl >= cap) return -1;
    if (memchr(s, ':', hl)) return -1;              // a second colon: IPv6, not supported
    if (colon) {
        const char *d = colon + 1;
        p = 0;
        if (!*d) return -1;
        for (; *d; d++) {
            if (*d < '0' || *d > '9') return -1;
            p = p * 10 + (*d - '0');
            if (p > 65535) return -1;
        }
        if (p < 1) return -1;
    }
    memcpy(host, s, hl);
    host[hl] = 0;
    if (port) *port = (int)p;
    return 0;
}

int ngcfg_addr_ok(const char *s) {
    char h[NGCFG_ADDR_LEN];
    return ngcfg_addr_split(s, h, sizeof h, NULL) == 0;
}

// One "key=value" line into the config. 0 ok, -1 bad value.
static int take(NgCfg *c, const char *key, const char *v) {
    size_t vl = strlen(v);
    if (strcmp(key, "addr") == 0) {
        char t[NGCFG_ADDR_LEN];
        if (vl >= sizeof t) return -1;
        memcpy(t, v, vl + 1);
        if (ngcfg_clean_addr(t, sizeof t) != (int)vl) return -1;
        if (vl && !ngcfg_addr_ok(t)) return -1;
        memcpy(c->addr, t, vl + 1);
    } else if (strcmp(key, "name") == 0) {
        char t[NET_NAME_LEN];
        if (vl >= sizeof t) return -1;
        memcpy(t, v, vl + 1);
        if (ngcfg_clean_name(t, sizeof t) != (int)vl) return -1;
        if (vl) memcpy(c->name, t, vl + 1);
    } else if (strcmp(key, "code") == 0) {
        char t[NET_CODE_LEN];
        if (vl >= sizeof t) return -1;
        memcpy(t, v, vl + 1);
        if (ngcfg_clean_code(t, sizeof t) != (int)vl) return -1;
        memcpy(c->code, t, vl + 1);
    } else if (strcmp(key, "id") == 0 || strcmp(key, "bake") == 0) {
        char *end = NULL;
        unsigned long id;
        if (vl == 0 || vl > 8) return -1;
        id = strtoul(v, &end, 16);
        if (!end || *end) return -1;
        if (key[0] == 'i') c->clientId = (uint32_t)id;
        else c->bake = (uint32_t)id;
    } else if (strcmp(key, "srv") == 0) {
        ngcfg_srv_line(c, v);                        // a broken one is left out, the rest stays
    }
    return 0;
}

int ngcfg_parse(NgCfg *c, const char *text, size_t n) {
    NgCfg t;
    size_t i = 0;
    int first = 1;
    ngcfg_defaults(&t);
    if (!text || n == 0 || n > FILE_MAX || memchr(text, 0, n)) goto bad;
    while (i < n) {
        char line[96];
        size_t l = 0;
        char *eq;
        while (i < n && text[i] != '\n') {
            if (l >= sizeof line - 1) goto bad;
            line[l++] = text[i++];
        }
        i++;
        while (l && line[l - 1] == '\r') l--;
        line[l] = 0;
        if (first) {
            if (strcmp(line, FILE_HEAD) != 0) goto bad;
            first = 0;
            continue;
        }
        if (!l || line[0] == '#') continue;
        eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        if (take(&t, line, eq + 1) < 0) goto bad;
    }
    if (first) goto bad;
    ngcfg_srv_find(&t);
    *c = t;
    return 0;
bad:
    ngcfg_defaults(c);
    return -1;
}

static uint32_t bake_hash(const char *addr, const char *code) {
    uint32_t h = 2166136261u;
    const char *s;
    for (s = addr; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    h = (h ^ 0x0Au) * 16777619u;
    for (s = code; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    return h ? h : 1;
}

int ngcfg_bake(NgCfg *c, const char *addr, const char *code) {
    uint32_t h;
    if (!ngcfg_addr_ok(addr) || strlen(addr) >= sizeof c->addr || strlen(code) >= sizeof c->code) return 0;
    h = bake_hash(addr, code);
    if (c->bake == h) { if (!c->baked) ngcfg_srv_bake(c, addr, code); return 0; }
    if (c->pick >= 0 && c->bake && bake_hash(c->addr, c->code) == c->bake) ngcfg_srv_del(c, c->pick);   // the old built-in one
    c->bake = h;
    ngcfg_srv_bake(c, addr, code);
    ngcfg_srv_pick(c, 0);
    return 1;
}

size_t ngcfg_write(const NgCfg *c, char *buf, size_t cap) {
    // A typed-in address that is not host[:port] stays in the list while it is edited, but must never reach the file:
    // ngcfg_parse refuses a bad addr= line as a whole, and the next start would forget the name, the id and every server.
    const char *addr = ngcfg_addr_ok(c->addr) ? c->addr : "";
    int n = snprintf(buf, cap, FILE_HEAD "\naddr=%s\nname=%s\ncode=%s\nid=%08lx\nbake=%08lx\n", addr, c->name, c->code,
                     (unsigned long)c->clientId, (unsigned long)c->bake);
    int i;
    for (i = c->baked ? 1 : 0; i < c->nsrv && n > 0 && (size_t)n < cap; i++)
        if (c->srv[i].addr[0]) n += snprintf(buf + n, cap - (size_t)n, "srv=%s|%s\n", c->srv[i].addr, c->srv[i].code);
    return n > 0 && (size_t)n < cap ? (size_t)n : 0;
}
