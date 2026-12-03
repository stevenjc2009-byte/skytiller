// store.c - see store.h.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <io.h>
#define FSYNC(f) _commit(_fileno(f))
#else
#include <unistd.h>
#define FSYNC(f) fsync(fileno(f))
#endif
#include "store.h"

#define PATH_MAX_LEN 512
#define MAX_SAVE (4u << 20)

static void path(char *out, const char *dir, const char *name) { snprintf(out, PATH_MAX_LEN, "%s/%s", dir, name); }

static int move(const char *from, const char *to) {
#ifdef _WIN32
    remove(to);                                      // rename() will not replace an existing file there
#endif
    return rename(from, to);
}

static int exists(const char *p) {
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

int store_save(const char *dir, const NetRelay *r, char *err, size_t errCap) {
    char sav[PATH_MAX_LEN], tmp[PATH_MAX_LEN], bak[PATH_MAX_LEN];
    size_t n = relay_save(r, NULL, 0), got;
    uint8_t *buf;
    FILE *f;
    path(sav, dir, "world.sav");
    path(tmp, dir, "world.sav.tmp");
    path(bak, dir, "world.sav.bak");
    if (n == 0 || n > MAX_SAVE) { snprintf(err, errCap, "save size %lu", (unsigned long)n); return -1; }
    buf = (uint8_t *)malloc(n);
    if (!buf) { snprintf(err, errCap, "out of memory"); return -1; }
    got = relay_save(r, buf, n);
    if (got == 0) { free(buf); snprintf(err, errCap, "relay_save failed"); return -1; }
    f = fopen(tmp, "wb");
    if (!f) { snprintf(err, errCap, "cannot write %s: %s", tmp, strerror(errno)); free(buf); return -1; }
    if (fwrite(buf, 1, got, f) != got || fflush(f) != 0 || FSYNC(f) != 0) {
        snprintf(err, errCap, "write %s failed: %s", tmp, strerror(errno));
        fclose(f); remove(tmp); free(buf);
        return -1;
    }
    free(buf);
    if (fclose(f) != 0) { snprintf(err, errCap, "close %s failed", tmp); remove(tmp); return -1; }
    if (exists(sav)) move(sav, bak);                 // the previous good one becomes the backup
    if (move(tmp, sav) != 0) { snprintf(err, errCap, "rename to %s failed: %s", sav, strerror(errno)); return -1; }
    return 0;
}

// Read a whole file (bounded). NULL when missing, or too big.
static uint8_t *slurp(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb");
    uint8_t *b;
    long len;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0 || (len = ftell(f)) < 0 || (unsigned long)len > MAX_SAVE || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    b = (uint8_t *)malloc((size_t)len + 1);
    if (!b) { fclose(f); return NULL; }
    *n = fread(b, 1, (size_t)len, f);
    fclose(f);
    if (*n != (size_t)len) { free(b); return NULL; }
    return b;
}

// 0 loaded, 1 missing, -1 present but refused.
static int try_file(const char *p, NetRelay *r) {
    size_t n = 0;
    uint8_t *b = slurp(p, &n);
    int rc;
    if (!b) return exists(p) ? -1 : 1;
    rc = relay_load(r, b, n) == 0 ? 0 : -1;
    free(b);
    return rc;
}

static void aside(const char *p, char *out, size_t cap) {
    char to[PATH_MAX_LEN + 32];
    snprintf(to, sizeof to, "%s.bad-%lu", p, (unsigned long)time(NULL));
    if (move(p, to) == 0) snprintf(out, cap, "%s", to);
    else snprintf(out, cap, "(could not move %s)", p);
}

int store_load(const char *dir, NetRelay *r, char *say, size_t sayCap) {
    char sav[PATH_MAX_LEN], bak[PATH_MAX_LEN], moved[PATH_MAX_LEN + 32];
    int a, b;
    path(sav, dir, "world.sav");
    path(bak, dir, "world.sav.bak");
    a = try_file(sav, r);
    if (a == 0) { snprintf(say, sayCap, "loaded %s", sav); return 0; }
    if (a == 1) {
        b = try_file(bak, r);
        if (b == 0) { snprintf(say, sayCap, "world.sav missing, loaded %s", bak); return 0; }
        if (b == 1) { snprintf(say, sayCap, "no saved world, starting fresh"); return 1; }
        aside(bak, moved, sizeof moved);
        snprintf(say, sayCap, "backup was damaged, moved to %s, starting fresh", moved);
        return -1;
    }
    aside(sav, moved, sizeof moved);                 // damaged: keep the evidence, use the backup
    b = try_file(bak, r);
    if (b == 0) { snprintf(say, sayCap, "world.sav was damaged (moved to %s), loaded %s", moved, bak); return 0; }
    if (b == -1) {
        char m2[PATH_MAX_LEN + 32];
        aside(bak, m2, sizeof m2);
        snprintf(say, sayCap, "world.sav and backup damaged (moved to %s and %s), starting fresh", moved, m2);
        return -1;
    }
    snprintf(say, sayCap, "world.sav was damaged (moved to %s), no backup, starting fresh", moved);
    return -1;
}
