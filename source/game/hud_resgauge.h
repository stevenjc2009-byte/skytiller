// hud_resgauge.h - which of GAS / ORE the bottom HUD's fourth gauge column shows, header-only
// (tests/test_audit_auui3.c). The column is 62 px wide: one gauge. A craft that carries both (ion
// tug with a drill) gets the one it is working with, never a flicker:
//   an ion engine burning       -> GAS  (flight-critical, drains)
//   a drill running, or one that stopped less than HRG_HOLD_FRAMES ago -> ORE (the player watches it fill)
//   otherwise (both idle)       -> GAS  (the flight resource; ORE is cargo)
// The resource not shown is drawn as a 2 px strip under the main bar (hud_gauges.c) so it is never hidden.
#ifndef SKY_HUD_RESGAUGE_H
#define SKY_HUD_RESGAUGE_H

enum { HRG_NONE = 0, HRG_GAS, HRG_ORE };

#define HRG_HOLD_FRAMES 150   // ~5 s at 30 fps: ORE stays up after the drill stops

static inline int hrg_pick(int hasGas, int hasOre, int ionBurning, int drillRecent) {
    if (hasGas && hasOre) return ionBurning ? HRG_GAS : drillRecent ? HRG_ORE : HRG_GAS;
    return hasGas ? HRG_GAS : hasOre ? HRG_ORE : HRG_NONE;
}

#define HRG_BURN_FRAMES 30    // ~1 s: an ion burn that pulses (throttle tapped) still counts as burning

// 1 while `lastRun` is less than `hold` frames before `now` (lastRun < 0: never). Frame counters only grow:
// a counter that went back (new flight) is not recent.
static inline int hrg_recent(long now, long lastRun, long hold) {
    return lastRun >= 0 && now >= lastRun && now - lastRun < hold;
}

#endif
