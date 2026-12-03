// soc_share.c - see soc_share.h
#include "soc_share.h"
#include <malloc.h>
#include <stdlib.h>

static LightLock s_lock = 1;        // 1 = unlocked (libctru's LightLock_Init value)
static int s_users;
static void *s_mem;
static uint32_t s_size;

Result socshare_get(uint32_t bytes)
{
    Result rc = 0;
    LightLock_Lock(&s_lock);
    if (s_users == 0) {
        s_mem = memalign(0x1000, bytes);
        if (!s_mem) rc = SOCSHARE_NOMEM;
        else {
            rc = socInit((u32 *)s_mem, bytes);
            if (R_FAILED(rc)) { free(s_mem); s_mem = NULL; }
            else s_size = bytes;
        }
    }
    if (R_SUCCEEDED(rc)) { rc = 0; s_users++; }
    LightLock_Unlock(&s_lock);
    return rc;
}

void socshare_put(void)
{
    LightLock_Lock(&s_lock);
    if (s_users > 0 && --s_users == 0) {
        socExit();
        free(s_mem);
        s_mem = NULL;
        s_size = 0;
    }
    LightLock_Unlock(&s_lock);
}

uint32_t socshare_size(void)
{
    LightLock_Lock(&s_lock);
    uint32_t n = s_size;
    LightLock_Unlock(&s_lock);
    return n;
}
