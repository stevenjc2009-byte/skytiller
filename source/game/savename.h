// savename.h - the player's own name for a saved flight (RENAME in the saves list). No 3DS headers.
#ifndef SKY_SAVENAME_H
#define SKY_SAVENAME_H

#include <stddef.h>
#include "../sim/world.h"

// In place: capitals, plain printable characters only, no spaces at the ends, at most
// WORLD_SAVENAME_LEN - 1 characters. Returns the new length (0 = no name).
int savename_clean(char *s, size_t n);

// A new file image of the save in `data` (any version that loads) with the name `name`
// (cleaned; "" removes it), written by the current writer. Everything else in the flight
// and the stored design name stay. malloc'd (*outSize bytes); NULL if `data` cannot load.
void *savename_rewrite(const void *data, size_t size, const char *name, size_t *outSize);

#endif
