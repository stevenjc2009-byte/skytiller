// updater_cia.h - installs a CIA piece by piece (am service). Nothing changes until updcia_finish.
#ifndef SKY_UPDATER_CIA_H
#define SKY_UPDATER_CIA_H

#include <stdbool.h>
#include <stddef.h>

typedef struct UpdCia UpdCia;

// NULL = started (*out set). Else why not, in capitals.
const char *updcia_start(UpdCia **out);
bool updcia_write(UpdCia *c, const void *data, size_t n);
void updcia_cancel(UpdCia *c);          // frees c
const char *updcia_finish(UpdCia *c);   // frees c. NULL = installed

#endif
