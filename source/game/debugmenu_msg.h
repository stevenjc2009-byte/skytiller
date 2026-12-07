// debugmenu_msg.h - the DEBUG MENU's one-line message under the buttons (debugmenu.c) when it is wider than the
// button column: the last space that leaves the first line within `cols` letters becomes a line break, so the
// text stays inside the column (and on the 320 px screen) in either hand. Pure, header-only: tests/test_ui_audit2.c.
#ifndef SKY_DEBUGMENU_MSG_H
#define SKY_DEBUGMENU_MSG_H

#include <string.h>

// Copies src into dst (n bytes, cut if longer). Returns the number of lines: 1, or 2 when a space was turned
// into '\n'. A text with no space to break at stays one line.
static inline int dbgm_wrap(char *dst, int n, const char *src, int cols) {
    int len, i;
    if (n <= 0) return 0;
    len = (int)strlen(src);
    if (len > n - 1) len = n - 1;
    memcpy(dst, src, (size_t)len);
    dst[len] = '\0';
    if (len <= cols) return 1;
    for (i = cols < len - 1 ? cols : len - 1; i > 0; i--)
        if (dst[i] == ' ') {
            dst[i] = '\n';
            return 2;
        }
    return 1;
}

#endif
