// net_soc_dns.h - name lookup on a detached low-priority thread (3DS soc service must be up).
// getaddrinfo cannot be interrupted, so a cancel / timeout abandons the thread: it finishes
// alone and frees its own job. netdns_threads() tells net_soc when the soc service may close.
#ifndef SKY_NET_SOC_DNS_H
#define SKY_NET_SOC_DNS_H

#include <stdint.h>

#define NETDNS_LIMIT_MS 10000

typedef struct NetDns NetDns;

NetDns *netdns_start(const char *host);   // NULL = out of memory / no thread
// 0 = still looking. 1 = done, *ip is the IPv4 address in network byte order. -1 = failed, *err
// is a short readable text. After 1 or -1 the NetDns is gone (do not poll or cancel it again).
int netdns_poll(NetDns *d, uint32_t *ip, const char **err);
void netdns_cancel(NetDns *d);            // safe at any time before poll returned non-zero
int netdns_threads(void);                 // lookup threads still running (abandoned ones too)

#endif
