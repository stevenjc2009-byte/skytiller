// check_sprites.c - host check (art agent): every g_parts[].sprite must be found by spr_parts_find,
// have gfx/parts/<name>.png, and that PNG must be round(w * PPM) x round(h * PPM) pixels.
// Build + run from the repo root:
//   gcc -std=gnu11 -Wall -Wextra -o check_sprites tools/art/check_sprites.c -lm && ./check_sprites
#include <math.h>
#include <stdio.h>
#include "../../source/sim/parts.c"
#include "../../source/gfx/sprite_names.c"

static int png_size(const char *path, unsigned *w, unsigned *h) {
    unsigned char b[24];
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    size_t n = fread(b, 1, sizeof b, f);
    fclose(f);
    if (n < 24 || b[1] != 'P' || b[2] != 'N' || b[3] != 'G') return 0;
    *w = (unsigned)b[16] << 24 | (unsigned)b[17] << 16 | (unsigned)b[18] << 8 | b[19];
    *h = (unsigned)b[20] << 24 | (unsigned)b[21] << 16 | (unsigned)b[22] << 8 | b[23];
    return 1;
}

int main(void) {
    int bad = 0, ok = 0;
    for (int i = 0; i < P_COUNT; i++) {
        const PartDef *d = &g_parts[i];
        char path[256];
        unsigned w, h, ew, eh;
        if (!d->sprite) { printf("MISSING sprite field: part %d\n", i); bad++; continue; }
        if (spr_parts_find(d->sprite) < 0) { printf("NOT IN ATLAS: %s\n", d->sprite); bad++; }
        snprintf(path, sizeof path, "gfx/parts/%s.png", d->sprite);
        if (!png_size(path, &w, &h)) { printf("NO FILE: %s\n", path); bad++; continue; }
        ew = (unsigned)lroundf(d->w * PARTS_PX_PER_M);
        eh = (unsigned)lroundf(d->h * PARTS_PX_PER_M);
        if (w != ew || h != eh) { printf("SIZE %s: %ux%u, want %ux%u\n", d->sprite, w, h, ew, eh); bad++; }
        else ok++;
    }
    printf("%d parts ok, %d problems\n", ok, bad);
    return bad ? 1 : 0;
}
