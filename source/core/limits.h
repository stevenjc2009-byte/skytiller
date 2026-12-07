// limits.h - counts how often a hard pool / budget limit is hit (draw objects, effects),
// so things vanishing silently shows up in the log and the debug overlay.
// Pure logic (host-tested): the caller supplies the clock and does the logging.
#ifndef SKY_LIMITS_H
#define SKY_LIMITS_H

typedef enum { LIM_DRAW = 0, LIM_FX, LIM_COUNT } LimitKind;

void limit_reset(void);
// Record `n` refused items of this kind (n >= 1).
void limit_hit(LimitKind kind, int n);
// Lifetime total of refused items of this kind.
unsigned limit_total(LimitKind kind);
// Rate-limited report: returns 1 (and fills the counts since the last report) when something
// was hit and at least 1 s has passed since the last report; otherwise 0.
int limit_report_due(double now, unsigned *draw, unsigned *fx);

// GPU command buffer room, in 32-bit words: 1 while one more flush may still be queued with
// `margin` words left over for what bypasses the draw budget (clip, scene switch, frame end).
// A full buffer is a hard crash (GPUCMD_Add breaks), never a silent drop.
#define LIM_CMD_MARGIN 4096    // words kept for clip, scene switch and frame end (outside the draw budget)
#define LIM_CMD_UI_KEEP 8192   // more words kept for the panels while draw_keep_ui() is on
int limit_cmd_room(unsigned used, unsigned size, unsigned margin);

#endif
