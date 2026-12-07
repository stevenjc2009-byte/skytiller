// test_net_guard_unet.c - guard-page payload buffer + crash report for tests/test_net_fuzz_unet.c. Own file because
// <windows.h> clashes with sim/craft.h (PC_NONE). This MinGW has no AddressSanitizer.
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif
#include "test_net_guard_unet.h"

#define GB_PAGE 4096u
static uint8_t *gb_base;
unsigned fz_seed;
long fz_iter;
int fz_type;
const char *fz_ctx = "";

#ifdef _WIN32
static LONG WINAPI fz_crash(EXCEPTION_POINTERS *e) {
    fprintf(stderr, "\nFUZZ CRASH code=%08lx at=%p seed=%u iter=%ld type=%d ctx=%s\n",
            (unsigned long)e->ExceptionRecord->ExceptionCode, e->ExceptionRecord->ExceptionAddress, fz_seed, fz_iter, fz_type, fz_ctx);
    fflush(stderr);
    ExitProcess(86);
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif

int gb_init(void) {
    if (gb_base) return 1;
#ifdef _WIN32
    {
        DWORD old;
        SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
        SetUnhandledExceptionFilter(fz_crash);
        gb_base = (uint8_t *)VirtualAlloc(NULL, GB_MAX + GB_PAGE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (gb_base) VirtualProtect(gb_base + GB_MAX, GB_PAGE, PAGE_NOACCESS, &old);
    }
#else
    gb_base = (uint8_t *)mmap(NULL, GB_MAX + GB_PAGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (gb_base == (uint8_t *)MAP_FAILED) gb_base = NULL;
    else mprotect(gb_base + GB_MAX, GB_PAGE, PROT_NONE);
#endif
    if (gb_base) memset(gb_base, 0xA5, GB_MAX);
    return gb_base != NULL;
}

const uint8_t *gput(const void *src, size_t n) {
    uint8_t *p = gb_base + GB_MAX - n;
    if (n) memcpy(p, src, n);
    return p;
}
