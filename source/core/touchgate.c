// touchgate.c - see touchgate.h.
#include "touchgate.h"

static int s_on;

int touchgate_covered(unsigned open, int layer) {
    if (layer < 0) layer = 0;
    if (layer >= 31) return 0;
    return (open >> (layer + 1)) != 0u;
}

void touchgate_set(int on) { s_on = on != 0; }
int touchgate_on(void) { return s_on; }
void touchgate_for(unsigned open, int layer) { s_on = touchgate_covered(open, layer); }
