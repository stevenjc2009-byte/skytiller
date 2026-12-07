// test_net_guard_unet.h - guard-page payload buffer for the receive fuzz (test_net_guard_unet.c).
#ifndef SKY_TEST_NET_GUARD_UNET_H
#define SKY_TEST_NET_GUARD_UNET_H

#include <stddef.h>
#include <stdint.h>

#define GB_MAX 16384
extern unsigned fz_seed;        // what a crash report prints
extern long fz_iter;
extern int fz_type;
extern const char *fz_ctx;
int gb_init(void);              // 1 = ready. Also installs the crash report (Windows)
// Copy n <= GB_MAX bytes so that the byte after them is on a no-access page.
const uint8_t *gput(const void *src, size_t n);

#endif
