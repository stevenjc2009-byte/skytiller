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
//  - A race counts down: 1x.
// *held: the player whose choice or stop decided the level, 0 = nobody (or the race).
static int level_at(const NetRelay *r, double t, int *held) {
    int i, lvl = 255, flying = 0, stopBy = 0;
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
        if (lim < lvl) { lvl = lim; *held = i; }
        if (s->stopAt < stop) { stop = s->stopAt; stopBy = i; }
    }
    if (!flying) { *held = 0; return 0; }
    if (r->race.state == NET_RACE_RUN && t < r->race.start) { *held = 0; return 0; }
    if (lvl > RL_WARP_COUNT - 1) lvl = RL_WARP_COUNT - 1;
    while (lvl > 0 && t + 0.1 * rl_warp_mult(lvl) > stop) { lvl--; *held = stopBy; }
    return lvl;
}

uint8_t relay_warp_now(const NetRelay *r) {
    int held;
    return (uint8_t)level_at(r, r->time, &held);
}

int rl_clock_bytes(const NetRelay *r, uint32_t now, uint8_t *b, size_t cap) {
    NetW w;
    int i, held = 0, lvl = level_at(r, r->time, &held);
    nw_init(&w, b, cap);
    nw_u32(&w, now);
    nw_f64(&w, r->time);
    nw_u8(&w, (uint8_t)lvl);
    nw_u8(&w, (uint8_t)held);
    for (i = 1; i <= NET_PLAYERS; i++) {
        const RlSlot *s = &r->slot[i];
        nw_u8(&w, !s->connected || s->scene != NET_SCENE_FLY ? 255
                  : s->want < RL_WARP_COUNT ? s->want : RL_WARP_COUNT - 1);
    }
    return (int)w.n;
}

// World time runs only while somebody is connected, in pieces of at most 0.1 s of real time so the
// level is re-decided often enough never to run past a stopAt.
void rl_clock_advance(NetRelay *r, uint32_t now) {
    uint32_t dt;
    int held;
    if (!r->started) { r->started = 1; r->lastStep = now; return; }
    dt = now - r->lastStep;
    r->lastStep = now;
    if (dt > 1000) dt = 1000;                       // the process was stopped: do not jump the world
    if (relay_players(r) == 0) return;
    while (dt > 0) {
        uint32_t piece = dt > 100 ? 100 : dt;
        r->time += (double)piece * 0.001 * rl_warp_mult(level_at(r, r->time, &held));
        dt -= piece;
    }
}
