// updater_cia.c - see updater_cia.h
#include "updater_cia.h"

#include <3ds.h>
#include <stdlib.h>

#include "log.h"

struct UpdCia {
    Handle h;
    u64 off;
};

const char *updcia_start(UpdCia **out)
{
    UpdCia *c = (UpdCia *)calloc(1, sizeof *c);
    Result rc;
    if (!c) return "OUT OF MEMORY";
    rc = amInit();
    if (R_FAILED(rc)) {
        log_printf("updater: amInit %08lX", (unsigned long)rc);
        free(c);
        return "THIS COPY MAY NOT INSTALL - USE THE CIA";
    }
    rc = AM_StartCiaInstall(MEDIATYPE_SD, &c->h);
    if (R_FAILED(rc)) {
        log_printf("updater: start install %08lX", (unsigned long)rc);
        amExit();
        free(c);
        return "THE INSTALL DID NOT START";
    }
    *out = c;
    return NULL;
}

bool updcia_write(UpdCia *c, const void *data, size_t n)
{
    u32 wrote = 0;
    Result rc = FSFILE_Write(c->h, &wrote, c->off, data, (u32)n, 0);
    if (R_FAILED(rc) || wrote != n) {
        log_printf("updater: write %08lX %lu of %lu", (unsigned long)rc, (unsigned long)wrote, (unsigned long)n);
        return false;
    }
    c->off += n;
    return true;
}

void updcia_cancel(UpdCia *c)
{
    AM_CancelCIAInstall(c->h);
    amExit();
    free(c);
}

const char *updcia_finish(UpdCia *c)
{
    Result rc = AM_FinishCiaInstall(c->h);
    amExit();
    free(c);
    if (R_SUCCEEDED(rc)) return NULL;
    log_printf("updater: finish %08lX", (unsigned long)rc);
    return "THE INSTALL FAILED AT THE LAST STEP";
}
