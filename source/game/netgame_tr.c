// netgame_tr.c - the wireless under the session: which socket / network the datagrams use, reopening it,
// finding the local game again after sleep or HOME, the relay pump of a hosting 3DS.
#include <3ds.h>
#include <string.h>
#include "game/netgame_int.h"
#include "platform/log.h"
#include "platform/net_soc.h"
#include "platform/net_uds.h"

#define PUMP_MAX 64             // datagrams taken per frame and side
#define SOC_RETRY_MS 3000
#define LOCAL_RETRY_MS 3000

// Milliseconds since the first call, not the clock's own low 32 bits: those start anywhere, and netsync
// compares "now minus a start value" as signed (its first HELLO would wait up to 24 days at random).
uint32_t ng_now(void) {
    static uint64_t base;
    uint64_t t = osGetTime();
    if (!base) base = t;
    return (uint32_t)(t - base);
}

void ngtr_client_send(void *user, const void *data, size_t n) {
    (void)user;
    if (g_ng.mode == NG_SERVER) netsoc_send(data, n);
    else if (g_ng.mode == NG_HOST || g_ng.mode == NG_GUEST) netuds_send(data, n);
}

int ngtr_open_server(void) {
    int rc = netsoc_open(g_ng.hostport);
    g_ng.refusedBase = netsoc_refused();
    if (rc < 0) log_printf("netgame: open failed: %s", netsoc_error());
    return rc;
}

void ngtr_close(void) {
    if (netsoc_active()) netsoc_close();
    if (netuds_active()) netuds_close();
}

// Local play after the network ended (sleep, HOME, signal): the host makes it again, the guest scans
// for the game by name and joins it. The relay keeps the slots, so the same name + id gets its crafts back.
static void local_recover(uint32_t now) {
    int st = netuds_state();
    if (st == NETUDS_HOST || st == NETUDS_CLIENT) { g_ng.recover = 0; return; }
    if (g_ng.recover == 0) {
        if (st != NETUDS_ENDED) return;
        g_ng.recover = 1;
        g_ng.retryMs = now - LOCAL_RETRY_MS;
        log_printf("netgame: local network ended: %s", netuds_error());
    }
    if (g_ng.recover == 1) {
        if (ng_since(now, g_ng.retryMs) < LOCAL_RETRY_MS) return;
        g_ng.retryMs = now;
        netuds_leave();
        if (g_ng.mode == NG_HOST) g_ng.recover = netuds_host(g_ng.name, "") == 0 ? 2 : 1;
        else g_ng.recover = netuds_scan() == 0 ? 2 : 1;
    } else if (g_ng.recover == 2) {
        if (st == NETUDS_CREATING || st == NETUDS_SCANNING) return;
        if (g_ng.mode == NG_GUEST && st == NETUDS_IDLE) {
            int i, n = netuds_scan_count();
            for (i = 0; i < n; i++) {
                NetUdsGame g;
                if (netuds_scan_get(i, &g) == 0 && g.compatible && strcmp(g.name, g_ng.peerName) == 0 &&
                    netuds_join(i, "") == 0) { g_ng.recover = 3; return; }
            }
        }
        g_ng.recover = 1;
    } else if (g_ng.recover == 3) {
        if (st != NETUDS_JOINING) g_ng.recover = 1;
    }
}

void ngtr_drive(uint32_t now) {
    if (g_ng.mode == NG_SERVER) {
        int st = netsoc_state();
        if ((st == NETSOC_CLOSED || st == NETSOC_FAILED) && ng_since(now, g_ng.retryMs) >= SOC_RETRY_MS) {
            g_ng.retryMs = now;
            ngtr_open_server();
        }
    } else if (g_ng.mode == NG_HOST || g_ng.mode == NG_GUEST) {
        local_recover(now);
    }
}

void ngtr_pump_in(uint32_t now) {
    static uint8_t buf[NET_MTU + 64];
    int i, n;
    if (g_ng.relay) {                       // the hosting 3DS is the relay too
        uint64_t addr = 0;
        for (i = 0; i < PUMP_MAX; i++) {
            n = netuds_relay_recv(buf, sizeof buf, &addr);
            if (n <= 0) break;
            relay_take(g_ng.relay, addr, buf, (size_t)n, now);
        }
        relay_step(g_ng.relay, now);
    }
    if (!g_ng.sync) return;
    for (i = 0; i < PUMP_MAX; i++) {
        n = g_ng.mode == NG_SERVER ? netsoc_recv(buf, sizeof buf) : netuds_recv(buf, sizeof buf);
        if (n <= 0) break;
        netsync_take(g_ng.sync, buf, (size_t)n, now);
    }
}
