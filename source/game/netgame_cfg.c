// netgame_cfg.c - the lobby's remembered values on the SD card: sdmc:/skytiller/net.cfg (ngcfg.h).
// Read once on first use. A missing or bad file gives the defaults. The write is queued on the
// save worker (atomic: .tmp, .bak, rename), so it never stalls a frame.
#include <3ds.h>
#include <stdlib.h>
#include <string.h>
#include "game/game.h"
#include "game/netgame_int.h"
#include "platform/log.h"
#include "platform/save.h"

// A private build (PRIVATE=1) fills in its server once, so nothing has to be typed. private/ is never published.
#ifdef BAKED_SERVER
#include "server.h"
#endif

#define CFG_PATH GAME_DIR "/net.cfg"

static NgCfg s_cfg;
static int s_loaded;

static uint32_t make_id(void) {
    uint64_t t = osGetTime(), k = svcGetSystemTick();
    uint32_t x = (uint32_t)(t ^ (t >> 32) ^ (k * 2654435761u) ^ (k >> 32));
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return x ? x : 1u;
}

// The console's own user name instead of "PLAYER".
static void console_name(void) {
    u16 raw[16] = {0};
    char s[16];
    int i;
    if (strcmp(s_cfg.name, "PLAYER") != 0 || R_FAILED(cfguInit())) return;
    if (R_SUCCEEDED(CFGU_GetConfigInfoBlk2(0x1C, 0x000A0000, raw))) {
        for (i = 0; i < 10 && raw[i]; i++) s[i] = raw[i] < 128 ? (char)raw[i] : '_';
        s[i] = 0;
        if (ngcfg_clean_name(s, NET_NAME_LEN) > 0 && strspn(s, "_ ") != strlen(s)) strcpy(s_cfg.name, s);
    }
    cfguExit();
}

void netgame_cfg_save(void) {
    char *buf = (char *)malloc(NGCFG_TEXT_MAX);
    size_t n;
    if (!buf) return;
    n = ngcfg_write(&s_cfg, buf, NGCFG_TEXT_MAX);
    if (!n) { free(buf); return; }
    save_write_async(CFG_PATH, buf, n, NULL, 0);    // owns buf
}

NgCfg *netgame_cfg(void) {
    if (!s_loaded) {
        size_t n = 0;
        int changed = 0;
        char *txt = (char *)save_read_file(CFG_PATH, &n);
        s_loaded = 1;
        if (!txt || ngcfg_parse(&s_cfg, txt, n) < 0) {
            if (txt) log_printf("netgame: net.cfg is bad, using defaults");
            ngcfg_defaults(&s_cfg);
        }
        free(txt);
        if (s_cfg.clientId == 0) {
            s_cfg.clientId = make_id();
            changed = 1;
        }
#ifdef BAKED_SERVER
        if (ngcfg_bake(&s_cfg, BAKED_ADDR, BAKED_CODE)) changed = 1;
#endif
        if (changed) {
            console_name();
            netgame_cfg_save();
        }
    }
    return &s_cfg;
}
