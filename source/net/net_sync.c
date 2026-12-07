// net_sync.c - joining, leaving, losing and finding the relay again; the per-frame calls (net_sync.h).
#include <stdlib.h>
#include <string.h>
#include "net/net_sync_int.h"
#include "sim/remote.h"
#include "sim/launchsite.h"

#define HELLO_MS 1000

NetSync *netsync_new(const char *name, const char *code, uint32_t clientId) {
    NetSync *s = (NetSync *)calloc(1, sizeof *s);
    if (!s) return NULL;
    s->link = netlink_new();
    if (!s->link) { free(s); return NULL; }
    strncpy(s->name, name ? name : "", sizeof s->name - 1);
    strncpy(s->code, code ? code : "", sizeof s->code - 1);
    s->clientId = clientId;
    s->state = NS_JOINING;
    s->gameStop = 1e300;
    s->evStop = 1e300;
    s->helloMs = (uint32_t)-HELLO_MS;
    ns_clock_reset(s);
    return s;
}

void netsync_free(NetSync *s) {
    if (!s) return;
    netlink_free(s->link);
    free(s);
}

NsTrack *ns_track(NetSync *s, uint32_t uid, int make) {
    NsTrack *f = NULL;
    int i;
    if (!uid) return NULL;
    for (i = 0; i < NS_TRACKS; i++) {
        if (s->tr[i].used && s->tr[i].uid == uid) return &s->tr[i];
        if (!s->tr[i].used && !f) f = &s->tr[i];
    }
    if (!make || !f) return NULL;
    memset(f, 0, sizeof *f);
    f->used = 1;
    f->uid = uid;
    return f;
}

int ns_other(const NetSync *s) {
    int p;
    for (p = 1; p <= NET_PLAYERS; p++)
        if (p != s->player && s->who[p].connected) return p;
    return 0;
}

int ns_mine(const World *w, int i) {
    return w->crafts[i].alive && !w->crafts[i].remote;
}

#define PAD_CLEAR 40.0    // m around a fresh craft
// My share of the 24 slots: 12 alone or with one other, 8 with two, 6 with three (the relay's own rule).
// The crafts I look after for those who left come on top of it.
static void set_cap(NetSync *s) {
    int i, p, kept = 0, here = 1;
    uint32_t m;
    if (!s->w || !s->player) return;
    for (p = 1; p <= NET_PLAYERS; p++) here += p != s->player && s->who[p].connected;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        if (!ns_mine(s->w, i)) continue;
        m = (uint32_t)s->w->crafts[i].uid / NET_UID_STRIDE;
        kept += m >= 1 && m <= NET_PLAYERS && (int)m != s->player && !s->who[m].connected;
    }
    here = here <= 2 ? REMOTE_CAP : WORLD_MAX_CRAFTS / here;
    s->w->net.cap = here + kept;
    if (here < s->share) world_trim_mine(s->w);    // somebody joined: my junk makes room for his crafts
    s->share = here;
}

// The world takes my player id, and hands out uids of my range from now on.
static void bind_world(NetSync *s) {
    World *w = s->w;
    uint32_t base = (uint32_t)s->player * NET_UID_STRIDE, top = base;
    int i;
    if (!w || !s->player) return;
    w->net.player = s->player;
    set_cap(s);
    for (i = 0; i < NS_TRACKS; i++)
        if (s->tr[i].used && s->tr[i].uid / NET_UID_STRIDE == (uint32_t)s->player && s->tr[i].uid > top)
            top = s->tr[i].uid;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)
        if (w->crafts[i].alive && (uint32_t)w->crafts[i].uid / NET_UID_STRIDE == (uint32_t)s->player &&
            (uint32_t)w->crafts[i].uid > top) top = (uint32_t)w->crafts[i].uid;
    if (w->nextUid <= (int)top || (uint32_t)w->nextUid / NET_UID_STRIDE != (uint32_t)s->player) w->nextUid = (int)top + 1;
    for (i = 0; i < WORLD_MAX_CRAFTS; i++)          // crafts from before the join: a uid of my range
        if (ns_mine(w, i) && (uint32_t)w->crafts[i].uid < NET_UID_STRIDE) w->crafts[i].uid = w->nextUid++;
}

static void start_hello(NetSync *s, int state) {
    s->state = state;
    s->helloMs = s->now - HELLO_MS;
    s->syncing = 0;
    s->warpNow = 0;
    s->warpSent = 0;
    ns_clock_reset(s);
}

void netsync_attach(NetSync *s, World *w) {
    if (w == s->w) return;
    if (w && s->w && s->state == NS_ON) s->needSync = 1;        // another world: all of it again
    if (w && s->needSync && s->state == NS_ON) {
        // What came in while no world was there is lost: leave and join again, the relay sends it all.
        memset(s->tr, 0, sizeof s->tr);
        netlink_put(s->link, NM_BYE, NULL, 0, 0);
        s->state = NS_LOST;                                     // netsync_post sends the BYE, then the HELLOs start
        s->helloMs = s->now - HELLO_MS / 2;
        s->syncing = 0;
        s->warpNow = 0;
        ns_clock_reset(s);
    }
    if (w) s->needSync = 0;
    s->w = w;
    if (!w) return;
    s->flagKnown = 0;
    s->evMark = w->nevents;
    bind_world(s);
}

void netsync_take(NetSync *s, const void *data, size_t n, uint32_t nowMs) {
    uint32_t token;
    s->now = nowMs;
    if (s->state != NS_ON && netlink_token(s->link) == 0) {
        // Waiting for a WELCOME. What the relay sent in the session before may still be under way: one of
        // those would set the link's datagram window far ahead, and all of the new session looked old.
        int type = netlink_peek_type(data, n);
        if ((type != NM_WELCOME && type != NM_REFUSE) || netlink_peek(data, n, &token)) return;
        if (netlink_take(s->link, data, n, nowMs) == 0) netlink_set_token(s->link, token);
        return;
    }
    netlink_take(s->link, data, n, nowMs);
}

static void on_welcome(NetSync *s, const uint8_t *d, size_t n) {
    NetR r;
    uint32_t token, relayMs;
    uint8_t player, pad;
    double t;
    int i;
    nr_init(&r, d, n);
    token = nr_u32(&r);
    player = nr_u8(&r);
    pad = nr_u8(&r);
    t = nr_f64(&r);
    relayMs = nr_u32(&r);
    if (r.err || player < 1 || player > NET_PLAYERS || token == 0 || t < 0.0 || t > 1e15) { s->bad++; return; }
    netlink_set_token(s->link, token);
    s->keepOld = s->everOn && s->w && t < s->lastT - 0.5;   // its clock went back: it crashed and has an old save
    s->lastT = t;
    if (s->everOn && player != s->player) memset(s->tr, 0, sizeof s->tr);
    s->player = player;
    s->pad = pad % NET_PLAYERS;
    s->state = NS_ON;
    memset(&s->race, 0, sizeof s->race);                    // the relay tells it again, if there is one
    memset(s->mark, 0, sizeof s->mark);
    memset(s->site, 0, sizeof s->site);                     // the relay tells the table in its burst
    s->siteSeen = 0;
    memset(&s->siteDenied, 0, sizeof s->siteDenied);
    s->heldBy = 0;
    s->share = WORLD_MAX_CRAFTS;
    s->everOn = 1;
    s->syncing = 1;
    s->warpSent = 0;
    s->pingMs = s->now - 10000;
    s->startMs = s->now;
    ns_clock_reset(s);
    ns_clock_seen(s, relayMs, t, 0);
    s->dock.on = 0;
    s->flagKnown = 0;
    for (i = 0; i < NS_TRACKS; i++) { s->tr[i].seen = 0; s->tr[i].giveTo = 0; }
    bind_world(s);
}

static void on_players(NetSync *s, const uint8_t *d, size_t n) {
    NetR r;
    int k, cnt;
    nr_init(&r, d, n);
    cnt = nr_u8(&r);
    for (k = 0; k < cnt && !r.err; k++) {            // look it through first: a message bad half way changes nothing
        char nm[NET_NAME_LEN];
        uint8_t id = nr_u8(&r), pad;
        nr_str(&r, nm, sizeof nm);
        nr_u8(&r);
        nr_u8(&r);
        pad = nr_u8(&r);
        if (r.err || id < 1 || id > NET_PLAYERS || pad >= NET_PLAYERS) { s->bad++; return; }
    }
    nr_init(&r, d, n);
    cnt = nr_u8(&r);
    for (k = 1; k <= NET_PLAYERS; k++) s->who[k].connected = 0;
    for (k = 0; k < cnt && !r.err; k++) {
        char nm[NET_NAME_LEN];
        uint8_t id = nr_u8(&r), con, sc, pad;
        nr_str(&r, nm, sizeof nm);
        con = nr_u8(&r);
        sc = nr_u8(&r);
        pad = nr_u8(&r);
        if (r.err || id < 1 || id > NET_PLAYERS || pad >= NET_PLAYERS) { s->bad++; return; }
        memcpy(s->who[id].name, nm, sizeof nm);
        s->who[id].connected = con != 0;
        s->who[id].scene = sc;
        s->who[id].pad = pad;
        if (!con) s->who[id].want = 255;
    }
    for (k = 1; k <= NET_PLAYERS; k++)               // the mark of a player who left goes with him
        if (!s->who[k].connected) s->mark[k].on = 0;
    set_cap(s);
}

void ns_dispatch(NetSync *s, uint8_t type, const uint8_t *d, size_t n) {
    if (s->state != NS_ON) {
        if (type == NM_WELCOME) on_welcome(s, d, n);
        else if (type == NM_REFUSE && n >= 1) {
            s->state = NS_REFUSED;
            s->refuse = d[0];
            s->refuseVer = n >= 2 ? d[1] : 1;
        }
        return;
    }
    switch (type) {
    case NM_WELCOME: break;
    case NM_PLAYERS: on_players(s, d, n); break;
    case NM_PONG: ns_on_pong(s, d, n); break;
    case NM_CLOCK: ns_on_clock(s, d, n); break;
    case NM_SAY: ns_say_rx(s, d, n); break;
    case NM_MARK: ns_mark_rx(s, d, n); break;
    case NM_MARKCLR: ns_markclr_rx(s, d, n); break;
    case NM_SITES: ns_sites_rx(s, d, n); break;
    case NM_SITE_DENIED: ns_site_denied_rx(s, d, n); break;
    case NM_SAYTEXT: ns_saytext_rx(s, d, n); break;
    case NM_KEEP: if (s->w) ns_keep_rx(s, d, n); break;   // in the menus: dropped, the asker presses again
    case NM_RACE: ns_race_rx(s, d, n); break;
    case NM_SYNCED:
        s->syncing = 0;
        if (s->w) ns_synced(s);
        break;
    default:
        if (s->w) ns_rx(s, type, d, n);
        else s->needSync = 1;
        break;
    }
}

void netsync_pre(NetSync *s, uint32_t nowMs) {
    uint8_t type;
    const uint8_t *d;
    size_t n;
    s->now = nowMs;
    if (s->state == NS_OFF || s->state == NS_REFUSED) return;
    while (netlink_next(s->link, &type, &d, &n)) ns_dispatch(s, type, d, n);
    if (s->state == NS_ON && netlink_dead(s->link, nowMs)) start_hello(s, NS_LOST);
    if (s->w) s->evMark = s->w->nevents;
}

static void send_hello(NetSync *s) {
    uint8_t b[64];
    NetW w;
    nw_init(&w, b, sizeof b);
    nw_u16(&w, NET_PROTO_VER);
    nw_str(&w, s->name, NET_NAME_LEN - 1);
    nw_str(&w, s->code, NET_CODE_LEN - 1);
    nw_u32(&w, s->clientId);
    nw_u8(&w, (uint8_t)s->wantPad);
    netlink_reset(s->link, 0, s->now);     // any number of old datagrams may still be under way
    netlink_put(s->link, NM_HELLO, b, w.n, 0);
}

void netsync_post(NetSync *s, uint32_t nowMs, NetSend send, void *user) {
    s->now = nowMs;
    s->frame++;
    if (s->state == NS_OFF || s->state == NS_REFUSED) return;
    if (s->state == NS_ON) {
        if (nowMs - s->pingMs >= (nowMs - s->startMs < 3000 ? 250u : 1000u)) {
            uint8_t b[4] = { (uint8_t)nowMs, (uint8_t)(nowMs >> 8), (uint8_t)(nowMs >> 16), (uint8_t)(nowMs >> 24) };
            s->pingMs = nowMs;
            netlink_put(s->link, NM_PING, b, 4, 0);
        }
        ns_warp_tx(s);
        if (s->w) {
            ns_measure(s);
            set_cap(s);
            if (!s->syncing && !s->holdTx) ns_tx(s);
            ns_race_tx(s);
        }
    } else if (nowMs - s->helloMs >= HELLO_MS) {   // unsigned: the clock may start anywhere
        s->helloMs = nowMs;
        send_hello(s);
    }
    if (s->w) {
        s->w->net.nhits = 0;
        s->w->net.dockA = s->w->net.dockB = 0;
        s->evMark = s->w->nevents;
    }
    netlink_flush(s->link, nowMs, NS_DGRAMS, send, user);
}

void netsync_before_block(NetSync *s, uint32_t nowMs, NetSend send, void *user) {
    uint8_t b[4] = { (uint8_t)nowMs, (uint8_t)(nowMs >> 8), (uint8_t)(nowMs >> 16), (uint8_t)(nowMs >> 24) };
    if (s->state != NS_ON) return;
    s->now = nowMs;
    s->pingMs = nowMs;
    netlink_put(s->link, NM_PING, b, 4, 0);
    netlink_flush(s->link, nowMs, NS_DGRAMS, send, user);
}

void netsync_after_block(NetSync *s, uint32_t nowMs) {
    s->now = nowMs;
    if (s->state == NS_ON) netlink_touch(s->link, nowMs);
}

void netsync_scene(NetSync *s, uint8_t scene) { s->scene = scene; }

void netsync_leave(NetSync *s, NetSend send, void *user) {
    int i;
    if (s->state == NS_ON) {
        for (i = 0; i < 3; i++) {          // not resent: three times; a lost one only means a 10 s timeout
            netlink_put(s->link, NM_BYE, NULL, 0, 0);
            netlink_flush(s->link, s->now, 2, send, user);
        }
    }
    s->state = NS_OFF;
    if (s->w) memset(&s->w->net, 0, sizeof s->w->net);
}

void netsync_status(const NetSync *s, NetStatus *o) {
    int p;
    memset(o, 0, sizeof *o);
    o->state = s->state;
    o->refuse = s->refuse;
    o->refuseVer = s->refuseVer;
    o->player = s->player;
    o->pad = s->pad;
    o->berth = netsync_site_berth(s);
    o->site = netsync_site(s, &o->slot);
    o->rttMs = s->rttMin ? s->rttMin : netlink_rtt(s->link);
    o->warpNow = s->warpNow;
    if (s->state == NS_ON && s->warpNow < s->want)
        o->warpHeldBy = s->sentCan < s->want && s->sentCan <= s->warpNow ? s->player
                      : s->heldBy && s->who[s->heldBy].connected ? s->heldBy : ns_other(s) ? ns_other(s) : s->player;
    for (p = 1; p <= NET_PLAYERS; p++) {
        memcpy(o->who[p].name, s->who[p].name, NET_NAME_LEN);
        o->who[p].connected = s->who[p].connected;
        o->who[p].scene = s->who[p].scene;
        o->who[p].pad = s->who[p].pad;
        o->who[p].want = s->who[p].want;
    }
}

void netsync_want_pad(NetSync *s, int pad) { s->wantPad = pad >= 0 && pad < NET_PLAYERS ? pad : 0; }

int netsync_is_remote(const NetSync *s, const Craft *c) { (void)s; return c->remote != 0; }

int netsync_ready(const NetSync *s) { return s->state == NS_ON && !s->syncing && s->w != NULL; }

int netsync_fly(NetSync *s, int idx) {
    World *w = s->w;
    if (!w || idx < 0 || idx >= WORLD_MAX_CRAFTS || !ns_mine(w, idx)) return 0;
    world_set_active(w, idx);
    s->activeUid = (uint32_t)w->crafts[idx].uid;
    return 1;
}

// Is craft `o` standing where a fresh craft `c` would: within PAD_CLEAR + o's half size (round), and not across to
// the next berth. Berths are LAUNCHSITE_PITCH apart; an upright craft is at most LAUNCHSITE_CRAFT_WIDTH across, so
// along the ground only half that (of o's half size) counts. A tall rocket on the next berth has a big half size
// but is no nearer: the plain 40 m + half size circle read PAD BLOCKED for it from 60 m of half size up.
int netsync_pad_near(const World *w, const Craft *o, const Craft *c) {
    double room = PAD_CLEAR + (double)o->halfExtent, half = o->halfExtent, side, lat;
    Vec2d d, up;
    if (!o->alive) return 0;
    d = v2d_sub(o->pos, c->pos);
    if (v2d_len(d) > room) return 0;
    if (c->soi < 0 || c->soi >= BODY_COUNT) return 1;  // no ground to measure along: the plain circle
    up = v2d_sub(c->pos, body_pos(c->soi, w->time));   // straight up from the ground under the pad
    if (v2d_len2(up) < 1.0) return 1;
    up = v2d_norm(up);
    lat = fabs(v2d_cross(up, d));
    side = half < LAUNCHSITE_CRAFT_WIDTH * 0.5 ? half : LAUNCHSITE_CRAFT_WIDTH * 0.5;
    return lat <= PAD_CLEAR + side;
}

// The pad must be free: my own crafts on it are recovered, another player's (or one with his parts) is not.
// The rule is netsync_pad_near, the same function the game asks first (game/netplay_logic.c), so the two can not differ.
static int pad_clear(World *w, const Craft *c) {
    int i, k, pass;
    for (pass = 0; pass < 2; pass++)
        for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
            Craft *o = &w->crafts[i];
            if (!netsync_pad_near(w, o, c)) continue;
            if (pass) { if (!o->remote) o->alive = 0; continue; }
            if (o->remote && o->kind != CRAFT_DEBRIS) return 0;
            for (k = 0; k < o->nparts && !o->remote; k++)
                if (o->parts[k].owner && o->parts[k].owner != w->net.player) return 0;
        }
    return 1;
}

int netsync_launch(NetSync *s, const Craft *c) {
    int i;
    if (!netsync_ready(s)) return -1;
    if (!pad_clear(s->w, c)) return -2;
    i = world_add_craft_mine(s->w, c);
    if (i < 0) return -1;
    netsync_fly(s, i);
    return i;
}
