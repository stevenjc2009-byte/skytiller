// net_soc.h - UDP over Wi-Fi (3DS soc service), non-blocking, IPv4 only.
//
//   netsoc_open("host:port")  starts it (port defaults to NET_PORT). A dotted address opens at
//                             once; a name is looked up on a thread (10 s limit), RESOLVING meanwhile.
//   netsoc_state()            call every frame: it also drives the lookup, notices Wi-Fi loss and
//                             re-opens by itself when Wi-Fi is back (state LOST -> OPEN).
//   netsoc_send / netsoc_recv never block. The peer address is kept across loss, sleep and HOME.
//   netsoc_close()            frees the socket and (after any lookup thread ends) the soc buffer.
// Local wireless (net_uds.h) and this cannot run together: the 3DS has one radio, UDS drops the
// Wi-Fi connection. netsoc_open refuses while netuds_active(); netuds refuses while netsoc_active().
#ifndef SKY_NET_SOC_H
#define SKY_NET_SOC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NETSOC_BUF_DEFAULT 0x100000     // soc service buffer (multiple of 0x1000), freed on close

enum { NETSOC_CLOSED = 0, NETSOC_RESOLVING, NETSOC_OPEN, NETSOC_LOST, NETSOC_FAILED };

void netsoc_set_buffer(uint32_t bytes);   // before netsoc_open; rounded up to 0x1000
uint32_t netsoc_buffer(void);             // bytes in use (0 = soc service not up)
int netsoc_open(const char *hostport);    // 0 started, -1 failed (state FAILED, netsoc_error())
int netsoc_state(void);
const char *netsoc_error(void);           // readable text of the last problem ("" = none)
int netsoc_send(const void *data, size_t n);        // 0 sent, 1 dropped (busy / not open), -1 error
int netsoc_recv(void *buf, size_t cap);             // bytes, 0 = nothing, -1 = not open / error
void netsoc_close(void);
bool netsoc_active(void);                 // socket or soc service still up
uint32_t netsoc_refused(void);            // ICMP "port unreachable" replies seen (server down)

#endif
