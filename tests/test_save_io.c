// test_save_io.c - reading a save file: a file cut off at 0 bytes falls back to its .bak copy.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"
#include <sys/stat.h>
#ifdef _WIN32
#define mkdir(p, m) mkdir(p)
#endif
#include "../source/platform/save_io.c"

static void put(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL);
    if (!f) return;
    fwrite(text, 1, strlen(text), f);
    fclose(f);
}

TEST(save_empty_file_reads_the_backup) {
    const char *p = "t_save_io.tmp", *bak = "t_save_io.tmp.bak";
    size_t n = 0;
    bool found = false;
    put(p, "");
    put(bak, "older");
    char *d = read_with_bak(p, &n, &found);
    CHECK(found && d && n == 5 && strcmp(d, "older") == 0);
    free(d);
    put(p, "newer!");
    d = read_with_bak(p, &n, &found);
    CHECK(found && d && n == 6 && strcmp(d, "newer!") == 0);
    free(d);
    put(p, "");
    remove(bak);
    d = read_with_bak(p, &n, &found);
    CHECK(found && d == NULL);   // there, but nothing in it: "unreadable", not "no file"
    free(d);
    remove(p);
}
