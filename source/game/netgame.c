// netgame.c - the running multiplayer session (netgame.h): start, stop, the per-frame pump, the questions.
// The wireless under it is in netgame_tr.c, the SD config in netgame_cfg.c.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game/netgame_int.h"
#include "game/scene.h"
#include "net/net_sync_int.h"
#include "net/ngwords.h"
#include "platform/log.h"
#include "platform/net_soc.h"
#include "platform/net_uds.h"
#include "platform/updater.h"

NgState g_ng;

static void relay_log(void *user, const char *line) {
    (void)user;
    log_printf("relay: %s", line);
}

static void relay_out(void *user, uint64_t addr, const void *data, size_t n) {
    (void)user;
    netuds_relay_send(addr, data, n);
}

static void set_fail(const char *s) { snprintf(g_ng.fail, sizeof g_ng.fail, "%s", s); }

static void clean_names(const char *name, const char *code) {
    snprintf(g_ng.name, sizeof g_ng.name, "%s", name ? name : "");
    if (ngcfg_clean_name(g_ng.name, sizeof g_ng.name) == 0) snprintf(g_ng.name, sizeof g_ng.name, "PLAYER");
    snprintf(g_ng.code, sizeof g_ng.code, "%s", code ? code : "");
    ngcfg_clean_code(g_ng.code, sizeof g_ng.code);
}

static void begin(int mode) {
    uint32_t now = ng_now();
    g_ng.mode = mode;
    g_ng.sessionMs = g_ng.stateMs = now;
    g_ng.retryMs = now;
    g_ng.lastState = NS_JOINING;
    g_ng.pumped = 0;
    g_ng.recover = 0;
    g_ng.fail[0] = 0;
    g_ng.refusedBase = netsoc_refused();
}

static int fresh_sync(void) {
    NgCfg *c = netgame_cfg();
    g_ng.sync = netsync_new(g_ng.name, g_ng.code, c->clientId);
    if (!g_ng.sync) { set_fail("OUT OF MEMORY"); return -1; }
    if (++g_ng.serial == 0) g_ng.serial = 1;
    return 0;
}

int netgame_start_server(const char *hostport, const char *name, const char *code) {
    netgame_stop();
    g_ng.fail[0] = 0;
    if (!ngcfg_addr_ok(hostport)) { set_fail("THE SERVER ADDRESS IS WRONG"); return -1; }
    clean_names(name, code);
    snprintf(g_ng.hostport, sizeof g_ng.hostport, "%s", hostport);
    if (netuds_active()) netuds_close();            // one radio: local play must be gone first
    if (updater_state() == UPD_CHECKING) updater_cancel();  // its waiting would slow the game's own packets
    if (fresh_sync() < 0) return -1;
    begin(NG_SERVER);
    ngtr_open_server();                             // a failure here is retried every 1.5 s by ngtr_drive
    log_printf("netgame: server %s as %s", g_ng.hostport, g_ng.name);
    return 0;
}

int netgame_start_host(const char *name) {
    netgame_stop();
    g_ng.fail[0] = 0;
    clean_names(name, "");
    if (netsoc_active()) netsoc_close();
    if (netuds_host(g_ng.name, "") < 0) { set_fail(netuds_error()[0] ? netuds_error() : "NO LOCAL WIRELESS"); return -1; }
    g_ng.relay = relay_new("", ng_now() ^ 0x5eed1234u, relay_out, relay_log, NULL);
    if (!g_ng.relay || fresh_sync() < 0) {
        relay_free(g_ng.relay);
        g_ng.relay = NULL;
        netuds_close();
        if (!g_ng.fail[0]) set_fail("OUT OF MEMORY");
        return -1;
    }
    begin(NG_HOST);
    log_printf("netgame: hosting as %s", g_ng.name);
    return 0;
}

int netgame_start_guest(int scanIndex, const char *name) {
    NetUdsGame g;
    netgame_stop();
    g_ng.fail[0] = 0;
    clean_names(name, "");
    if (netuds_scan_get(scanIndex, &g) < 0) { set_fail("THAT GAME IS GONE"); return -1; }
    if (!g.compatible) { set_fail(ng_version_words(g.version, 1)); return -1; }
    if (netsoc_active()) netsoc_close();
    if (netuds_join(scanIndex, "") < 0) { set_fail(netuds_error()[0] ? netuds_error() : "NO LOCAL WIRELESS"); return -1; }
    if (fresh_sync() < 0) { netuds_close(); return -1; }
    snprintf(g_ng.peerName, sizeof g_ng.peerName, "%s", g.name);
    begin(NG_GUEST);
    log_printf("netgame: joining %s as %s", g.name, g_ng.name);
    return 0;
}

void netgame_stop(void) {
    int mode = g_ng.mode;
    if (g_ng.sync) {
        g_ng.sync->now = ng_now();
        netsync_leave(g_ng.sync, ngtr_client_send, NULL);
        netsync_free(g_ng.sync);
    }
    relay_free(g_ng.relay);
    g_ng.sync = NULL;
    g_ng.relay = NULL;
    g_ng.mode = NG_OFF;
    g_ng.recover = 0;
    if (mode != NG_OFF) { ngtr_close(); log_printf("netgame: stopped"); }
}

int netgame_mode(void) { return g_ng.mode; }
int netgame_on(void) { return g_ng.mode != NG_OFF; }

void netgame_status(NetStatus *out) {
    if (!g_ng.sync) { memset(out, 0, sizeof *out); return; }
    netsync_status(g_ng.sync, out);
}

int netgame_joined(void) {
    return g_ng.sync && g_ng.sync->state == NS_ON && !g_ng.sync->syncing;
}

const char *netgame_problem(void) {
    NgFacts f;
    if (g_ng.mode == NG_OFF) return g_ng.fail;
    memset(&f, 0, sizeof f);
    f.mode = g_ng.mode;
    f.sync = g_ng.sync ? g_ng.sync->state : NS_OFF;
    f.refuse = g_ng.sync ? g_ng.sync->refuse : 0;
    f.refuseVer = g_ng.sync ? g_ng.sync->refuseVer : 0;
    f.sock = netsoc_state();
    f.sockErr = netsoc_error();
    f.socRefused = netsoc_refused() > g_ng.refusedBase;
    f.uds = netuds_state();
    f.waitMs = ng_since(ng_now(), g_ng.stateMs);
    return ng_problem_words(&f);
}

const char *netgame_name(int player) {
    if (!g_ng.sync || player < 1 || player > NET_PLAYERS) return "";
    return g_ng.sync->who[player].name;
}

// ---- pump ----
double netgame_pre(World *w, double dt) {
    uint32_t now;
    if (!g_ng.sync) return dt;
    now = ng_now();
    netsync_attach(g_ng.sync, w);
    g_ng.pumpMs = now;
    g_ng.pumped = 1;
    netsync_pre(g_ng.sync, now);
    return netsync_dt(g_ng.sync, dt);
}

void netgame_post(World *w) {
    uint32_t now;
    (void)w;
    if (!g_ng.sync) return;
    now = ng_now();
    g_ng.pumpMs = now;
    netsync_post(g_ng.sync, now, ngtr_client_send, NULL);
}

void netgame_scene(int scene) {
    if (g_ng.sync) netsync_scene(g_ng.sync, (uint8_t)scene);
}

// Once per frame, every scene. Wireless in, then the session is kept alive when flight is not pumping it.
void netgame_frame(void) {
    uint32_t now;
    const Scene *sc;
    int flying;
    if (g_ng.mode == NG_OFF || !g_ng.sync) return;
    now = ng_now();
    ngtr_drive(now);
    ngtr_pump_in(now);
    if (g_ng.sync->state != g_ng.lastState) { g_ng.lastState = g_ng.sync->state; g_ng.stateMs = now; }
    sc = scene_current();
    flying = sc && sc->name && strcmp(sc->name, "flight") == 0;
    netsync_scene(g_ng.sync, flying ? NET_SCENE_FLY
                                    : (sc && sc->name && strcmp(sc->name, "builder") == 0) ? NET_SCENE_BUILD
                                                                                           : NET_SCENE_LOBBY);
    if (g_ng.pumped && ng_since(now, g_ng.pumpMs) < 150) return;    // flight is doing it
    if (!flying && !g_ng.pumped) netsync_attach(g_ng.sync, NULL);                   // menus: no world is touched
    netsync_pre(g_ng.sync, now);
    netsync_post(g_ng.sync, now, ngtr_client_send, NULL);
}

// ---- questions ----
NetSync *netgame_sync(void) { return g_ng.sync; }
uint32_t netgame_serial(void) { return g_ng.serial; }
int netgame_is_remote(const Craft *c) { return g_ng.sync && netsync_is_remote(g_ng.sync, c); }
int netgame_pad(void) {
    NetStatus st;
    netgame_status(&st);
    return st.state == NS_ON ? st.pad : 0;
}
int netgame_berth(void) {
    NetStatus st;
    netgame_status(&st);
    return st.state == NS_ON ? st.berth : -1;
}
int netgame_engines_locked(void) { return g_ng.sync && netsync_engines_locked(g_ng.sync); }
