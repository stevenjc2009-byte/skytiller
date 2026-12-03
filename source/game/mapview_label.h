// mapview_label.h - where a ship's name goes on the map: the first free place round its icon.
// Pure; host tests in tests/test_maplabel.c.
#ifndef SKY_MAPVIEW_LABEL_H
#define SKY_MAPVIEW_LABEL_H

#include <math.h>
#include "../core/vec.h"

#define MVL_H 8.0f            // a name is one 8 px line
#define MVL_ROWS 7            // rows tried above / below

typedef struct { float x0, y0, x1, y1; } MvBox;

// The box (x0,y0)-(x1,y1) keeps off all n boxes (2 px beside, 1 px over / under).
static inline int mvl_free(const MvBox *b, int n, float x0, float y0, float x1, float y1) {
    int i;
    for (i = 0; i < n; i++)
        if (x0 < b[i].x1 + 2.0f && x1 > b[i].x0 - 2.0f && y0 < b[i].y1 + 1.0f && y1 > b[i].y0 - 1.0f) return 0;
    return 1;
}

// Top left corner for a name w px wide beside an icon at p that reaches `up` px: above, below,
// beside it, then further out. On a screen sw wide, y 2..yMax; keeps off the boxes a and b.
// 0 = no room.
static inline int mvl_place(const MvBox *a, int na, const MvBox *b, int nb, Vec2f p, float up, float w,
                            float sw, float yMax, Vec2f *out) {
    int i, k;
    for (i = 0; i < 5 * MVL_ROWS; i++)
        for (k = 0; k < 6; k++) {
            int r = i % MVL_ROWS;
            float side = up - 4.0f + 40.0f * (float)(i / MVL_ROWS);   // beside: further out each round
            // above / below; then right / left of the icon, r rows up or down
            float row = 10.0f * (float)((r + 1) / 2) * ((r & 1) ? -1.0f : 1.0f);
            float x = k < 2 ? p.x - w * 0.5f : (k & 1) ? p.x - side - w : p.x + side;
            float y = k == 0 ? p.y - up - 10.0f * (float)r : k == 1 ? p.y + up - MVL_H + 1.0f + 10.0f * (float)r
                    : p.y - 4.0f + (k < 4 ? row : -row);
            if (x + w > sw - 2.0f) x = sw - 2.0f - w;
            if (x < 2.0f) x = 2.0f;
            if (y > yMax) y = yMax;
            if (y < 2.0f) y = 2.0f;
            if (!mvl_free(a, na, x, y, x + w, y + MVL_H) || !mvl_free(b, nb, x, y, x + w, y + MVL_H)) continue;
            *out = v2f(x, y);
            return 1;
        }
    return 0;
}

// The end of a line from a name at q (w px wide) toward its icon at p; 0 = the name is close
// enough to need none.
static inline int mvl_leader(Vec2f q, float w, Vec2f p, float up, Vec2f *end) {
    *end = v2f(clampf(p.x, q.x, q.x + w), clampf(p.y, q.y, q.y + MVL_H));
    return hypotf(end->x - p.x, end->y - p.y) > up + 4.0f;
}

#endif
