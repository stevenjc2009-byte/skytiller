// netgame_int.h - state shared by netgame*.c (the session, its transport, the SD config). Not for other files.
#ifndef SKY_NETGAME_INT_H
#define SKY_NETGAME_INT_H

#include "game/netgame.h"
#include "net/net_relay.h"
#include "net/ngcfg.h"
#include "net/ngwords.h"

typedef struct {
    int mode;                       // NG_*
    NetSync *sync;
    NetRelay *relay;                // host only
    char name[NET_NAME_LEN], code[NET_CODE_LEN];
    char hostport[NGCFG_ADDR_LEN];  // server mode
    char peerName[NET_NAME_LEN];    // guest: the name of the game joined (to find it again)
    uint32_t sessionMs;             // when it started
    uint32_t stateMs;               // when the NS_ state last changed
    int lastState;
    uint32_t retryMs;               // last try to open the socket / network again
    uint32_t refusedBase;           // netsoc_refused() at the start of the try
    uint32_t pumpMs;                // last time flight pumped (netgame_pre / post)
    int pumped;                     // flight has pumped at least once
    int recover;                    // local play: 0 fine, 1 leaving, 2 scanning, 3 joining
    char fail[48];                  // why the last start failed (shown while no session runs)
    uint32_t serial;                // counts sessions (fresh_sync): never 0, never the same twice, unlike an address
} NgState;

extern NgState g_ng;

uint32_t ng_now(void);              // osGetTime() cut to 32 bits: use only differences (ng_since)

// netgame_tr.c: the wireless under the session
void ngtr_client_send(void *user, const void *data, size_t n);   // NetSend: to the relay
int ngtr_open_server(void);         // 0 = opened / opening
void ngtr_close(void);              // sockets / network down
void ngtr_drive(uint32_t now);      // state machines: reopen, local recovery
void ngtr_pump_in(uint32_t now);    // datagrams in (relay side and client side), relay step

// netgame_cfg.c
NgCfg *netgame_cfg(void);           // loaded on first use; never NULL
void netgame_cfg_save(void);        // queued write to sdmc:/skytiller/net.cfg

#endif
