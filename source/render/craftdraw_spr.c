// craftdraw_spr.c - part sprite lookup for craftdraw*.c (by name, by part def; cached).
#include <string.h>
#include "craftdraw_int.h"
#include "../gfx/sprites.h"

// ---- sprite lookup -------------------------------------------------------
#define CD_NAMES 48
static struct { const char *name; int idx; } s_named[CD_NAMES];
static int s_nnamed;
static int s_partSpr[P_COUNT];
static int s_partSprReady;

int cd_sprite(const char *name) {
    int i, idx;
    for (i = 0; i < s_nnamed; i++)
        if (s_named[i].name == name || strcmp(s_named[i].name, name) == 0) return s_named[i].idx;
    idx = spr_parts_find(name);
    if (idx >= gfx_sheet_count(SHEET_PARTS)) idx = -1;
    if (s_nnamed < CD_NAMES) { s_named[s_nnamed].name = name; s_named[s_nnamed].idx = idx; s_nnamed++; }
    return idx;
}

int cd_part_sprite(int def) {
    if (def < 0 || def >= P_COUNT) return -1;
    if (!s_partSprReady) {
        int n = gfx_sheet_count(SHEET_PARTS);
        for (int i = 0; i < P_COUNT; i++) {
            int k = g_parts[i].sprite ? spr_parts_find(g_parts[i].sprite) : -1;
            s_partSpr[i] = (k >= 0 && k < n) ? k : -1;
        }
        s_partSprReady = n > 0;   // retry later if the atlas was not loaded yet
        if (!s_partSprReady) return -1;
    }
    return s_partSpr[def];
}

