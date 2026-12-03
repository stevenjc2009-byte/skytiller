// ngcfg.h - what the lobby remembers on the SD card (net.cfg): server address, player name, join code,
// a list of saved servers, and a random client id. Plain text, host-compilable. A bad file gives the defaults, never a crash.
#ifndef SKY_NGCFG_H
#define SKY_NGCFG_H

#include <stddef.h>
#include <stdint.h>
#include "net/net_proto.h"

#define NGCFG_ADDR_LEN 48
#define NGCFG_OWN_MAX 5             // servers the player can save, besides the built-in one
#define NGCFG_SRV_MAX (NGCFG_OWN_MAX + 1)

typedef struct {
    char addr[NGCFG_ADDR_LEN];
    char code[NET_CODE_LEN];
} NgServer;

typedef struct {
    char addr[NGCFG_ADDR_LEN];      // the picked server: "host:port" or "host" ("" = not typed yet)
    char name[NET_NAME_LEN];        // player name
    char code[NET_CODE_LEN];        // join code ("" = none)
    uint32_t clientId;              // 0 = not made yet
    uint32_t bake;                  // which built-in server was filled in last (0 = none)
    NgServer srv[NGCFG_SRV_MAX];    // the list. addr / code above are a copy of srv[pick]
    int nsrv, pick;                 // how many; which one (-1 = none)
    int baked;                      // 1 = srv[0] is the built-in one: not changed, not deleted, not in the file
} NgCfg;

void ngcfg_defaults(NgCfg *c);
// 0 = taken. -1 = bad file: *c is set to the defaults. Unknown lines are skipped.
int ngcfg_parse(NgCfg *c, const char *text, size_t n);
// Fill in a built-in server once: 1 = addr and code changed (save it), 0 = this one was filled in before,
// so whatever the player typed since then stays. It is always the first of the list.
int ngcfg_bake(NgCfg *c, const char *addr, const char *code);
// Text of the file. Bytes written, 0 = did not fit. A game from before the list reads it too (the picked server).
#define NGCFG_TEXT_MAX 768
size_t ngcfg_write(const NgCfg *c, char *buf, size_t cap);

// ---- the list of saved servers ----
int ngcfg_srv_pick(NgCfg *c, int i);            // 0 = picked (addr / code are its), -1 = no such one
int ngcfg_srv_add(NgCfg *c);                    // a new empty one, picked: its index, -1 = the list is full
int ngcfg_srv_fixed(const NgCfg *c, int i);     // 1 = the built-in one
int ngcfg_srv_del(NgCfg *c, int i);             // 0 = gone, -1 = not allowed
int ngcfg_srv_edit(NgCfg *c, const char *addr, const char *code);   // typed (cleaned) text into the picked one; none
                                                // picked or the built-in one: into a new one. -1 = the list is full
void ngcfg_srv_tidy(NgCfg *c);                  // entries without an address go

// Typed text: keep only what is allowed, cut to the field size. Returns the new length.
int ngcfg_clean_name(char *s, size_t cap);      // letters, digits, space, - _ (trimmed), at most NET_NAME_LEN-1
int ngcfg_clean_code(char *s, size_t cap);      // letters and digits, at most NET_CODE_LEN-1
int ngcfg_clean_addr(char *s, size_t cap);      // letters, digits, . - : _ , no spaces
// "host", "host:port" with port 1..65535 and a non-empty host. 1 = fine.
int ngcfg_addr_ok(const char *s);
// The host and the port (default NET_PORT) of a good address. 0 = good.
int ngcfg_addr_split(const char *s, char *host, size_t cap, int *port);

#endif
