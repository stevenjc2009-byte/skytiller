// net_sync_clock.c - the shared clock and the shared time warp (docs/MULTIPLAYER.md, Time and warp).
//
// Physics speeds (1x .. 4x): the relay's time is guessed from the newest CLOCK and my time is slewed to
// it by at most 5 %. Rails warp: my time only ever runs up to the newest CLOCK, never past it, so a stop
// the relay honours can not be overshot here however late its messages are.
#include <math.h>
#include "net/net_sync_int.h"
#include "sim/remote.h"
#include "sim/world_int.h"

#define SLEW 0.05
#define SLEW_GAIN 0.5           // 1/s
#define JUMP_S 1.0
#define JOIN_MS 5000u          // this long after a join ...
#define JOIN_ERR_S 0.05         // ... a smaller error is enough to set the clock
#define RAILS_LAG 0.1           // s real time: how far behind the newest CLOCK rails warp runs
#define OFF_DRIFT 0.05          // ms a sample: lets the offset follow a slow drift of the two crystals
#define HORIZON_S 4.0           // real seconds of warp checked ahead for events
#define WARP_TX_MS 250
#define WARP_RECON_MS 1500      // a CLOCK this long after my WARP that does not show it: the relay never took it, send it again
#define STOP_NEAR 0.5           // s before an event the wish for warp is dropped
#define OFF_JUMP_MS 2000.0

static double mult_of(int lvl) { return (double)world_warp_levels[lvl < world_warp_count ? lvl : 0]; }

void ns_clock_reset(NetSync *s) {
    s->haveClock = s->haveOff = 0;
    s->rttMin = s->rttN = 0;
    s->offMs = s->offRaw = 0.0;
    s->lockThrottle = 0;
}

// A relay clock value arrived now. sentMs != 0: my own ping time it answers.
void ns_clock_seen(NetSync *s, uint32_t relayMs, double t, uint32_t sentMs) {
    double off = (double)(int32_t)(relayMs - s->now);
    if (sentMs) {
        uint32_t rtt = s->now - sentMs;
        if (rtt < 10000 && (!s->rttN || rtt < s->rttMin)) s->rttMin = rtt;
        s->rttN++;
        if (s->rttN % 30 == 0 && rtt < 10000) s->rttMin = rtt;      // the way changed: look again
    }
    if (!s->haveOff || fabs(off - s->offRaw) > OFF_JUMP_MS) { s->offRaw = off; s->haveOff = 1; }
    else if (off > s->offRaw) s->offRaw = off;                      // a faster message: less delay in it
    else s->offRaw -= OFF_DRIFT;
    s->offMs = s->offRaw + 0.5 * (double)s->rttMin;
    if (s->haveClock && (int32_t)(relayMs - s->clkMs) < 0) return;  // out of order
    s->clkMs = relayMs;
    s->clkTime = t;
    s->lastT = t;
    s->haveClock = 1;
}

void ns_on_clock(NetSync *s, const uint8_t *d, size_t n) {
    NetR r;
    uint32_t ms;
    double t;
    uint8_t lvl, held, want[NET_PLAYERS + 1];
    int p;
    nr_init(&r, d, n);
    ms = nr_u32(&r);
    t = nr_f64(&r);
    lvl = nr_u8(&r);
    held = nr_u8(&r);
    for (p = 1; p <= NET_PLAYERS; p++) {
        want[p] = nr_u8(&r);
        if (want[p] >= world_warp_count && want[p] != 255) r.err = 1;
    }
    if (r.err || held > NET_PLAYERS || lvl >= world_warp_count || t < 0.0 || t > 1e15) { s->bad++; return; }
    if (s->haveClock && (int32_t)(ms - s->clkMs) < 0) return;
    s->warpNow = lvl;
    s->heldBy = held;
    for (p = 1; p <= NET_PLAYERS; p++) s->who[p].want = want[p];
    s->clockRx = s->now;
    ns_clock_seen(s, ms, t, 0);
}

void ns_on_pong(NetSync *s, const uint8_t *d, size_t n) {
    NetR r;
    uint32_t mine, ms;
    double t;
    nr_init(&r, d, n);
    mine = nr_u32(&r);
    ms = nr_u32(&r);
    t = nr_f64(&r);
    if (r.err || t < 0.0 || t > 1e15) { s->bad++; return; }
    ns_clock_seen(s, ms, t, mine);
}

int ns_relay_time(const NetSync *s, double *t) {
    double ahead;
    if (!s->haveClock || s->state != NS_ON) return 0;
    ahead = ((double)(int32_t)(s->now - s->clkMs) + s->offMs) * 0.001;
    if (ahead < 0.0) ahead = 0.0;
    *t = s->clkTime + (s->warpNow <= WORLD_PHYS_WARP_MAX ? ahead * mult_of(s->warpNow) : 0.0);
    return 1;
}

double netsync_dt(NetSync *s, double dt) {
    World *w = s->w;
    Craft *a;
    double rt, err, f;
    int lvl;
    if (!w) return dt;
    if (s->state == NS_OFF || s->state == NS_REFUSED) return dt;
    if (!ns_relay_time(s, &rt)) {          // alone until the relay is found again
        if (s->everOn) w->warpIndex = 0;
        s->lockThrottle = 0;
        return dt;
    }
    a = w->active >= 0 && w->crafts[w->active].alive ? &w->crafts[w->active] : NULL;
    s->lockThrottle = s->warpNow > WORLD_PHYS_WARP_MAX;
    if (s->lockThrottle && a) {            // pressed while the warp order was on its way
        a->throttle = 0.0f;
        a->rcsX = a->rcsY = 0.0f;
    }
    lvl = world_clamp_warp(w, s->warpNow);
    if (lvl < s->warpNow && s->lockThrottle) lvl = 0;   // I can not follow: the relay hears it, then time is caught up
    w->warpIndex = lvl;
    if (lvl > WORLD_PHYS_WARP_MAX) {
        double adv = (s->clkTime - w->time) * (dt / RAILS_LAG < 1.0 ? dt / RAILS_LAG : 1.0);
        if (adv < 0.0) adv = 0.0;
        return adv / mult_of(lvl);
    }
    if (s->lockThrottle) return dt;
    err = rt - w->time;
    // A resent WELCOME tells an old time: the first seconds may start up to JUMP_S off, and slewing that away
    // takes 18 s. Right after a join it is set at once, if nothing of mine flies in physics that a jump would move.
    if (fabs(err) > JUMP_S * mult_of(lvl) ||
        (s->now - s->startMs < JOIN_MS && fabs(err) > JOIN_ERR_S * mult_of(lvl) && world_can_jump(w))) {
        world_jump(w, rt, 1);
        err = rt - w->time;
    }
    f = err * SLEW_GAIN / mult_of(lvl);
    if (f > SLEW) f = SLEW;
    if (f < -SLEW) f = -SLEW;
    return dt * (1.0 + f);
}

void netsync_want_warp(NetSync *s, uint8_t level) {
    s->want = level < world_warp_count ? level : (uint8_t)(world_warp_count - 1);
    s->evStop = 1e300;
}

int netsync_warp_asked(const NetSync *s, int *player) {
    int p, best = 0, who = 0;
    for (p = 1; p <= NET_PLAYERS && s->state == NS_ON; p++)
        if (p != s->player && s->who[p].connected && s->who[p].want != 255 && s->who[p].want > best) {
            best = s->who[p].want;
            who = p;
        }
    if (player) *player = who;
    return best > s->want ? best : 0;
}

void netsync_stop_at(NetSync *s, double t) {
    if (t != s->gameStop) s->evStop = 1e300;
    s->gameStop = t;
}

int netsync_engines_locked(const NetSync *s) { return s->lockThrottle; }

// World time at which warp must end for me; *event = 1 if something happens there, 0 = only checked so far.
static double next_stop(const NetSync *s, const Craft *a, int *event) {
    const World *w = s->w;
    double span = mult_of(s->want) * HORIZON_S, e, stop;
    Orbit o;
    int why;
    Craft tmp;
    *event = 0;
    if (span < 60.0) span = 60.0;
    stop = w->time + span;
    tmp.pos = a->pos;
    tmp.soi = a->soi;
    if (a->onRails) o = a->orbit;
    else if (orbit_from_state(&o, a->soi, g_bodies[a->soi].gm, v2d_sub(a->pos, body_pos(a->soi, w->time)),
                              v2d_sub(a->vel, body_vel(a->soi, w->time)), w->time) != 0) return w->time;
    tmp.orbit = o;
    e = world_next_stop(&tmp, w->time, span, &why);
    if (e >= w->time && e < stop) { stop = e; *event = 1; }
    if (s->gameStop > w->time && s->gameStop < stop) { stop = s->gameStop; *event = 1; }
    return stop;
}

void ns_warp_tx(NetSync *s) {
    World *w = s->w;
    uint8_t b[16], can = (uint8_t)(world_warp_count - 1), want = 0;
    double stop = 1e300;
    int event = 0, changed;
    NetW o;
    const Craft *a = w && w->active >= 0 && w->crafts[w->active].alive && !w->crafts[w->active].remote ? &w->crafts[w->active] : NULL;
    // Riding / nothing to fly counts as not flying: never holds the other back, never asks for warp.
    uint8_t scene = s->scene != NET_SCENE_FLY || a ? s->scene : netsync_riding(s) >= 0 ? NET_SCENE_RIDE : NET_SCENE_LOBBY;
    if (scene == NET_SCENE_FLY) {
        can = (uint8_t)world_clamp_warp(w, world_warp_count - 1);
        if (s->want > can && s->warpNow <= WORLD_PHYS_WARP_MAX) s->want = can;
        want = s->want;
        if (want > WORLD_PHYS_WARP_MAX && (s->now - s->warpMs >= WARP_TX_MS || !s->warpSent || want != s->sentWant)) {
            stop = next_stop(s, a, &event);
            if (event && stop < s->evStop) s->evStop = stop;
        } else if (want > WORLD_PHYS_WARP_MAX) stop = s->sentStop;
        if (want > WORLD_PHYS_WARP_MAX) {
            if (s->evStop - w->time < STOP_NEAR) {              // there: 1x, and the player is told by the world
                netsync_want_warp(s, 0);
                want = 0;
                stop = 1e300;
                world_push_event(w, EV_WARP_STOP, a->pos, a->vel, 0.0f, w->active, WARP_WHY_ORBIT);
            }
        }
    } else if (w) can = (uint8_t)world_clamp_warp(w, world_warp_count - 1);
    changed = !s->warpSent || want != s->sentWant || can != s->sentCan || scene != s->sentScene || stop != s->sentStop;
    // WARP is sent on change only. The relay drops one over its rate limit without a word, and CLOCK says what it holds for each
    // player (255 = not flying): when that is not what I sent, a CLOCK taken well after the send proves it never got there.
    if (!changed && s->warpSent && s->player >= 1 && s->player <= NET_PLAYERS && (int32_t)(s->clockRx - s->warpMs) >= WARP_RECON_MS) {
        uint8_t shows = s->sentScene == NET_SCENE_FLY ? (uint8_t)(s->sentWant < world_warp_count ? s->sentWant : world_warp_count - 1) : 255;
        changed = s->who[s->player].want != shows;
    }
    if (!changed) return;
    nw_init(&o, b, sizeof b);
    nw_u8(&o, want);
    nw_u8(&o, can);
    nw_f64(&o, stop);
    nw_u8(&o, scene);
    if (netlink_put(s->link, NM_WARP, b, o.n, 1) != 0) return;
    s->warpSent = 1;
    s->warpMs = s->now;
    s->sentWant = want;
    s->sentCan = can;
    s->sentStop = stop;
    s->sentScene = scene;
}
