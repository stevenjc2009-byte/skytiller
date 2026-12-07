// paint_pat_dump.c - prints the paint patterns and colours of source/sim/paint.h for tools/art/paint_preview.py,
// so the picture is drawn from the game's own table. Build: gcc -std=c99 -I source -o <out> this.c
#include <stdio.h>
#include "sim/paint.h"

int main(void) {
    int c[3];
    for (int k = 0; k <= PAINT_COLORS; k++) {
        paint_rgb((uint8_t)k, 0.0f, c);
        printf("colour %d %s %d %d %d\n", k, paint_name(k), c[0], c[1], c[2]);
    }
    for (int pat = 0; pat < PAINT_PATTERNS; pat++) {
        PaintRect r[PAINT_RECTS_MAX];
        int n = paint_pattern_rects(pat, r);
        printf("pattern %d %s %d\n", pat, paint_pattern_name(pat), n);
        for (int i = 0; i < n; i++) printf("rect %.4f %.4f %.4f %.4f %d\n", (double)r[i].u0, (double)r[i].v0, (double)r[i].u1, (double)r[i].v1, r[i].slot);
    }
    return 0;
}
