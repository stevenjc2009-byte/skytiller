// net_uds.c - see net_uds.h
#include "net_uds.h"

#include <3ds.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net_soc.h"
#include "updater.h"

#define UDS_ID 0x534B5931u              // wlancommID "SKY1": ours alone
#define UDS_CHANNEL 1                   // data channel
#define UDS_SHARED 0x3000               // shared memory (the size libctru's own example runs with)
#define UDS_RECVBUF UDS_DEFAULT_RECVBUFSIZE
#define UDS_SCANBUF 0x4000
#define UDS_POLL_MS 250
#define UDS_LEAVE_WAIT_MS 6000          // netuds_leave waits this long for a running operation
#define APPDATA_MAGIC 0x53              // "S"

_Static_assert(NET_MTU <= UDS_DATAFRAME_MAXSIZE, "NET_MTU must fit one UDS data frame");

enum { OP_NONE = 0, OP_SCAN, OP_CREATE, OP_JOIN };

typedef struct { uint8_t magic, version; char name[NET_NAME_LEN]; } AppData;   // 14 bytes

static struct {
    int state, op;
    int opDone;                         // worker -> main (atomic)
    uint32_t opRc;
    Thread thread;
    bool ndmu, hooked, bound;
    udsBindContext ctx;
    aptHookCookie cookie;
    uint32_t rc[NETUDS_RC_COUNT];
    char err[80];
    char pass[40];
    char name[NET_NAME_LEN];
    int joinIdx;
    udsNetworkStruct found[NETUDS_MAX_GAMES];   // the published scan result: main thread reads, written under s_gameLock
    NetUdsGame games[NETUDS_MAX_GAMES];
    udsNetworkStruct scanFound[NETUDS_MAX_GAMES];   // the scan worker's private copy, published when the scan ends
    NetUdsGame scanGames[NETUDS_MAX_GAMES];
    int nGames, peers, relayTurn;
    uint64_t lastPoll;
    bool pollNow;
    NetLocal *local;
    uint8_t scratch[UDS_DATAFRAME_MAXSIZE];
} S;
// Guards S.found / S.games / S.nGames: the scan worker publishes a finished list while the main thread
// (lobby, netgame, netprobe) may be reading it. The worker builds in S.scanGames / S.scanFound alone.
static LightLock s_gameLock = 1;        // 1 = unlocked (libctru's LightLock_Init value)

static void set_err(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void set_err(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(S.err, sizeof S.err, fmt, ap);
    va_end(ap);
}

static void make_pass(const char *code)
{
    snprintf(S.pass, sizeof S.pass, "skytiller-%.11s", code ? code : "");
}

// ---- worker thread: the calls that take a second or more ----
static void op_scan(void)
{
    udsNetworkScanInfo *nets = NULL;
    size_t total = 0, i;
    int n = 0;
    void *buf = malloc(UDS_SCANBUF);
    if (!buf) { S.opRc = 0xFFFFFFFFu; return; }
    S.opRc = udsScanBeacons(buf, UDS_SCANBUF, &nets, &total, UDS_ID, 0, NULL, false);
    if (R_SUCCEEDED(S.opRc))
        for (i = 0; i < total && n < NETUDS_MAX_GAMES; i++) {
            AppData ad;
            size_t sz = 0;
            NetUdsGame *g = &S.scanGames[n];
            memset(&ad, 0, sizeof ad);
            if (R_FAILED(udsGetNetworkStructApplicationData(&nets[i].network, &ad, sizeof ad, &sz))) continue;
            if (sz < sizeof ad || ad.magic != APPDATA_MAGIC) continue;     // not ours
            memset(g, 0, sizeof *g);
            memcpy(g->name, ad.name, NET_NAME_LEN - 1);
            g->version = ad.version;
            g->compatible = ad.version == NET_PROTO_VER;
            g->nodes = nets[i].network.total_nodes;
            g->maxNodes = nets[i].network.max_nodes;
            S.scanFound[n++] = nets[i].network;
        }
    free(nets);   // udsScanBeacons malloc'd the list (uds.h); every scan leaked it
    free(buf);
    LightLock_Lock(&s_gameLock);        // publish in one step: a reader sees the old list or the new one, never a mix
    memcpy(S.games, S.scanGames, sizeof S.games);
    memcpy(S.found, S.scanFound, sizeof S.found);
    S.nGames = n;
    LightLock_Unlock(&s_gameLock);
}

static void op_create(void)
{
    udsNetworkStruct ns;
    AppData ad;
    udsGenerateDefaultNetworkStruct(&ns, UDS_ID, 0, NET_PLAYERS);
    S.opRc = udsCreateNetwork(&ns, S.pass, strlen(S.pass) + 1, &S.ctx, UDS_CHANNEL, UDS_RECVBUF);
    if (R_FAILED(S.opRc)) return;
    S.bound = true;
    memset(&ad, 0, sizeof ad);
    ad.magic = APPDATA_MAGIC;
    ad.version = NET_PROTO_VER;
    memcpy(ad.name, S.name, NET_NAME_LEN - 1);
    S.opRc = udsSetApplicationData(&ad, sizeof ad);
    if (R_FAILED(S.opRc)) { udsDestroyNetwork(); udsUnbind(&S.ctx); S.bound = false; }
}

static void op_join(void)
{
    S.opRc = udsConnectNetwork(&S.found[S.joinIdx], S.pass, strlen(S.pass) + 1, &S.ctx,
                               UDS_BROADCAST_NETWORKNODEID, UDSCONTYPE_Client, UDS_CHANNEL, UDS_RECVBUF);
    if (R_SUCCEEDED(S.opRc)) S.bound = true;
}

static void worker(void *arg)
{
    (void)arg;
    if (S.op == OP_SCAN) op_scan();
    else if (S.op == OP_CREATE) op_create();
    else if (S.op == OP_JOIN) op_join();
    __atomic_store_n(&S.opDone, 1, __ATOMIC_SEQ_CST);
}

static int start_op(int op, int busyState)
{
    s32 prio = 0x30;
    if (S.state != NETUDS_IDLE) return -1;
    S.op = op;
    S.opDone = 0;
    S.err[0] = 0;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    prio += 8;
    if (prio > 0x3F) prio = 0x3F;
    S.thread = threadCreate(worker, NULL, 0x4000, (int)prio, -2, false);
    if (!S.thread) { set_err("CANNOT START LOCAL WIRELESS THREAD"); return -1; }
    S.state = busyState;
    return 0;
}

static void join_worker(void)
{
    if (!S.thread) return;
    threadJoin(S.thread, U64_MAX);
    threadFree(S.thread);
    S.thread = NULL;
}

// ---- leaving ----
static void release_network(int wasState)
{
    if (wasState == NETUDS_HOST) udsDestroyNetwork();
    else if (wasState == NETUDS_CLIENT) udsDisconnectNetwork();
    if (S.bound) udsUnbind(&S.ctx);
    S.bound = false;
    if (S.local) { netlocal_free(S.local); S.local = NULL; }
    S.peers = 0;
}

static void ended(const char *why)
{
    release_network(S.state);
    set_err("%s", why);
    S.state = NETUDS_ENDED;
}

void netuds_leave(void)
{
    int was;
    if (S.state == NETUDS_OFF) return;
    was = S.state;
    if (S.thread) {                     // a scan / create / join still runs: it is bounded, wait for it
        uint64_t t = osGetTime();
        while (!__atomic_load_n(&S.opDone, __ATOMIC_SEQ_CST) && osGetTime() - t < UDS_LEAVE_WAIT_MS)
            svcSleepThread(5000000LL);
        join_worker();
        was = S.op == OP_CREATE ? NETUDS_HOST : S.op == OP_JOIN ? NETUDS_CLIENT : NETUDS_IDLE;
        S.op = OP_NONE;
    }
    release_network(was);
    S.state = NETUDS_IDLE;
}

static void apt_cb(APT_HookType hook, void *param)
{
    (void)param;
    if (hook == APTHOOK_ONEXIT) netuds_close();
    // Sleep / HOME / lid: the radio drops the network. Look at once on return.
    else if (hook == APTHOOK_ONRESTORE || hook == APTHOOK_ONWAKEUP) S.pollNow = true;
}

void netuds_close(void)
{
    if (S.state == NETUDS_OFF) return;
    netuds_leave();
    udsExit();
    if (S.ndmu) { NDMU_UnlockState(); NDMU_LeaveExclusiveState(); ndmuExit(); S.ndmu = false; }
    if (S.hooked) { aptUnhook(&S.cookie); S.hooked = false; }
    S.state = NETUDS_OFF;
}

int netuds_init(void)
{
    Result rc;
    if (S.state != NETUDS_OFF) return 0;
    S.err[0] = 0;
    if (netsoc_active()) { set_err("WI-FI PLAY IS ACTIVE"); return -1; }
    if (updater_busy()) {               // one radio: end the update check, the next try gets through
        updater_cancel();
        set_err("UPDATE CHECK IS ENDING - TRY AGAIN");
        return -1;
    }
    rc = udsInit(UDS_SHARED, NULL);
    S.rc[NETUDS_RC_INIT] = (uint32_t)rc;
    if (R_FAILED(rc)) {
        set_err("LOCAL WIRELESS NOT AVAILABLE (%08lX). WI-FI SWITCH OFF?", (unsigned long)rc);
        return -1;
    }
    // Keep the system's background Wi-Fi daemons (SpotPass / StreetPass) off the radio. Optional.
    if (R_SUCCEEDED(ndmuInit())) {
        S.ndmu = R_SUCCEEDED(NDMU_EnterExclusiveState(NDM_EXCLUSIVE_STATE_LOCAL_COMMUNICATIONS));
        if (S.ndmu) NDMU_LockState(); else ndmuExit();
    }
    aptHook(&S.cookie, apt_cb, NULL);
    S.hooked = true;
    S.state = NETUDS_IDLE;
    return 0;
}

bool netuds_active(void) { return S.state != NETUDS_OFF; }

const char *netuds_error(void) { return S.err; }

uint32_t netuds_rc(int which) { return (which >= 0 && which < NETUDS_RC_COUNT) ? S.rc[which] : 0; }

// ---- starting things ----
int netuds_scan(void)
{
    if (netuds_init() < 0 || S.state != NETUDS_IDLE) return -1;
    LightLock_Lock(&s_gameLock);        // the list of the last scan is gone while the new one runs, as before
    S.nGames = 0;
    LightLock_Unlock(&s_gameLock);
    return start_op(OP_SCAN, NETUDS_SCANNING);
}

int netuds_scan_count(void)
{
    int n;
    LightLock_Lock(&s_gameLock);
    n = S.nGames;
    LightLock_Unlock(&s_gameLock);
    return n;
}

int netuds_scan_get(int i, NetUdsGame *out)
{
    int rc = -1;
    LightLock_Lock(&s_gameLock);
    if (i >= 0 && i < S.nGames) { *out = S.games[i]; rc = 0; }
    LightLock_Unlock(&s_gameLock);
    return rc;
}

int netuds_host(const char *name, const char *code)
{
    if (netuds_init() < 0 || S.state != NETUDS_IDLE) return -1;
    memset(S.name, 0, sizeof S.name);
    snprintf(S.name, sizeof S.name, "%s", name ? name : "");
    make_pass(code);
    return start_op(OP_CREATE, NETUDS_CREATING);
}

int netuds_join(int gameIndex, const char *code)
{
    NetUdsGame g;
    if (netuds_init() < 0 || S.state != NETUDS_IDLE) return -1;
    if (netuds_scan_get(gameIndex, &g) < 0) { set_err("NO SUCH GAME"); return -1; }
    if (!g.compatible) { set_err("THAT GAME IS A DIFFERENT VERSION"); return -1; }
    S.joinIdx = gameIndex;
    make_pass(code);
    return start_op(OP_JOIN, NETUDS_JOINING);
}

// ---- every frame ----
static void op_finished(void)
{
    uint32_t rc = S.opRc;
    int op = S.op;
    join_worker();
    S.op = OP_NONE;
    S.rc[op == OP_SCAN ? NETUDS_RC_SCAN : op == OP_CREATE ? NETUDS_RC_CREATE : NETUDS_RC_JOIN] = rc;
    if (R_FAILED((Result)rc)) {
        if (op == OP_SCAN) set_err("SCAN FAILED (%08lX)", (unsigned long)rc);
        else if (op == OP_CREATE) set_err("CANNOT START LOCAL GAME (%08lX)", (unsigned long)rc);
        else set_err("CANNOT JOIN: WRONG CODE OR OUT OF RANGE (%08lX)", (unsigned long)rc);
        S.state = NETUDS_IDLE;
        return;
    }
    if (op == OP_SCAN) { S.state = NETUDS_IDLE; return; }
    S.lastPoll = osGetTime();
    if (op == OP_CREATE) {
        S.local = netlocal_new();
        S.state = NETUDS_HOST;
        if (!S.local) ended("OUT OF MEMORY");
    } else {
        S.peers = 1;
        S.state = NETUDS_CLIENT;
    }
}

static void poll_status(void)
{
    udsConnectionStatus cs;
    int i, n = 0;
    S.lastPoll = osGetTime();
    S.pollNow = false;
    if (R_FAILED(udsGetConnectionStatus(&cs))) { ended("LOCAL WIRELESS LOST"); return; }
    if (!(cs.node_bitmask & 1)) {       // bit 0 = node 1 = the host
        ended(S.state == NETUDS_HOST ? "LOCAL WIRELESS ENDED (SLEEP OR HOME?)"
                                     : "THE HOST LEFT OR THE SIGNAL WAS LOST");
        return;
    }
    if (S.state != NETUDS_HOST) return;
    for (i = 1; i < 16; i++) if (cs.node_bitmask & (1u << i)) n++;
    S.peers = n;
}

int netuds_state(void)
{
    if (S.thread && __atomic_load_n(&S.opDone, __ATOMIC_SEQ_CST)) op_finished();
    else if ((S.state == NETUDS_HOST || S.state == NETUDS_CLIENT) &&
             (S.pollNow || osGetTime() - S.lastPoll >= UDS_POLL_MS)) poll_status();
    return S.state;
}

int netuds_peers(void) { return S.peers; }

// ---- datagrams ----
static int radio_send(uint16_t node, const void *data, size_t n)
{
    Result rc;
    if (n == 0 || n > NET_MTU) return -1;
    rc = udsSendTo(node, UDS_CHANNEL, UDS_SENDFLAG_Default, data, n);
    if (R_SUCCEEDED(rc)) return 0;
    return UDS_CHECK_SENDTO_FATALERROR(rc) ? -1 : 1;      // 0xC86113F0: not sent, not an error
}

static int radio_recv(void *buf, size_t cap, uint16_t *src)
{
    size_t got = 0;
    if (R_FAILED(udsPullPacket(&S.ctx, S.scratch, sizeof S.scratch, &got, src))) return -1;
    if (got == 0) return 0;
    if (got > cap) got = cap;
    memcpy(buf, S.scratch, got);
    return (int)got;
}

int netuds_send(const void *data, size_t n)
{
    if (S.state == NETUDS_HOST) return S.local ? netlocal_send(S.local, NETLOCAL_CLIENT, data, n) : -1;
    if (S.state == NETUDS_CLIENT) return radio_send(UDS_HOST_NETWORKNODEID, data, n);
    return -1;
}

int netuds_recv(void *buf, size_t cap)
{
    uint16_t src = 0;
    int r, tries;
    if (S.state == NETUDS_HOST) return S.local ? netlocal_recv(S.local, NETLOCAL_CLIENT, buf, cap) : -1;
    if (S.state != NETUDS_CLIENT) return -1;
    for (tries = 0; tries < 4; tries++) {
        r = radio_recv(buf, cap, &src);
        if (r <= 0 || src == UDS_HOST_NETWORKNODEID) return r;
    }
    return 0;
}

int netuds_relay_send(uint64_t addr, const void *data, size_t n)
{
    if (S.state != NETUDS_HOST || !S.local) return -1;
    if (addr == UDS_HOST_NETWORKNODEID) return netlocal_send(S.local, NETLOCAL_RELAY, data, n);
    if (addr < 2 || addr > 16) return -1;
    return radio_send((uint16_t)addr, data, n);
}

int netuds_relay_recv(void *buf, size_t cap, uint64_t *addr)
{
    uint16_t src = 0;
    int r, k, first;
    if (S.state != NETUDS_HOST || !S.local) return -1;
    first = S.relayTurn ^= 1;           // alternate who goes first so neither starves
    for (k = 0; k < 2; k++) {
        if ((k ^ first) == 0) {
            r = netlocal_recv(S.local, NETLOCAL_RELAY, buf, cap);
            if (r > 0) { *addr = UDS_HOST_NETWORKNODEID; return r; }
        } else {
            r = radio_recv(buf, cap, &src);
            if (r > 0) { *addr = src; return r; }
            if (r < 0) return -1;
        }
    }
    return 0;
}
