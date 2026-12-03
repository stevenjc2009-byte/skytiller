// net_relay_warp.c - the world clock and the one rule for warp (docs/MULTIPLAYER.md).
#include "net/net_relay_int.h"

// Must equal world_warp_levels in sim/world.c (tests/test_net_relay.c compares them).
static const float k_levels[RL_WARP_COUNT] = { 1, 2, 3, 4, 10, 50, 100, 500, 1000, 10000, 100000 };

double rl_warp_mult(int level) {
    if (level < 0) level = 0;
    if (level >= RL_WARP_COUNT) level = RL_WARP_COUNT - 1;
    return (double)k_levels[level];
}

// Warp level now for a world at time t.
//  - Flying players ask: the level is the lowest of min(want, can) over them.
//  - Players who are not flying never hold it back, except through a lower canLevel.
//  - Nobody flying: 1x.
//  - Never past the smallest stopAt of the connected players: while the next 1/10 s at the level
//    would pass it, step the level down.
static int level_at(const NetRelay *r, double t) {
    int i, lvl = 255, flying = 0;
    double stop = 1e300;
    for (i = 1; i <= NET_PLAYERS; i++) {
        const RlSlot *s = &r->slot[i];
        int lim;
        if (!s->connected) continue;
        lim = s->can;
        if (s->scene == NET_SCENE_FLY) {
            flying = 1;
            if (s->want < lim) lim = s->want;
        }
        if (lim < lvl) lvl = lim;
        if (s->stopAt < stop) stop = s->stopAt;
    }
    if (!flying) return 0;
    if (lvl > RL_WARP_COUNT - 1) lvl = RL_WARP_COUNT - 1;
    while (lvl > 0 && t + 0.1 * rl_warp_mult(lvl) > stop) lvl--;
    return lvl;
}

uint8_t relay_warp_now(const NetRelay *r) { return (uint8_t)level_at(r, r->time); }

// World time runs only while somebody is connected, in pieces of at most 0.1 s of real time so the
// level is re-decided often enough never to run past a stopAt.
void rl_clock_advance(NetRelay *r, uint32_t now) {
    uint32_t dt;
    if (!r->started) { r->started = 1; r->lastStep = now; return; }
    dt = now - r->lastStep;
    r->lastStep = now;
    if (dt > 1000) dt = 1000;                       // the process was stopped: do not jump the world
    if (relay_players(r) == 0) return;
    while (dt > 0) {
        uint32_t piece = dt > 100 ? 100 : dt;
        r->time += (double)piece * 0.001 * rl_warp_mult(level_at(r, r->time));
        dt -= piece;
    }
}
