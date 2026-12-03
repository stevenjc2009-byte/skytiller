// netgame_cmd.c - autotest commands for multiplayer (AUTOTEST builds only), so scripts need no keyboard:
//   cmd net_join HOST:PORT [NAME [CODE]]   start a server session (NAME / CODE default to the saved ones)
//   cmd net_host [NAME]                    local play: host a game
//   cmd net_find                           local play: start a scan (result: net_status)
//   cmd net_guest INDEX [NAME]             local play: join found game INDEX
//   cmd net_leave                          stop the session
//   cmd net_status                         one NETSTATUS line and one NETMEM line in the log
//   cmd net_set addr|name|code VALUE       change a saved lobby value (VALUE - means empty)
//   cmd net_wait SECONDS                   hold the script until joined (or the time is up)
#include "game/netgame_int.h"

#ifdef AUTOTEST

#include <3ds.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "platform/autotest.h"
#include "platform/log.h"
#include "platform/net_uds.h"

extern u32 __ctru_heap_size;

static void mem_line(void) {              // what is left for the game: heap never used plus heap given back
    unsigned used = (unsigned)mallinfo().uordblks;
    log_printf("NETMEM heap=%uK used=%uK free=%uK lin=%uK", (unsigned)(__ctru_heap_size / 1024), used / 1024,
               ((unsigned)__ctru_heap_size - used) / 1024, (unsigned)(linearSpaceFree() / 1024));
}

static uint32_t s_waitStart, s_waitMs;
static int s_waiting;

static bool wait_busy(void) {
    if (!s_waiting) return false;
    if (netgame_joined() || ng_since(ng_now(), s_waitStart) >= (int32_t)s_waitMs) {
        log_printf("NETWAIT done joined=%d after %d ms", netgame_joined(), (int)ng_since(ng_now(), s_waitStart));
        s_waiting = 0;
        autotest_set_hold(NULL);
        return false;
    }
    return true;
}

static void status_line(void) {
    NetStatus st;
    int p;
    netgame_status(&st);
    log_printf("NETSTATUS mode=%d on=%d joined=%d state=%d player=%d pad=%d rtt=%u problem=\"%s\" uds=%d found=%d",
               netgame_mode(), netgame_on(), netgame_joined(), st.state, st.player, st.pad, (unsigned)st.rttMs,
               netgame_problem(), netuds_state(), netuds_scan_count());
    for (p = 1; p <= NET_PLAYERS; p++)
        if (st.who[p].connected) log_printf("NETSTATUS who%d=%s scene=%d", p, st.who[p].name, st.who[p].scene);
}

static bool net_cmd(const char *t) {
    NgCfg *c = netgame_cfg();
    char a[NGCFG_ADDR_LEN + 1], n[NET_NAME_LEN + 1], k[NET_CODE_LEN + 1];
    int i;
    if (strncasecmp(t, "net_join ", 9) == 0) {
        a[0] = n[0] = k[0] = 0;
        sscanf(t + 9, "%48s %12s %12s", a, n, k);
        log_printf("NETCMD join -> %d", netgame_start_server(a, n[0] ? n : c->name, strcmp(k, "-") ? k : ""));
        return true;
    }
    if (strncasecmp(t, "net_host", 8) == 0) {
        n[0] = 0;
        sscanf(t + 8, "%12s", n);
        log_printf("NETCMD host -> %d", netgame_start_host(n[0] ? n : c->name));
        return true;
    }
    if (strcasecmp(t, "net_find") == 0) {
        log_printf("NETCMD find -> %d (%s)", netuds_scan(), netuds_error());
        return true;
    }
    if (strncasecmp(t, "net_guest ", 10) == 0) {
        n[0] = 0;
        i = 0;
        sscanf(t + 10, "%d %12s", &i, n);
        log_printf("NETCMD guest -> %d", netgame_start_guest(i, n[0] ? n : c->name));
        return true;
    }
    if (strcasecmp(t, "net_leave") == 0) { netgame_stop(); return true; }
    if (strcasecmp(t, "net_status") == 0) { status_line(); mem_line(); return true; }
    if (strncasecmp(t, "net_set ", 8) == 0) {
        char key[8] = "", val[NGCFG_ADDR_LEN + 1] = "";   // (net_set add -: a new empty server in the list)
        sscanf(t + 8, "%7s %48s", key, val);
        if (!strcmp(val, "-")) val[0] = 0;
        if (!strcmp(key, "addr")) { ngcfg_clean_addr(val, sizeof val); ngcfg_srv_edit(c, val, c->code); }
        else if (!strcmp(key, "name")) { snprintf(c->name, sizeof c->name, "%s", val); ngcfg_clean_name(c->name, sizeof c->name); }
        else if (!strcmp(key, "code")) { ngcfg_clean_code(val, sizeof val); ngcfg_srv_edit(c, c->addr, val); }
        else if (!strcmp(key, "add")) ngcfg_srv_add(c);
        else return false;
        netgame_cfg_save();
        return true;
    }
    if (strncasecmp(t, "net_wait ", 9) == 0) {
        s_waitMs = (uint32_t)(atof(t + 9) * 1000.0);
        s_waitStart = ng_now();
        s_waiting = 1;
        autotest_set_hold(wait_busy);
        return true;
    }
    return false;
}

__attribute__((constructor)) static void net_cmd_hook(void) { autotest_set_cmd_handler(net_cmd); }

#endif
