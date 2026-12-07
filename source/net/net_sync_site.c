// net_sync_site.c - the player's side of the launch sites (NM_SITE_CLAIM, NM_SITE_RELEASE, NM_SITES,
// NM_SITE_DENIED): keep the relay's table of who holds which berth, ask to change mine, say what the relay refused.
#include <string.h>
#include "net/net_sync_int.h"

static int berth_of_player(const NetSync *s, int player) {
    int b;
    if (!s->siteSeen) return player == s->player && s->pad < NET_BERTHS ? s->pad : -1;   // an older relay: the pad number
    for (b = 0; b < NET_BERTHS; b++)
        if (s->site[b] == player) return b;
    return -1;
}

// The whole table, as the relay has it. A table that holds one player twice or a stranger is not believed.
void ns_sites_rx(NetSync *s, const uint8_t *d, size_t n) {
    uint8_t seen[NET_PLAYERS + 1];
    size_t i;
    if (n != NET_BERTHS) { s->bad++; return; }
    memset(seen, 0, sizeof seen);
    for (i = 0; i < n; i++) {
        if (d[i] > NET_PLAYERS || (d[i] && seen[d[i]]++)) { s->bad++; return; }
    }
    memcpy(s->site, d, NET_BERTHS);
    s->siteSeen = 1;
}

void ns_site_denied_rx(NetSync *s, const uint8_t *d, size_t n) {
    if (n != 2 || d[1] > NET_PLAYERS) { s->bad++; return; }
    s->siteDenied.on = 1;
    s->siteDenied.site = d[0];
    s->siteDenied.holder = d[1];
}

int netsync_site_claim(NetSync *s, int site) {
    uint8_t b;
    if (s->state != NS_ON || net_site_cap(site) == 0) return 0;
    if (s->siteMs && s->now - s->siteMs < NS_SITE_REST_MS) return 0;
    b = (uint8_t)site;
    if (netlink_put(s->link, NM_SITE_CLAIM, &b, 1, 1) != 0) return 0;
    s->siteMs = s->now ? s->now : 1;
    return 1;
}

int netsync_site_release(NetSync *s) {
    if (s->state != NS_ON || berth_of_player(s, s->player) < 0) return 0;
    if (s->siteMs && s->now - s->siteMs < NS_SITE_REST_MS) return 0;
    if (netlink_put(s->link, NM_SITE_RELEASE, NULL, 0, 1) != 0) return 0;
    s->siteMs = s->now ? s->now : 1;
    return 1;
}

int netsync_site(const NetSync *s, int *slot) {
    int b = s->state == NS_ON ? berth_of_player(s, s->player) : -1, site;
    if (slot) *slot = 0;
    if (b < 0) return 0;
    site = b < NET_SITES - 1 ? b + 1 : NET_SITES;
    if (slot) *slot = b - (site - 1);
    return site;
}

int netsync_site_berth(const NetSync *s) { return s->state == NS_ON ? berth_of_player(s, s->player) : -1; }

int netsync_site_holder(const NetSync *s, int site, int slot) {
    int b = s->state == NS_ON ? net_site_berth(site, slot) : -1;
    return b < 0 ? 0 : s->site[b];
}

const char *netsync_site_holder_name(const NetSync *s, int site, int slot) {
    int p = netsync_site_holder(s, site, slot);
    return p ? s->who[p].name : "";
}

int netsync_site_free(const NetSync *s, int site) {
    int k, n = 0;
    if (s->state != NS_ON) return 0;
    for (k = 0; k < net_site_cap(site); k++) n += s->site[net_site_berth(site, k)] == 0;
    return n;
}

int netsync_site_denied(NetSync *s, int *site, int *holder) {
    if (!s->siteDenied.on) return 0;
    if (site) *site = s->siteDenied.site;
    if (holder) *holder = s->siteDenied.holder;
    s->siteDenied.on = 0;
    return 1;
}
