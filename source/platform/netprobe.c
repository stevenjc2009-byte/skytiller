// netprobe.c - see netprobe.h
#include "netprobe.h"

#ifdef AUTOTEST

#include <3ds.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../gfx/gfx.h"
#include "autotest.h"
#include "log.h"
#include "net/net_proto.h"
#include "net_soc.h"
#include "net_uds.h"
#include "timing.h"

#define PROBE_DGRAMS 50
#define PROBE_PERIOD_MS 100             // 10 Hz
#define PROBE_SIZE NET_MTU
#define PROBE_TOTAL_MS 120000           // whole probe: abort after this
#define PROBE_MAGIC 0x4E505242u         // "NPRB"

typedef enum {
    ST_IDLE, ST_DNS, ST_OPEN, ST_UDP, ST_DRAIN, ST_SOCCLOSE, ST_UDSINIT, ST_SCAN, ST_HOST, ST_HOLD,
    ST_UDSCLOSE, ST_END, ST_COUNT
} Stage;

static const char *const k_stage[ST_COUNT] = {
    "idle", "lookup", "open", "udp", "drain", "soc-close", "uds-init", "uds-scan", "uds-host",
    "uds-hold", "uds-close", "end"
};

static struct {
    Stage st;
    bool running, dnsDone, udpStarted;
    char hostport[64], lookup[64];
    uint32_t sockKb;
    uint64_t t0, stageT;               // osGetTime ms: probe start, stage start
    uint64_t lastTick;                 // svcGetSystemTick at the previous probe frame
    double frameMax, stageMax;         // worst frame interval, ms
    float cpuMax;
    int sent, busy, sendErr, echo, dup, bad;
    double rttMin, rttMax, rttSum;
    uint64_t sendTick[PROBE_DGRAMS];
    uint8_t got[PROBE_DGRAMS];
    uint8_t pkt[PROBE_SIZE];
    char line1[48], line2[48], line3[48], line4[48];
} P;

static double ticks_ms(uint64_t t) { return (double)t * 1000.0 / (double)SYSCLOCK_ARM11; }

static void log_mem(const char *tag)
{
    struct mallinfo mi = mallinfo();
    log_printf("NETPROBE mem %s lin=%uK app=%uK heapUsed=%uK heapFree=%uK", tag,
               (unsigned)(linearSpaceFree() / 1024), (unsigned)(osGetMemRegionFree(MEMREGION_APPLICATION) / 1024),
               (unsigned)((unsigned)mi.uordblks / 1024), (unsigned)((unsigned)mi.fordblks / 1024));
}

static void next(Stage s)
{
    log_printf("NETPROBE stage %s done: max frame %.1f ms", k_stage[P.st], P.stageMax);
    P.st = s;
    P.stageT = osGetTime();
    P.stageMax = 0.0;
}

static uint64_t in_stage(void) { return osGetTime() - P.stageT; }

static void panel(const char *a, const char *b, const char *c, const char *d)
{
    snprintf(P.line1, sizeof P.line1, "%s", a);
    snprintf(P.line2, sizeof P.line2, "%s", b);
    snprintf(P.line3, sizeof P.line3, "%s", c);
    snprintf(P.line4, sizeof P.line4, "%s", d);
}

static void udp_stats(void)
{
    char a[48], b[48], c[48];
    snprintf(a, sizeof a, "SENT %d  ECHO %d  LOST %d", P.sent, P.echo, P.sent - P.echo);
    snprintf(b, sizeof b, "RTT MS MIN %.1f AVG %.1f MAX %.1f", P.echo ? P.rttMin : 0.0,
             P.echo ? P.rttSum / P.echo : 0.0, P.rttMax);
    snprintf(c, sizeof c, "BUSY %d ERR %d DUP %d BAD %d", P.busy, P.sendErr, P.dup, P.bad);
    panel("UDP ECHO", a, b, c);
}

static void take_echoes(void)
{
    uint8_t buf[NET_MTU];
    int n;
    while ((n = netsoc_recv(buf, sizeof buf)) > 0) {
        uint32_t magic, seq;
        uint64_t sent;
        if (n != PROBE_SIZE) { P.bad++; continue; }
        memcpy(&magic, buf, 4);
        memcpy(&seq, buf + 4, 4);
        memcpy(&sent, buf + 8, 8);
        if (magic != PROBE_MAGIC || seq >= PROBE_DGRAMS || sent != P.sendTick[seq]) { P.bad++; continue; }
        if (P.got[seq]) { P.dup++; continue; }
        P.got[seq] = 1;
        double ms = ticks_ms(svcGetSystemTick() - sent);
        if (P.echo == 0 || ms < P.rttMin) P.rttMin = ms;
        if (ms > P.rttMax) P.rttMax = ms;
        P.rttSum += ms;
        P.echo++;
    }
}

static void send_one(void)
{
    uint32_t magic = PROBE_MAGIC, seq = (uint32_t)P.sent;
    uint64_t t = svcGetSystemTick();
    int r;
    memset(P.pkt, (int)(seq & 0xFF), sizeof P.pkt);
    memcpy(P.pkt, &magic, 4);
    memcpy(P.pkt + 4, &seq, 4);
    memcpy(P.pkt + 8, &t, 8);
    P.sendTick[seq] = t;
    r = netsoc_send(P.pkt, PROBE_SIZE);
    if (r == 1) P.busy++;
    else if (r < 0) P.sendErr++;
    P.sent++;
}

static void abort_probe(const char *why)
{
    log_printf("NETPROBE ABORT %s", why);
    netsoc_close();
    netuds_close();
    P.st = ST_END;
}

static void step(void)
{
    char a[48], b[48];
    int s;
    if (osGetTime() - P.t0 > PROBE_TOTAL_MS) { abort_probe("time limit"); return; }
    switch (P.st) {
    case ST_DNS:
        if (!P.dnsDone) {
            s = netsoc_state();
            if (s == NETSOC_RESOLVING && in_stage() < 15000) break;
            if (s == NETSOC_OPEN)
                log_printf("NETPROBE lookup %s ok after %llu ms", P.lookup, (unsigned long long)in_stage());
            else
                log_printf("NETPROBE lookup %s NOT ok (state %d) after %llu ms: %s", P.lookup, s,
                           (unsigned long long)in_stage(), netsoc_error());
            snprintf(a, sizeof a, "LOOKUP %s", s == NETSOC_OPEN ? "OK" : "FAILED");
            snprintf(b, sizeof b, "%llu MS", (unsigned long long)in_stage());
            panel("NAME LOOKUP", a, b, netsoc_error());
            P.dnsDone = true;
            netsoc_close();
        }
        netsoc_state();                 // housekeeping: closes soc once the lookup thread has ended
        if (!netsoc_active() || in_stage() > 27000) next(ST_OPEN);
        break;
    case ST_OPEN:
        if (P.sockKb) netsoc_set_buffer(P.sockKb * 1024u);
        if (netsoc_open(P.hostport) < 0) {
            log_printf("NETPROBE open FAILED: %s", netsoc_error());
            panel("OPEN FAILED", netsoc_error(), "", "");
            next(ST_UDSINIT);
            break;
        }
        P.st = ST_UDP;
        P.stageT = osGetTime();
        P.stageMax = 0.0;
        log_printf("NETPROBE open started (state %d)", netsoc_state());
        break;
    case ST_UDP:
        s = netsoc_state();
        if (s == NETSOC_RESOLVING) { if (in_stage() > 15000) { abort_probe("open stuck"); } break; }
        if (s != NETSOC_OPEN) {
            log_printf("NETPROBE udp state %d: %s", s, netsoc_error());
            next(ST_DRAIN);
            break;
        }
        if (!P.udpStarted) {
            P.udpStarted = true;
            log_printf("NETPROBE open ok after %llu ms, buffer %uK", (unsigned long long)in_stage(),
                       (unsigned)(netsoc_buffer() / 1024));
            log_mem("soc-up");
            P.stageT = osGetTime();         // the 50 datagrams are timed from here
        }
        take_echoes();
        while (P.sent < PROBE_DGRAMS && in_stage() >= (uint64_t)P.sent * PROBE_PERIOD_MS) send_one();
        udp_stats();
        if (P.sent >= PROBE_DGRAMS) next(ST_DRAIN);
        break;
    case ST_DRAIN:
        take_echoes();
        udp_stats();
        if (P.echo + P.dup >= P.sent || in_stage() > 2000 || netsoc_state() != NETSOC_OPEN) {
            log_printf("NETPROBE udp sent=%d echo=%d lost=%d busy=%d err=%d dup=%d bad=%d refused=%u", P.sent, P.echo,
                       P.sent - P.echo, P.busy, P.sendErr, P.dup, P.bad, (unsigned)netsoc_refused());
            log_printf("NETPROBE rtt min=%.1f avg=%.1f max=%.1f ms", P.echo ? P.rttMin : 0.0,
                       P.echo ? P.rttSum / P.echo : 0.0, P.rttMax);
            log_mem("soc-used");
            netsoc_close();
            next(ST_SOCCLOSE);
        }
        break;
    case ST_SOCCLOSE:
        netsoc_state();
        if (!netsoc_active() || in_stage() > 5000) {
            log_printf("NETPROBE soc closed %s", netsoc_active() ? "NOT (still active)" : "ok");
            log_mem("soc-closed");
            next(ST_UDSINIT);
        }
        break;
    case ST_UDSINIT:
        s = netuds_init();
        log_printf("NETPROBE uds init rc=%08lX %s", (unsigned long)netuds_rc(NETUDS_RC_INIT), s < 0 ? netuds_error() : "ok");
        snprintf(a, sizeof a, "UDS INIT %08lX", (unsigned long)netuds_rc(NETUDS_RC_INIT));
        panel("LOCAL WIRELESS", a, s < 0 ? netuds_error() : "INIT OK", "");
        if (s < 0) { next(ST_END); break; }
        log_mem("uds-init");
        if (netuds_scan() < 0) { log_printf("NETPROBE uds scan refused: %s", netuds_error()); next(ST_UDSCLOSE); break; }
        next(ST_SCAN);
        break;
    case ST_SCAN:
        if (netuds_state() == NETUDS_SCANNING && in_stage() < 40000) break;
        log_printf("NETPROBE uds scan rc=%08lX found=%d after %llu ms %s", (unsigned long)netuds_rc(NETUDS_RC_SCAN),
                   netuds_scan_count(), (unsigned long long)in_stage(), netuds_error());
        for (s = 0; s < netuds_scan_count(); s++) {
            NetUdsGame g;
            if (netuds_scan_get(s, &g) == 0)
                log_printf("NETPROBE  game %d name=%s ver=%d ok=%d nodes=%d/%d", s, g.name, g.version, g.compatible, g.nodes, g.maxNodes);
        }
        snprintf(a, sizeof a, "SCAN %08lX FOUND %d", (unsigned long)netuds_rc(NETUDS_RC_SCAN), netuds_scan_count());
        panel("LOCAL WIRELESS", a, netuds_error(), "");
        if (netuds_host("PROBE", "") < 0) { log_printf("NETPROBE uds host refused: %s", netuds_error()); next(ST_UDSCLOSE); break; }
        next(ST_HOST);
        break;
    case ST_HOST:
        s = netuds_state();
        if (s == NETUDS_CREATING && in_stage() < 40000) break;
        log_printf("NETPROBE uds create rc=%08lX state=%d after %llu ms %s", (unsigned long)netuds_rc(NETUDS_RC_CREATE), s,
                   (unsigned long long)in_stage(), netuds_error());
        snprintf(a, sizeof a, "CREATE %08lX", (unsigned long)netuds_rc(NETUDS_RC_CREATE));
        panel("LOCAL WIRELESS", a, s == NETUDS_HOST ? "NETWORK UP" : netuds_error(), "");
        if (s != NETUDS_HOST) { next(ST_UDSCLOSE); break; }
        log_mem("uds-host");
        {   // the host's own client reaches its relay through the memory queue
            uint8_t o[16] = "NPROBE", i2[16];
            uint64_t from = 0;
            int w = netuds_send(o, 7), r = netuds_relay_recv(i2, sizeof i2, &from);
            log_printf("NETPROBE local queue send=%d recv=%d addr=%llu", w, r, (unsigned long long)from);
        }
        next(ST_HOLD);
        break;
    case ST_HOLD:
        s = netuds_state();
        if (s != NETUDS_HOST || in_stage() > 3000) {
            log_printf("NETPROBE uds hold state=%d peers=%d %s", s, netuds_peers(), netuds_error());
            next(ST_UDSCLOSE);
        }
        break;
    case ST_UDSCLOSE:
        netuds_leave();
        netuds_close();
        log_mem("uds-closed");
        next(ST_END);
        break;
    default:
        break;
    }
}

void netprobe_frame(void)
{
    uint64_t now;
    if (!P.running) return;
    now = svcGetSystemTick();
    if (P.lastTick) {
        double ms = ticks_ms(now - P.lastTick);
        if (ms > P.frameMax) P.frameMax = ms;
        if (ms > P.stageMax) P.stageMax = ms;
    }
    P.lastTick = now;
    if (timing_cpu_ms_max() > P.cpuMax) P.cpuMax = timing_cpu_ms_max();
    if (P.st == ST_END) {
        log_printf("NETPROBE END frameMax=%.1f ms cpuMax=%.2f ms total %llu ms", P.frameMax, (double)P.cpuMax,
                   (unsigned long long)(osGetTime() - P.t0));
        P.running = false;
        return;
    }
    step();
}

static bool probe_busy(void) { return P.running; }

static bool probe_cmd(const char *text)
{
    char host[64] = "", lookup[64] = "localhost";
    unsigned kb = 0;
    if (strncasecmp(text, "netprobe ", 9) != 0) return false;
    if (sscanf(text + 9, "%63s %63s %u", host, lookup, &kb) < 1) { log_printf("NETPROBE needs HOST:PORT"); return true; }
    if (P.running) return true;
    memset(&P, 0, sizeof P);
    snprintf(P.hostport, sizeof P.hostport, "%s", host);
    {   // the lookup test uses the port of the echo server
        const char *c = strrchr(host, ':');
        snprintf(P.lookup, sizeof P.lookup, "%.40s%s%s", lookup, strchr(lookup, ':') ? "" : ":", strchr(lookup, ':') ? "" : (c ? c + 1 : "25581"));
    }
    P.sockKb = kb;
    P.t0 = P.stageT = osGetTime();
    P.running = true;
    log_printf("NETPROBE start %s lookup %s buffer %uK", P.hostport, P.lookup, kb ? kb : NETSOC_BUF_DEFAULT / 1024);
    log_mem("start");
    netsoc_open(P.lookup);              // a failure shows as state FAILED in the lookup stage
    P.st = ST_DNS;
    return true;
}

void netprobe_draw_bottom(void)
{
    if (!P.line1[0] && !P.running) return;
    draw_rect(8, 8, BOT_W - 16, 118, RGBA(0, 0, 0, 215));
    draw_rect_outline(8, 8, BOT_W - 16, 118, 1, RGB(120, 200, 255));
    font_drawf(16, 14, 1.0f, RGB(120, 200, 255), FONT_LEFT, "NETPROBE %s%s", k_stage[P.st], P.running ? "" : " (DONE)");
    font_draw(16, 34, 1.0f, COL_WHITE, FONT_LEFT, P.line1);
    font_draw(16, 50, 1.0f, COL_WHITE, FONT_LEFT, P.line2);
    font_draw(16, 66, 1.0f, COL_WHITE, FONT_LEFT, P.line3);
    font_draw(16, 82, 1.0f, COL_WHITE, FONT_LEFT, P.line4);
    font_drawf(16, 102, 1.0f, RGB(255, 220, 120), FONT_LEFT, "WORST FRAME %.1f MS  CPU %.1f", P.frameMax, (double)P.cpuMax);
}

__attribute__((constructor)) static void probe_hook(void)
{
    autotest_set_cmd_handler(probe_cmd);
    autotest_set_hold(probe_busy);
}

#endif
