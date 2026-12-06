// tapmute.c - see tapmute.h.
#include "tapmute.h"

static struct { float x, y, w, h; int disabled; } s_box[TAPMUTE_MAX];
static int s_n, s_full;

void tapmute_clear(void) { s_n = s_full = 0; }

void tapmute_add(float x, float y, float w, float h, int disabled) {
    if (s_n == TAPMUTE_MAX) {
        s_full = 1;
        return;
    }
    s_box[s_n].x = x;
    s_box[s_n].y = y;
    s_box[s_n].w = w;
    s_box[s_n].h = h;
    s_box[s_n].disabled = disabled != 0;
    s_n++;
}

int tapmute_silent(int px, int py) {
    if (s_full) return 0;
    for (int i = s_n - 1; i >= 0; i--)
        if ((float)px >= s_box[i].x && (float)px < s_box[i].x + s_box[i].w && (float)py >= s_box[i].y &&
            (float)py < s_box[i].y + s_box[i].h)
            return s_box[i].disabled;
    return 0;
}
