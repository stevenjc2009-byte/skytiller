// aufz_guard.c - guard-page allocator for the loader fuzz test (tests/test_aufz_fuzz.c). NOT part of
// tools/test.sh (that compiles tests/*.c only); tools/fuzz_loaders.sh links it over malloc / calloc /
// free / realloc with -Wl,--wrap, because this MinGW has no AddressSanitizer.
// Every block ends exactly (16-byte rounding) at a PAGE_NOACCESS page, so one byte read or written
// past the end faults at once; the up-to-15 slack bytes hold a canary checked at free(); a freed block
// is released, so a use after free faults too. Blocks it does not know (libc's own) go to the real heap.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

void *__real_malloc(size_t n);
void *__real_calloc(size_t a, size_t b);
void *__real_realloc(void *p, size_t n);
void __real_free(void *p);

#define TAB 8192
#define CANARY 0xA5

typedef struct { void *user; void *base; size_t n; } Blk;
static Blk s_tab[TAB];
static CRITICAL_SECTION s_cs;
static volatile LONG s_init;

static void lock(void) {
    if (!s_init) {
        if (InterlockedCompareExchange(&s_init, 1, 0) == 0) { InitializeCriticalSection(&s_cs); s_init = 2; }
        while (s_init != 2) Sleep(0);
    }
    EnterCriticalSection(&s_cs);
}
static void unlock(void) { LeaveCriticalSection(&s_cs); }

static Blk *find(void *p) {
    for (int i = 0; i < TAB; i++)
        if (s_tab[i].user == p) return &s_tab[i];
    return NULL;
}

static void *guard_alloc(size_t n) {
    size_t page = 4096, rn = (n + 15) & ~(size_t)15, body = (rn + page - 1) / page * page;
    if (n == 0) rn = 16, body = page;
    if (n > ((size_t)1 << 31)) return NULL;
    unsigned char *base = (unsigned char *)VirtualAlloc(NULL, body + page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!base) return NULL;
    DWORD old;
    VirtualProtect(base + body, page, PAGE_NOACCESS, &old);
    unsigned char *user = base + body - rn;
    memset(user + n, CANARY, rn - n);
    lock();
    Blk *b = find(NULL);
    if (b) { b->user = user; b->base = base; b->n = n; }
    unlock();
    if (!b) { VirtualFree(base, 0, MEM_RELEASE); return NULL; }   // table full: the caller gets NULL, loudly
    return user;
}

static void guard_check(Blk *b) {
    size_t rn = (b->n + 15) & ~(size_t)15;
    if (b->n == 0) rn = 16;
    for (size_t i = b->n; i < rn; i++)
        if (((unsigned char *)b->user)[i] != CANARY) {
            fprintf(stderr, "AUFZ GUARD: block of %u bytes written %u bytes past its end\n", (unsigned)b->n, (unsigned)(i - b->n + 1));
            fflush(stderr);
            _exit(97);
        }
}

void *__wrap_malloc(size_t n) { return guard_alloc(n); }

void *__wrap_calloc(size_t a, size_t b) {
    if (b && a > ((size_t)1 << 31) / b) return NULL;
    return guard_alloc(a * b);   // VirtualAlloc memory is zero
}

void __wrap_free(void *p) {
    if (!p) return;
    lock();
    Blk *b = find(p);
    Blk c;
    if (b) { c = *b; memset(b, 0, sizeof *b); }
    unlock();
    if (!b) { __real_free(p); return; }
    guard_check(&c);
    VirtualFree(c.base, 0, MEM_RELEASE);
}

void *__wrap_realloc(void *p, size_t n) {
    if (!p) return guard_alloc(n);
    lock();
    Blk *b = find(p);
    size_t old = b ? b->n : 0;
    unlock();
    if (!b) return __real_realloc(p, n);
    void *q = guard_alloc(n);
    if (!q) return NULL;
    memcpy(q, p, old < n ? old : n);
    __wrap_free(p);
    return q;
}
