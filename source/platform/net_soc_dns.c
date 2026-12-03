// net_soc_dns.c - see net_soc_dns.h
#include "net_soc_dns.h"

#include <3ds.h>
#include <netdb.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

#define DNS_STACK 0x8000

struct NetDns {
    LightLock lock;
    int done;           // thread finished (guarded by lock)
    int abandoned;      // owner gone (guarded by lock)
    int ok;
    uint32_t ip;
    uint64_t startMs;
    char host[64];
};

static volatile int s_threads;

static void dns_free(NetDns *d) { free(d); }

static void dns_thread(void *arg)
{
    NetDns *d = (NetDns *)arg;
    struct addrinfo hints, *res = NULL;
    int ok = 0;
    uint32_t ip = 0;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(d->host, NULL, &hints, &res) == 0 && res) {
        const struct addrinfo *a;
        for (a = res; a; a = a->ai_next)
            if (a->ai_family == AF_INET && a->ai_addrlen >= sizeof(struct sockaddr_in)) {
                ip = ((const struct sockaddr_in *)a->ai_addr)->sin_addr.s_addr;
                ok = ip != 0;
                break;
            }
        freeaddrinfo(res);
    }
    LightLock_Lock(&d->lock);
    d->ok = ok;
    d->ip = ip;
    d->done = 1;
    int gone = d->abandoned;
    LightLock_Unlock(&d->lock);
    if (gone) dns_free(d);
    __atomic_sub_fetch(&s_threads, 1, __ATOMIC_SEQ_CST);
}

NetDns *netdns_start(const char *host)
{
    NetDns *d = (NetDns *)calloc(1, sizeof *d);
    s32 prio = 0x30;
    if (!d) return NULL;
    strncpy(d->host, host, sizeof d->host - 1);
    LightLock_Init(&d->lock);
    d->startMs = osGetTime();
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    prio += 0x10;
    if (prio > 0x3F) prio = 0x3F;
    __atomic_add_fetch(&s_threads, 1, __ATOMIC_SEQ_CST);
    if (!threadCreate(dns_thread, d, DNS_STACK, (int)prio, -2, true)) {
        __atomic_sub_fetch(&s_threads, 1, __ATOMIC_SEQ_CST);
        free(d);
        return NULL;
    }
    return d;
}

int netdns_poll(NetDns *d, uint32_t *ip, const char **err)
{
    int done, ok, r;
    LightLock_Lock(&d->lock);
    done = d->done;
    ok = d->ok;
    if (done) *ip = d->ip;
    LightLock_Unlock(&d->lock);
    if (done) {
        dns_free(d);
        if (ok) return 1;
        *err = "NAME LOOKUP FAILED";
        return -1;
    }
    if (osGetTime() - d->startMs < NETDNS_LIMIT_MS) return 0;
    // Time is up: hand the job to the thread (or take it back if it just finished).
    LightLock_Lock(&d->lock);
    if (d->done) {
        r = d->ok ? 1 : -1;
        if (r == 1) *ip = d->ip;
        LightLock_Unlock(&d->lock);
        dns_free(d);
        if (r < 0) *err = "NAME LOOKUP FAILED";
        return r;
    }
    d->abandoned = 1;
    LightLock_Unlock(&d->lock);
    *err = "NAME LOOKUP TIMED OUT";
    return -1;
}

void netdns_cancel(NetDns *d)
{
    int done;
    LightLock_Lock(&d->lock);
    done = d->done;
    if (!done) d->abandoned = 1;
    LightLock_Unlock(&d->lock);
    if (done) dns_free(d);
}

int netdns_threads(void) { return __atomic_load_n(&s_threads, __ATOMIC_SEQ_CST); }
