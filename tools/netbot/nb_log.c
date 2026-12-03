// nb_log.c - the bot's log: "S" = every craft it sees (once a second of world time), "N" = connection
// state (once a second of real time), "E" = world events. Two bots' logs are compared by world time.
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "netbot.h"
#include "net/net_sync_int.h"
#include "net/net_link.h"
#include "sim/remote.h"
#include "nb_sock.h"

static unsigned hash_parts(const Craft *c) {
    unsigned h = 2166136261u;
    int i;
    for (i = 0; i < c->nparts; i++) {
        h = (h ^ c->parts[i].def) * 16777619u;
        h = (h ^ (unsigned)(c->parts[i].parent + 1)) * 16777619u;
        h = (h ^ (c->parts[i].state & PS_DESTROYED)) * 16777619u;
    }
    return h;
}

static double fuel_of(const Craft *c) {
    double f = 0.0;
    int i;
    for (i = 0; i < c->nparts; i++)
        if (part_content(c->parts[i].def) == PC_FUEL) f += (double)c->parts[i].fuel;
    return f;
}

void nb_say(Bot *b, const char *fmt, ...) {
    char text[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    fprintf(b->log, "L t=%.3f %s\n", b->w->time, text);
    fflush(b->log);
}

void nb_log_state(Bot *b) {
    World *w = b->w;
    int i, n = 0;
    uint32_t real = nbs_ms();
    int rails = w->warpIndex > WORLD_PHYS_WARP_MAX;
    if (w->time < b->logNext) return;
    if (rails && real - b->logRealMs < 1000) return;
    b->logRealMs = real;
    b->logNext = floor(w->time * b->logHz) / b->logHz + 1.0 / b->logHz;
    if (b->logNext < w->time) b->logNext = w->time + 1.0 / b->logHz;
    fprintf(b->log, "S t=%.3f ms=%u w=%d", w->time, (unsigned)b->now, w->warpIndex);
    for (i = 0; i < WORLD_MAX_CRAFTS; i++) {
        const Craft *c = &w->crafts[i];
        Vec2d r, v;
        char fl[8];
        int k = 0;
        if (!c->alive) continue;
        r = v2d_sub(c->pos, body_pos(c->soi, w->time));
        v = v2d_sub(c->vel, body_vel(c->soi, w->time));
        if (i == w->active) fl[k++] = 'A';
        if (c->grounded) fl[k++] = 'g';
        if (c->onRails) fl[k++] = 'r';
        if (c->parked) fl[k++] = 'p';
        fl[k++] = c->kind == CRAFT_ROCKET ? 'R' : c->kind == CRAFT_DEBRIS ? 'D' : 'X';
        fl[k] = 0;
        fprintf(b->log, " c=%d,%d,%d,%.3f,%.3f,%.4f,%.4f,%d,%.2f,%08x,%s,%s", c->uid, c->remote ? c->remote : w->net.player,
                c->soi, r.x, r.y, v.x, v.y, c->nparts, fuel_of(c), hash_parts(c), fl, c->name[0] ? c->name : "-");
        n++;
    }
    fprintf(b->log, " n=%d\n", n);
    fflush(b->log);
}

static const char *ev_name(int t) {
    static const char *nm[] = { "EXPLODE", "SEPARATE", "CHUTE_OPEN", "CHUTE_RIP", "BURNUP", "LANDED", "FLAG", "SOI_CHANGE",
                                "WARP_STOP", "CREW_LOST", "CHUTE_CUT", "GOAL", "WORLD_FULL", "CRAFT_DROPPED", "NO_COMMAND",
                                "ION_STOP", "DOCKED", "SHATTER" };
    return t >= 0 && t < (int)(sizeof nm / sizeof nm[0]) ? nm[t] : "?";
}

void nb_log_events(Bot *b) {
    World *w = b->w;
    int i;
    for (i = 0; i < w->nevents; i++) {
        const WorldEvent *e = &w->events[i];
        int uid = e->craft >= 0 && e->craft < WORLD_MAX_CRAFTS ? w->crafts[e->craft].uid : 0;
        if (e->type == EV_SEPARATE || e->type == EV_LANDED || e->type == EV_CHUTE_OPEN) continue;   // too chatty
        fprintf(b->log, "E t=%.3f %s uid=%d part=%d size=%.1f\n", e->t, ev_name((int)e->type), uid, e->part, (double)e->size);
    }
    if (w->nevents) fflush(b->log);
}

void nb_log_status(Bot *b) {
    NetStatus st;
    const NetSync *s = b->ns;
    const NetRace *q = netsync_race(s);
    int i, tracked = 0, from, what;
    while (netsync_said(b->ns, &from, &what)) nb_say(b, "said by %d: %d", from, what);
    if (b->now - b->nsLogMs < 1000u) return;
    b->nsLogMs = b->now;
    netsync_status(b->ns, &st);
    for (i = 0; i < NS_TRACKS; i++) tracked += s->tr[i].used;
    fprintf(b->log, "N t=%.3f ms=%u st=%d me=%d pad=%d rtt=%u warpNow=%d held=%d who=%s/%d/%d,%s/%d/%d bad=%u pend=%d tracks=%d crafts=%d "
            "sent=%ld/%ld got=%ld/%ld rss=%ld w3=%d/%d w4=%d/%d race=%d/%d/%d wants=%d,%d,%d,%d\n",
            b->w->time, (unsigned)b->now, st.state, st.player, st.pad, (unsigned)st.rttMs, st.warpNow, st.warpHeldBy,
            st.who[1].name[0] ? st.who[1].name : "-", st.who[1].connected, st.who[1].scene,
            st.who[2].name[0] ? st.who[2].name : "-", st.who[2].connected, st.who[2].scene,
            (unsigned)s->bad, netlink_pending(s->link), tracked, world_count_mine(b->w), b->sent, b->sentBytes, b->got, b->gotBytes, nbs_rss_kb(),
            st.who[3].connected, st.who[3].pad, st.who[4].connected, st.who[4].pad, q->state, q->winner, q->left,
            st.who[1].want, st.who[2].want, st.who[3].want, st.who[4].want);
    fflush(b->log);
}
