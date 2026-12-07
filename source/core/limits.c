// limits.c - see limits.h
#include "limits.h"

static unsigned s_total[LIM_COUNT];
static unsigned s_pending[LIM_COUNT];
static double s_lastReport = -1.0e9;

void limit_reset(void) {
    int i;
    for (i = 0; i < LIM_COUNT; i++) s_total[i] = s_pending[i] = 0;
    s_lastReport = -1.0e9;
}

void limit_hit(LimitKind kind, int n) {
    if (kind >= LIM_COUNT || n <= 0) return;
    s_total[kind] += (unsigned)n;
    s_pending[kind] += (unsigned)n;
}

unsigned limit_total(LimitKind kind) {
    return (kind < LIM_COUNT) ? s_total[kind] : 0u;
}

int limit_report_due(double now, unsigned *draw, unsigned *fx) {
    if (s_pending[LIM_DRAW] == 0 && s_pending[LIM_FX] == 0) return 0;
    if (now - s_lastReport < 1.0) return 0;
    s_lastReport = now;
    *draw = s_pending[LIM_DRAW];
    *fx = s_pending[LIM_FX];
    s_pending[LIM_DRAW] = s_pending[LIM_FX] = 0;
    return 1;
}

int limit_cmd_room(unsigned used, unsigned size, unsigned margin) {
    return used <= size && size - used > margin;
}
