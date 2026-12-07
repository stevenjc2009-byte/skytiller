// net_relay_site.c - launch sites: one player per berth (sim/launchsite.h; site 4, the joint pad, has two).
// The relay keeps the table (not saved: after a restart nobody is here). A player who joins gets the site his pad
// number says, or another free one; SITE_CLAIM moves him (a second claimant of a full site is answered with
// SITE_DENIED and nothing changes), SITE_RELEASE gives his berth up, and a berth is free again the moment its
// holder leaves, says BYE or times out. Every change goes to every player as the whole table (SITES); one that did
// not fit in a queue is sent again as the table it is then (lateSites).
#include <string.h>
#include "net/net_relay_int.h"

static int here(const NetRelay *r, int player) { return r->slot[player].connected && r->slot[player].established; }

static int berth_of(const NetRelay *r, int player) {
    int b;
    for (b = 0; b < NET_BERTHS; b++)
        if (r->berth[b] == player) return b;
    return -1;
}

// berth -> site (1..NET_SITES) and slot: sites 1..3 have one berth, the last one the last two
static int site_of_berth(int b, int *slot) {
    int site = b < NET_SITES - 1 ? b + 1 : NET_SITES;
    if (slot) *slot = b - (site - 1);
    return site;
}

int rl_site_of(const NetRelay *r, int player, int *slot) {
    int b = player >= 1 && player <= NET_PLAYERS ? berth_of(r, player) : -1;
    if (b < 0) return 0;
    return site_of_berth(b, slot);
}

int rl_put_sites(NetRelay *r, int player) {
    uint8_t b[NET_BERTHS];
    memcpy(b, r->berth, sizeof b);
    return rl_put(r, player, NM_SITES, b, sizeof b, 1);
}

static void tell(NetRelay *r) {
    int p;
    for (p = 1; p <= NET_PLAYERS; p++)
        if (here(r, p) && rl_put_sites(r, p)) r->slot[p].lateSites = 1;
}

// A free berth of this site, -1 = full / no such site.
static int free_berth(const NetRelay *r, int site) {
    int k, cap = net_site_cap(site);
    for (k = 0; k < cap; k++) {
        int b = net_site_berth(site, k);
        if (b >= 0 && r->berth[b] == 0) return b;
    }
    return -1;
}

static void put_denied(NetRelay *r, int to, int site, int holder) {
    uint8_t b[2];
    b[0] = (uint8_t)site;
    b[1] = (uint8_t)holder;
    rl_put(r, to, NM_SITE_DENIED, b, sizeof b, 1);   // a full queue: lost, the player asks again
}

static void take(NetRelay *r, int player, int berth) {
    RlSlot *s = &r->slot[player];
    int old = berth_of(r, player);
    if (old >= 0) r->berth[old] = 0;
    r->berth[berth] = (uint8_t)player;
    s->pad = (uint8_t)(site_of_berth(berth, NULL) - 1);   // the pad number everybody (PLAYERS, WELCOME, saves) knows
}

// Tell the others what changed, and PLAYERS too (it carries the pad number).
static void changed(NetRelay *r) {
    tell(r);
    rl_players_msg(r);
    r->dirty = 1;
}

void rl_on_site_claim(NetRelay *r, int from, const uint8_t *d, size_t n, uint32_t now) {
    RlSlot *s = &r->slot[from];
    int site, b, mine;
    if (n != 1 || !rl_bucket(&s->siteMilli, &s->siteLast, now, 1, 4)) return;   // one a second, four at once
    site = d[0];
    if (net_site_cap(site) == 0) { put_denied(r, from, site, 0); return; }       // no such site
    mine = rl_site_of(r, from, NULL);
    if (mine == site) { rl_put_sites(r, from); return; }                         // already his: nothing changes
    b = free_berth(r, site);
    if (b < 0) {
        int k, holder = 0;
        for (k = 0; k < net_site_cap(site) && !holder; k++) holder = r->berth[net_site_berth(site, k)];
        put_denied(r, from, site, holder);
        return;
    }
    take(r, from, b);
    changed(r);
}

void rl_on_site_release(NetRelay *r, int from, size_t n, uint32_t now) {
    RlSlot *s = &r->slot[from];
    int b = berth_of(r, from);
    if (n != 0 || b < 0 || !rl_bucket(&s->siteMilli, &s->siteLast, now, 1, 4)) return;
    r->berth[b] = 0;
    tell(r);
    r->dirty = 1;
}

void rl_site_leave(NetRelay *r, int player) {
    int b = berth_of(r, player);
    if (b < 0) return;
    r->berth[b] = 0;
    tell(r);
}

void rl_site_enter(NetRelay *r, int player) {
    RlSlot *s = &r->slot[player];
    int k, b = -1, old = berth_of(r, player);
    if (old >= 0) r->berth[old] = 0;                 // nothing of an old session is kept
    for (k = 0; k < NET_SITES && b < 0; k++) b = free_berth(r, (s->pad + k) % NET_SITES + 1);   // his own number first
    if (b >= 0) take(r, player, b);                  // (never none while there are more berths than players)
    tell(r);
}
