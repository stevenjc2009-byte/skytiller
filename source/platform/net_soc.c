// net_soc.c - see net_soc.h
#include "net_soc.h"

#include <3ds.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "net/net_proto.h"
#include "net_soc_dns.h"
#include "net_uds.h"
#include "soc_share.h"

#define WIFI_CHECK_MS 1000
#define RECV_SKIP 4                 // datagrams from strangers skipped per recv call

static struct {
    int state;
    int fd;
    bool socUp, acUp, haveAddr, hooked;
    uint32_t wantSize;
    struct sockaddr_in addr;
    char host[64];
    NetDns *dns;
    uint64_t lastWifi;
    uint32_t refused;
    aptHookCookie cookie;
    char err[64];
} S = { .fd = -1, .wantSize = NETSOC_BUF_DEFAULT };

static void set_err(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void set_err(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(S.err, sizeof S.err, fmt, ap);
    va_end(ap);
}

// Wi-Fi up? An unreadable status (service missing, emulator) counts as up: socInit decides then.
static bool wifi_ok(void)
{
    u32 st = 0;
    if (!S.acUp) S.acUp = R_SUCCEEDED(acInit());
    if (!S.acUp) return true;
    if (R_FAILED(ACU_GetWifiStatus(&st))) return true;
    return st != 0;
}

static int soc_up(void)
{
    Result rc;
    if (S.socUp) return 0;
    rc = socshare_get(S.wantSize);
    if (rc != 0) {
        if (rc == SOCSHARE_NOMEM) set_err("OUT OF MEMORY FOR NETWORK");
        else if (!wifi_ok()) set_err("WI-FI IS OFF");
        else set_err("CANNOT START NETWORK %08lX", (unsigned long)rc);
        return -1;
    }
    S.socUp = true;
    return 0;
}

static void sock_close(void)
{
    if (S.fd >= 0) close(S.fd);
    S.fd = -1;
}

// Close the soc service when nothing needs it (a lookup thread may still be inside it).
static void soc_down(void)
{
    if (!S.socUp || S.fd >= 0 || S.dns || netdns_threads() > 0) return;
    socshare_put();
    S.socUp = false;
}

static int sock_open(void)
{
    int fl;
    S.fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (S.fd < 0) { set_err("SOCKET ERROR %d", errno); return -1; }
    fl = fcntl(S.fd, F_GETFL, 0);
    if (fl < 0 || fcntl(S.fd, F_SETFL, fl | O_NONBLOCK) < 0) {
        set_err("SOCKET MODE ERROR %d", errno);
        sock_close();
        return -1;
    }
    return 0;
}

// Error of the last failed call: SO_ERROR first (the soc service reports there), else errno.
static int sock_errno(void)
{
    int e = 0;
    socklen_t l = sizeof e;
    int saved = errno;
    if (S.fd >= 0 && getsockopt(S.fd, SOL_SOCKET, SO_ERROR, &e, &l) != 0) e = 0;
    return e ? e : saved;
}

static int start_lookup(void)
{
    S.dns = netdns_start(S.host);
    if (!S.dns) { set_err("CANNOT START NAME LOOKUP"); return -1; }
    S.state = NETSOC_RESOLVING;
    return 0;
}

// Bring the link up from what is kept (address or host name). Used by open and by recovery.
static int bring_up(void)
{
    if (soc_up() < 0) return -1;
    if (!S.haveAddr) return start_lookup();
    if (sock_open() < 0) { soc_down(); return -1; }
    S.state = NETSOC_OPEN;
    S.err[0] = 0;
    return 0;
}

// Drop the socket and the soc service but keep address, host and state LOST.
static void pause_link(const char *why)
{
    if (S.dns) { netdns_cancel(S.dns); S.dns = NULL; }
    sock_close();
    soc_down();
    S.state = NETSOC_LOST;
    S.lastWifi = 0;
    set_err("%s", why);
}

static void apt_cb(APT_HookType hook, void *param)
{
    (void)param;
    if (S.state == NETSOC_CLOSED || S.state == NETSOC_FAILED) return;
    // Sleep / HOME: close everything; netsoc_state() re-opens by itself once running again.
    if (hook == APTHOOK_ONSUSPEND || hook == APTHOOK_ONSLEEP) pause_link("PAUSED");
    else if (hook == APTHOOK_ONRESTORE || hook == APTHOOK_ONWAKEUP) S.lastWifi = 0;
}

void netsoc_set_buffer(uint32_t bytes)
{
    if (bytes < 0x10000) bytes = 0x10000;
    S.wantSize = (bytes + 0xFFF) & ~0xFFFu;
}

uint32_t netsoc_buffer(void) { return S.socUp ? socshare_size() : 0; }

// Everything down, error text and state untouched (open uses it to fail with the reason kept).
static void teardown(void)
{
    if (S.dns) { netdns_cancel(S.dns); S.dns = NULL; }
    sock_close();
    soc_down();
    if (S.hooked) { aptUnhook(&S.cookie); S.hooked = false; }
    if (S.acUp && !S.socUp) { acExit(); S.acUp = false; }
}

static int fail_open(void)
{
    teardown();
    S.state = NETSOC_FAILED;
    return -1;
}

int netsoc_open(const char *hostport)
{
    const char *colon;
    size_t hl;
    long pn = NET_PORT;
    netsoc_close();
    if (netuds_active()) { set_err("LOCAL WIRELESS IS ACTIVE"); return fail_open(); }
    if (!hostport || !*hostport) { set_err("NO SERVER ADDRESS"); return fail_open(); }
    colon = strrchr(hostport, ':');
    hl = colon ? (size_t)(colon - hostport) : strlen(hostport);
    if (hl == 0 || hl >= sizeof S.host) { set_err("BAD SERVER ADDRESS"); return fail_open(); }
    memcpy(S.host, hostport, hl);
    S.host[hl] = 0;
    if (strchr(S.host, ':')) { set_err("IPV6 IS NOT SUPPORTED"); return fail_open(); }
    if (colon) {
        pn = strtol(colon + 1, NULL, 10);
        if (pn < 1 || pn > 65535) { set_err("BAD SERVER PORT"); return fail_open(); }
    }
    memset(&S.addr, 0, sizeof S.addr);
    S.addr.sin_family = AF_INET;
    S.addr.sin_port = htons((uint16_t)pn);
    S.haveAddr = inet_aton(S.host, &S.addr.sin_addr) != 0;
    if (!wifi_ok()) { set_err("WI-FI IS OFF"); return fail_open(); }
    aptHook(&S.cookie, apt_cb, NULL);
    S.hooked = true;
    S.lastWifi = osGetTime();
    if (bring_up() < 0) return fail_open();
    return 0;
}

int netsoc_state(void)
{
    uint64_t now = osGetTime();
    if (S.state == NETSOC_RESOLVING && S.dns) {
        uint32_t ip = 0;
        const char *why = "";
        int r = netdns_poll(S.dns, &ip, &why);
        if (r != 0) {
            S.dns = NULL;
            if (r > 0) {
                S.addr.sin_addr.s_addr = ip;
                S.haveAddr = true;
                if (sock_open() < 0) { fail_open(); }
                else { S.state = NETSOC_OPEN; S.err[0] = 0; }
            } else {
                set_err("%s", why);
                fail_open();
            }
        }
    } else if ((S.state == NETSOC_OPEN || S.state == NETSOC_RESOLVING) && now - S.lastWifi >= WIFI_CHECK_MS) {
        S.lastWifi = now;
        if (!wifi_ok()) pause_link("WI-FI CONNECTION LOST");
    } else if (S.state == NETSOC_LOST && now - S.lastWifi >= WIFI_CHECK_MS) {
        S.lastWifi = now;
        if (wifi_ok() && bring_up() < 0) {      // not up yet (radio still waking): try again later
            S.state = NETSOC_LOST;
        }
    } else if (S.state == NETSOC_CLOSED || S.state == NETSOC_FAILED) {
        soc_down();                              // a lookup thread that outlived its owner has ended
        if (!S.socUp && S.acUp) { acExit(); S.acUp = false; }
    }
    return S.state;
}

const char *netsoc_error(void) { return S.err; }

// A hard send / receive error: Wi-Fi gone means LOST (and recovery), anything else is reported.
static void hard_error(const char *what)
{
    int e = sock_errno();
    if (!wifi_ok()) pause_link("WI-FI CONNECTION LOST");
    else set_err("%s FAILED: %s", what, strerror(e));
}

int netsoc_send(const void *data, size_t n)
{
    ssize_t r;
    if (S.state != NETSOC_OPEN || S.fd < 0 || n == 0 || n > NET_MTU) return S.state == NETSOC_OPEN ? -1 : 1;
    r = sendto(S.fd, data, n, 0, (const struct sockaddr *)&S.addr, sizeof S.addr);
    if (r == (ssize_t)n) return 0;
    if (r < 0 && (errno == EWOULDBLOCK || errno == EAGAIN || errno == ENOBUFS || errno == ENOMEM)) return 1;
    hard_error("SEND");
    return -1;
}

int netsoc_recv(void *buf, size_t cap)
{
    int tries;
    if (S.state != NETSOC_OPEN || S.fd < 0) return -1;
    for (tries = 0; tries < RECV_SKIP; tries++) {
        struct sockaddr_in from;
        socklen_t fl = sizeof from;
        ssize_t r = recvfrom(S.fd, buf, cap, 0, (struct sockaddr *)&from, &fl);
        if (r > 0) {
            if (from.sin_addr.s_addr == S.addr.sin_addr.s_addr && from.sin_port == S.addr.sin_port)
                return (int)r;
            continue;                            // not the server: ignore
        }
        if (r == 0 || errno == EWOULDBLOCK || errno == EAGAIN) return 0;
        if (errno == ECONNRESET || errno == ECONNREFUSED) { S.refused++; return 0; }
        hard_error("RECEIVE");
        return -1;
    }
    return 0;
}

void netsoc_close(void)
{
    teardown();
    S.state = NETSOC_CLOSED;
    S.err[0] = 0;
    S.haveAddr = false;
}

bool netsoc_active(void) { return S.state == NETSOC_RESOLVING || S.state == NETSOC_OPEN || S.state == NETSOC_LOST || S.socUp; }

uint32_t netsoc_refused(void) { return S.refused; }
