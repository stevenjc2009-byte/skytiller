// store.h - world.sav on disk: temp file + fsync + rename, a .bak of the one before, damage moved aside.
#ifndef SKY_STORE_H
#define SKY_STORE_H
#include <stddef.h>
#include "net/net_relay.h"

// 0 ok, -1 failed (message in err). Writes dir/world.sav (old one kept as world.sav.bak).
int store_save(const char *dir, const NetRelay *r, char *err, size_t errCap);
// 0 = loaded, 1 = nothing saved yet (fresh world), -1 = nothing usable (damaged files were moved aside).
// say gets one line describing what happened (which file, what was moved).
int store_load(const char *dir, NetRelay *r, char *say, size_t sayCap);
#endif
