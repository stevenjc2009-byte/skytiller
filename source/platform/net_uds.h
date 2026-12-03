// net_uds.h - local wireless between two to four 3DSes (UDS, nwm::UDS service).
//
// Host: netuds_host() creates a 4-node network (host = node 1) and runs the relay in this same
// 3DS: relay addresses are UDS node ids; the host's own game client talks to its relay through the
// memory queue pair of net_local.h (node 1). Client: netuds_scan(), netuds_scan_get(), netuds_join().
//   client side  : netuds_send / netuds_recv      (host: memory queue, joined client: radio to node 1)
//   relay side   : netuds_relay_send / netuds_relay_recv (host only; addr = node id)
// Slow calls (scan, create, join: a second or more) run on a worker thread: poll netuds_state()
// every frame, which also finds a lost client / a host that quit. Never blocks the main loop.
// WI-FI: the 3DS has one radio. While a UDS network exists the infrastructure (soc) connection is
// gone, so netuds_init refuses while netsoc_active() and netsoc_open refuses while netuds_active().
// Wi-Fi comes back on its own a few seconds after netuds_close(); netsoc_open fails until then
// ("WI-FI IS OFF"), so retry. The hardware Wi-Fi switch must be on.
// netuds_close() must be called at exit; an APT exit hook also calls it.
#ifndef SKY_NET_UDS_H
#define SKY_NET_UDS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "net/net_proto.h"
#include "net_local.h"

#define NETUDS_MAX_GAMES 8

enum { NETUDS_OFF = 0, NETUDS_IDLE, NETUDS_SCANNING, NETUDS_CREATING, NETUDS_JOINING,
       NETUDS_HOST, NETUDS_CLIENT, NETUDS_ENDED };
enum { NETUDS_RC_INIT = 0, NETUDS_RC_SCAN, NETUDS_RC_CREATE, NETUDS_RC_JOIN, NETUDS_RC_COUNT };

typedef struct {
    char name[NET_NAME_LEN];    // host's player name
    uint8_t version;            // host's NET_PROTO_VER
    uint8_t compatible;         // version equals ours
    uint8_t nodes, maxNodes;    // players in it now, room for
} NetUdsGame;

bool netuds_active(void);                       // anything up (init done, network or operation)
int netuds_init(void);                          // 0 ok, -1 failed (netuds_error()); the others call it
int netuds_state(void);                         // drive every frame; ENDED = network lost (netuds_error()),
                                                // call netuds_leave() to get back to IDLE
const char *netuds_error(void);                 // readable text of the last problem ("" = none)
uint32_t netuds_rc(int which);                  // raw Result of the last init / scan / create / join
int netuds_scan(void);                          // start a scan: 0 started, -1 refused
int netuds_scan_count(void);                    // games found by the last finished scan
int netuds_scan_get(int i, NetUdsGame *out);    // 0 ok, -1 bad index
int netuds_host(const char *name, const char *code);   // start a network (code "" = none)
int netuds_join(int gameIndex, const char *code);      // join a scanned game
int netuds_peers(void);                         // host: clients connected now; client: 1 while joined
int netuds_send(const void *data, size_t n);    // 0 sent, 1 dropped, -1 error / too big
int netuds_recv(void *buf, size_t cap);         // bytes, 0 = none, -1 = not connected
int netuds_relay_send(uint64_t addr, const void *data, size_t n);   // host only, same returns
int netuds_relay_recv(void *buf, size_t cap, uint64_t *addr);       // host only, same returns
void netuds_leave(void);                        // destroy / leave the network, stay initialised
void netuds_close(void);                        // everything down (udsExit, ndmu, hooks, queues)

#endif
