// starters.h - the built-in designs the LOAD list offers (GAME-2, 2026-12-03). They live in the code,
// not on the SD card, so nothing can overwrite or delete them.
#ifndef SKY_STARTERS_H
#define SKY_STARTERS_H

#include "craft.h"

#define STARTER_COUNT 3

// Short name for the list ("HOPPER"); "" when k is out of range.
const char *starter_name(int k);
// Builds design k into bp (stages set, name set). 1 = ok, 0 = bad k or a part did not fit.
int starter_build(int k, Craft *bp);

#endif
