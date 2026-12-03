// ngcfg_int.h - shared by ngcfg.c (the file) and ngcfg_srv.c (the list of saved servers). Not for other files.
#ifndef SKY_NGCFG_INT_H
#define SKY_NGCFG_INT_H

#include "net/ngcfg.h"

void ngcfg_srv_line(NgCfg *c, const char *v);   // "addr|code" of the file: into the list, left out when it is bad
void ngcfg_srv_find(NgCfg *c);                  // after the file: addr / code picked in the list (put there when new)
void ngcfg_srv_bake(NgCfg *c, const char *addr, const char *code);   // the built-in one: first, once

#endif
