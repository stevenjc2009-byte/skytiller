// save_io.c - the file work behind save.c: folders, atomic write, remove, read with .bak.
#include "save.h"
#include "save_int.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "log.h"

static bool s_dirs_ok;

static bool make_dir(const char *p)
{
    if (mkdir(p, 0777) == 0 || errno == EEXIST) return true;
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

bool save_init_dirs(void)
{
    if (s_dirs_ok) return true;
    static const char *dirs[] = {
        SAVE_ROOT, SAVE_ROOT "/crafts", SAVE_ROOT "/shots", SAVE_ROOT "/saves",
        SAVE_ROOT "/photos",
    };
    bool ok = true;
    for (size_t i = 0; i < sizeof dirs / sizeof dirs[0]; i++) {
        if (!make_dir(dirs[i])) {
            log_printf("save: mkdir %s failed (errno %d)", dirs[i], errno);
            ok = false;
        }
    }
    s_dirs_ok = ok;
    return ok;
}

// The file work itself. Runs on the worker thread too: never logs (log.c is not
// thread-safe), the reason goes to err for the main thread to log.
bool write_atomic(const char *path, const void *data, size_t size, char *err, size_t errn)
{
    char tmp[256], bak[256];
    err[0] = 0;
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp ||
        snprintf(bak, sizeof bak, "%s.bak", path) >= (int)sizeof bak) {
        snprintf(err, errn, "path too long");
        return false;
    }
    FILE *f = fopen(tmp, "wb");
    if (!f) {
        snprintf(err, errn, "cannot open %.80s", tmp);
        return false;
    }
    bool ok = fwrite(data, 1, size, f) == size;
    ok = (fclose(f) == 0) && ok;
    if (!ok) {
        remove(tmp);
        snprintf(err, errn, "write %.80s failed", tmp);
        return false;
    }
    // The 3DS FS cannot rename over an existing file: keep the old one as
    // .bak until the new one is in place.
    // A .bak is the last good copy when path is missing (a save cut off between the two renames) or
    // empty (read_with_bak reads it past an empty path): only a path with data may replace it.
    struct stat st;
    bool has_old = stat(path, &st) == 0 && st.st_size > 0;
    bool had_old = false;
    if (has_old) {
        remove(bak);
        had_old = rename(path, bak) == 0;
    } else {
        remove(path);   // absent or empty: nothing to keep, but rename() cannot replace the empty file
    }
    if (rename(tmp, path) != 0) {
        if (had_old) rename(bak, path);
        remove(tmp);
        snprintf(err, errn, "rename to %.70s failed", path);
        return false;
    }
    remove(bak);   // the new file is in place: any older copy is stale
    return true;
}

static bool exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

// True only when the file, its .bak and its .tmp are all gone and at least one of them was there. A file that
// would not go is a failure however many of the others did (checked by looking, not by errno).
bool remove_all(const char *path, char *err, size_t errn)
{
    char alt[2][260];
    bool removed = remove(path) == 0;   // only a .bak / .tmp may be left after a cut-off save
    snprintf(alt[0], sizeof alt[0], "%s.bak", path);
    removed |= remove(alt[0]) == 0;
    snprintf(alt[1], sizeof alt[1], "%s.tmp", path);
    removed |= remove(alt[1]) == 0;
    bool left = exists(path) || exists(alt[0]) || exists(alt[1]);
    err[0] = 0;
    if (left) snprintf(err, errn, "could not remove %.70s", path);
    else if (!removed) snprintf(err, errn, "nothing to remove at %.70s", path);
    return removed && !left;
}


// Whole file, or NULL. *opened (may be NULL) = the file could be opened.
static void *read_all(const char *path, size_t *size_out, bool *opened)
{
    FILE *f = fopen(path, "rb");
    if (opened) *opened = f != NULL;
    if (!f) return NULL;
    char *buf = NULL;
    if (fseek(f, 0, SEEK_END) == 0) {
        long n = ftell(f);
        if (n > 0 && fseek(f, 0, SEEK_SET) == 0) {
            buf = malloc((size_t)n + 1);
            if (buf && fread(buf, 1, (size_t)n, f) == (size_t)n) {
                buf[n] = '\0';
                if (size_out) *size_out = (size_t)n;
            } else {
                free(buf);
                buf = NULL;
            }
        }
    }
    fclose(f);
    return buf;
}

// path, else path.bak (also when path is empty: a write cut off at 0 bytes). *found = either could be opened. Worker thread too: no logging.
void *read_with_bak(const char *path, size_t *size_out, bool *found)
{
    bool a = false, b = false;
    void *d = read_all(path, size_out, &a);
    if (!d) {
        char bak[256];
        if (snprintf(bak, sizeof bak, "%s.bak", path) < (int)sizeof bak) d = read_all(bak, size_out, &b);
    }
    if (found) *found = a || b;
    return d;
}
