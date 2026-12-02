// test_main.c - runs every TEST() registered via t.h.
// Usage: tests.exe [substring]   (only tests whose name contains substring run)
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t.h"

#define T_MAX_TESTS 1024

typedef struct {
    const char *name;
    const char *file;
    t_fn fn;
} TEntry;

static TEntry s_tests[T_MAX_TESTS];
static int s_ntests;
static long s_pass, s_fail;
static const char *s_cur = "";

void t_register(const char *name, const char *file, t_fn fn) {
    if (s_ntests >= T_MAX_TESTS) {
        fprintf(stderr, "t.h: too many tests (max %d)\n", T_MAX_TESTS);
        exit(2);
    }
    s_tests[s_ntests].name = name;
    s_tests[s_ntests].file = file;
    s_tests[s_ntests].fn = fn;
    s_ntests++;
}

void t_check(int ok, const char *file, int line, const char *expr) {
    if (ok) { s_pass++; return; }
    s_fail++;
    printf("  FAIL %s:%d [%s] CHECK(%s)\n", file, line, s_cur, expr);
}

void t_check_near(double a, double b, double tol, const char *file, int line,
                  const char *ea, const char *eb) {
    // NaN on either side always fails.
    if (fabs(a - b) <= tol) { s_pass++; return; }
    s_fail++;
    printf("  FAIL %s:%d [%s] CHECK_NEAR(%s, %s): %.17g vs %.17g (diff %.3g > tol %.3g)\n",
           file, line, s_cur, ea, eb, a, b, fabs(a - b), tol);
}

void t_check_msg(int ok, const char *file, int line, const char *fmt, ...) {
    va_list ap;
    if (ok) { s_pass++; return; }
    s_fail++;
    printf("  FAIL %s:%d [%s] ", file, line, s_cur);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
}

static int cmp_entry(const void *a, const void *b) {
    const TEntry *x = (const TEntry *)a, *y = (const TEntry *)b;
    int c = strcmp(x->file, y->file);
    return c ? c : strcmp(x->name, y->name);
}

int main(int argc, char **argv) {
    const char *filter = argc > 1 ? argv[1] : NULL;
    int i, ran = 0;
    qsort(s_tests, (size_t)s_ntests, sizeof(TEntry), cmp_entry);
    for (i = 0; i < s_ntests; i++) {
        long p0 = s_pass, f0 = s_fail;
        if (filter && !strstr(s_tests[i].name, filter)) continue;
        s_cur = s_tests[i].name;
        s_tests[i].fn();
        ran++;
        printf("%s %-40s %ld checks%s\n", s_fail > f0 ? "FAIL" : "ok  ", s_tests[i].name,
               (s_pass - p0) + (s_fail - f0), s_fail > f0 ? " <<<" : "");
        fflush(stdout);
    }
    printf("\n%d tests run\n", ran);
    printf("PASSED %ld checks / FAILED %ld checks\n", s_pass, s_fail);
    if (ran == 0) {
        printf("no tests matched\n");
        return 1;
    }
    return s_fail ? 1 : 0;
}
