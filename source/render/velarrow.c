// velarrow.c - see velarrow.h.
#include <math.h>

#include "velarrow.h"
#include "../gfx/draw.h"

void velarrow_draw(float x, float y, float ang) {
    const float dx = -sinf(ang), dy = -cosf(ang), px = -dy, py = dx;   // way it points, and across
    const float tipX = x + dx * 10.0f, tipY = y + dy * 10.0f;          // 20 px long, centred on (x, y)
    const float baseX = x + dx * 1.0f, baseY = y + dy * 1.0f, tailX = x - dx * 10.0f, tailY = y - dy * 10.0f;
    const uint32_t dark = RGBA(6, 8, 14, 200), white = RGBA(255, 255, 255, 240);
    draw_line(tailX, tailY, baseX, baseY, 5.0f, dark);
    draw_tri(tipX + dx * 1.8f, tipY + dy * 1.8f, baseX + px * 7.0f - dx * 1.0f, baseY + py * 7.0f - dy * 1.0f,
             baseX - px * 7.0f - dx * 1.0f, baseY - py * 7.0f - dy * 1.0f, dark);
    draw_line(tailX, tailY, baseX, baseY, 2.5f, white);
    draw_tri(tipX, tipY, baseX + px * 5.5f, baseY + py * 5.5f, baseX - px * 5.5f, baseY - py * 5.5f, white);
}
