// mapview_act.h - the CRAFTS list's scroll and tap decisions, header-only, no 3DS headers
// (tests/test_audit_aumap.c). mapview_list.c holds the state (MvaList) and calls these:
//   mva_touch  every frame the list is open: drag scrolls a row at a time, a lift without a drag
//              picks the row under the finger. Returns that row's position in the list, or -1.
//   mva_keep   EVERY frame the list is open, finger or no finger: a new selection is scrolled
//              into view and the top row is kept inside the list. (It used to run only while a
//              finger was on the list, so a list that shrank showed no rows, and a list opened
//              with the selected craft below the rows moved under the first finger that
//              touched it - the tap then picked another row than the one drawn.)
#ifndef SKY_MAPVIEW_ACT_H
#define SKY_MAPVIEW_ACT_H

typedef struct {
    int top;        // first row shown
    int lastSel;    // selection already scrolled to (-1 = none yet)
    int drag, moved, ly, lyLast;   // finger on the list
} MvaList;

static inline int mva_clamp_top(int top, int n, int rows) {
    if (top > n - rows) top = n - rows;
    if (top < 0) top = 0;
    return top;
}

// own = a finger that started on this list; inList = this touch-down is on the rows; ty = finger y.
// Rows are rh tall from y row0. Returns the list position to pick (0..n-1) or -1.
static inline int mva_touch(MvaList *s, int n, int rows, float rh, float row0, int own, int inList, int down,
                            int held, int ty) {
    int pos = -1;
    if (!own) { s->drag = 0; return -1; }
    if (down && inList) { s->drag = 1; s->moved = 0; s->ly = s->lyLast = ty; }
    else if (s->drag && held) {
        int d = (ty - s->ly) / (int)rh;
        s->lyLast = ty;
        if (d != 0) { s->top -= d; s->ly += d * (int)rh; s->moved = 1; s->top = mva_clamp_top(s->top, n, rows); }
    } else if (s->drag) {
        int r = (int)(((float)s->lyLast - row0) / rh);
        if (!s->moved && r >= 0 && r < rows && s->top + r < n) pos = s->top + r;
        s->drag = 0;
    }
    return pos;
}

// cur = position of the selected craft in the list (-1 = not in it), sel = its id.
static inline void mva_keep(MvaList *s, int n, int rows, int cur, int sel) {
    if (sel != s->lastSel && cur >= 0) {   // a new selection is scrolled into view
        if (cur < s->top) s->top = cur;
        if (cur >= s->top + rows) s->top = cur - rows + 1;
        s->lastSel = sel;
    }
    s->top = mva_clamp_top(s->top, n, rows);
}

#endif
