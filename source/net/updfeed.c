// updfeed.c - see updfeed.h
#include "net/updfeed.h"
#include <stdio.h>
#include <string.h>

#define HEAD "skytiller-update 1"
#define FILE_MAX 2048

int upd_ver_parse(const char *s, int v[3]) {
    int i;
    if (!s) return -1;
    for (i = 0; i < 3; i++) {
        int n = 0, x = 0;
        while (*s >= '0' && *s <= '9') {
            x = x * 10 + (*s++ - '0');
            if (++n > 3) return -1;
        }
        if (n == 0) return -1;
        v[i] = x;
        if (i < 2 && *s++ != '.') return -1;
    }
    return *s ? -1 : 0;
}

int upd_ver_cmp(const int a[3], const int b[3]) {
    int i;
    for (i = 0; i < 3; i++)
        if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
    return 0;
}

static int hexv(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int take_sha(UpdInfo *u, const char *v) {
    int i;
    if (strlen(v) != 64) return -1;
    for (i = 0; i < 32; i++) {
        int h = hexv((unsigned char)v[i * 2]), l = hexv((unsigned char)v[i * 2 + 1]);
        if (h < 0 || l < 0) return -1;
        u->sha[i] = (uint8_t)(h * 16 + l);
    }
    return 0;
}

static int take_size(UpdInfo *u, const char *v) {
    uint32_t x = 0;
    if (!*v) return -1;
    for (; *v; v++) {
        if (*v < '0' || *v > '9') return -1;
        x = x * 10u + (uint32_t)(*v - '0');
        if (x > UPD_MAX_SIZE) return -1;
    }
    if (x == 0) return -1;
    u->size = x;
    return 0;
}

// Shown on screen: the game's font has capitals only, so letters become capitals and the rest is dropped.
static void take_note(UpdInfo *u, const char *v) {
    char *o;
    int n = 0;
    if (u->nnotes >= UPD_NOTES) return;
    o = u->note[u->nnotes];
    for (; *v && n < UPD_NOTE_LEN - 1; v++) {
        int c = (unsigned char)*v;
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c >= ' ' && c <= 'Z') o[n++] = (char)c;
    }
    o[n] = 0;
    if (n) u->nnotes++;
}

int upd_parse(UpdInfo *u, const char *text, size_t n) {
    UpdInfo t;
    size_t i = 0;
    int first = 1, hv = 0, hs = 0, hh = 0;
    memset(&t, 0, sizeof t);
    memset(u, 0, sizeof *u);
    if (!text || n == 0 || n > FILE_MAX || memchr(text, 0, n)) return -1;
    while (i < n) {
        char line[128];
        size_t l = 0;
        char *eq;
        while (i < n && text[i] != '\n') {
            if (l >= sizeof line - 1) return -1;
            line[l++] = text[i++];
        }
        i++;
        while (l && line[l - 1] == '\r') l--;
        line[l] = 0;
        if (first) {
            if (strcmp(line, HEAD) != 0) return -1;
            first = 0;
            continue;
        }
        eq = strchr(line, '=');
        if (!eq) continue;
        *eq++ = 0;
        if (strcmp(line, "version") == 0) {
            if (hv++ || upd_ver_parse(eq, t.ver) < 0) return -1;
            snprintf(t.verText, sizeof t.verText, "%s", eq);
        } else if (strcmp(line, "size") == 0) {
            if (hs++ || take_size(&t, eq) < 0) return -1;
        } else if (strcmp(line, "sha256") == 0) {
            if (hh++ || take_sha(&t, eq) < 0) return -1;
        } else if (strcmp(line, "note") == 0) {
            take_note(&t, eq);
        }
    }
    if (!hv || !hs || !hh) return -1;
    *u = t;
    return 0;
}

int upd_newer(const UpdInfo *u, const char *have) {
    int h[3];
    if (upd_ver_parse(have, h) < 0) return 0;
    return upd_ver_cmp(u->ver, h) > 0;
}

int upd_url(char *out, size_t cap, const char *base, const UpdInfo *u) {
    int n = snprintf(out, cap, "%s/releases/download/v%s/skytiller.cia", base, u->verText);
    return n > 0 && (size_t)n < cap ? 0 : -1;
}
