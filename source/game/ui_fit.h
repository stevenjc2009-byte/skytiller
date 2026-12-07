// ui_fit.h - fitting small-font text into a width budget, header-only (tests/test_audit_auui3.c).
// The small font is monospaced, 6 px a letter (gfx/font.h FONT_SMALL_W).
#ifndef SKY_UI_FIT_H
#define SKY_UI_FIT_H

#include <string.h>

#define UIF_LETTER_PX 6

// Whole letters that fit in px.
static inline int uif_letters(float px) { return px < (float)UIF_LETTER_PX ? 0 : (int)(px / (float)UIF_LETTER_PX); }

// src into dst (cap bytes), at most maxCh letters. A longer text is cut back to the last whole word that fits
// (a cut at a space reads better than a cut mid-word); one long word is cut at maxCh. Returns the length.
static inline int uif_clip(char *dst, int cap, const char *src, int maxCh) {
    int n = (int)strlen(src), k;
    if (cap <= 0) return 0;
    if (maxCh > cap - 1) maxCh = cap - 1;
    if (maxCh < 0) maxCh = 0;
    if (n > maxCh) {
        n = maxCh;
        for (k = n; k > 0 && src[k] != ' '; k--) {}   // src[k] is the first letter dropped: a space there = clean cut
        if (k > 0) n = k;
        while (n > 0 && src[n - 1] == ' ') n--;
    }
    memcpy(dst, src, (size_t)n);
    dst[n] = 0;
    return n;
}

// Launch-site strip (builder_site_draw.c): names of the other players' crafts stand above their berths. The pitch
// between berths shrinks with the craft (80 px .. 20 px), so neighbours alternate between two rows (uif_stagger_row)
// and a name may be as wide as two pitches less a gap of 2 px.
#define UIF_STAGGER_PX 10.0f
static inline int uif_stagger_row(int berth) { return berth & 1; }
static inline int uif_name_letters(float pitchPx) { return uif_letters(2.0f * pitchPx - 2.0f); }

#endif
