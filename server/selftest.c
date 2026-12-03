// selftest.c - `skytiller-server --selftest`, run by `update` before a new build goes live.
#include <stdio.h>
#include <string.h>
#include "net_kit.h"
#include "selftest.h"
#include "store.h"

static int g_bad;
#define NEED(c) do { if (!(c)) { printf("selftest FAILED: %s (line %d)\n", #c, __LINE__); g_bad++; } } while (0)

int server_selftest(const char *dataDir) {
    Kit *k = kit_new("", 99), *k2 = kit_new("", 98);
    KitClient *a, *b;
    uint8_t craft[400];
    static uint8_t sav[100000];
    size_t n;
    double t;
    char say[600], err[200];
    if (!k || !k2) { printf("selftest FAILED: out of memory\n"); return 1; }
    a = kit_client(k, 1, "Ann", 1001);
    b = kit_client(k, 2, "Bob", 1002);
    kc_hello(a, ""); kc_hello(b, "");
    kit_run(k, 500);
    NEED(a->welcomed && a->player == 1);
    NEED(b->welcomed && b->player == 2);
    NEED(relay_players(k->relay) == 2);
    kit_craft(craft, 1000001, 1, sizeof craft);
    kc_send(a, NM_CRAFT, craft, sizeof craft, 1);
    kit_run(k, 500);
    NEED(relay_crafts(k->relay) == 1);
    NEED(b->cnt[NM_CRAFT] == 1);
    NEED(kc_last(b, NM_CRAFT) && kc_last(b, NM_CRAFT)->len == sizeof craft);
    kit_run(k, 1500);
    t = relay_time(k->relay);
    NEED(t > 1.0);
    n = relay_save(k->relay, sav, sizeof sav);
    NEED(n > 0);
    NEED(relay_load(k->relay, sav, n) == -1);                 // players connected: refused
    NEED(n > 0 && relay_load(k2->relay, sav, n) == 0);
    NEED(relay_crafts(k2->relay) == 1 && relay_time(k2->relay) == t);
    if (n > 8) {
        sav[n / 2] ^= 0x40;
        NEED(relay_load(k2->relay, sav, n) == -1);            // a damaged file is refused
    }
    if (dataDir && dataDir[0]) {
        Kit *k3 = kit_new("", 97);
        NEED(store_save(dataDir, k->relay, err, sizeof err) == 0);
        NEED(store_save(dataDir, k->relay, err, sizeof err) == 0);   // twice: makes the .bak
        NEED(k3 && store_load(dataDir, k3->relay, say, sizeof say) == 0);
        NEED(k3 && relay_crafts(k3->relay) == 1 && relay_time(k3->relay) == t);
        kit_free(k3);
    }
    kit_free(k);
    kit_free(k2);
    if (g_bad) return 1;
    printf("selftest ok\n");
    return 0;
}
