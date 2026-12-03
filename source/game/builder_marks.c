// builder_marks.c - two small marks over the design: the centre of mass (a quartered disc) and the line
// the first engines push along (an arrow). Pushing through the disc = it flies straight.
#include "builder.h"
#include "game.h"
#include "../gfx/draw.h"
#include "../gfx/font.h"
#include "../sim/design_info.h"
#include "../ui/ui.h"

#define C_MASS RGB(255, 214, 64)
#define C_PUSH RGB(255, 96, 208)
#define C_DARK RGB(16, 18, 24)

static void disc(float x, float y, float r) {
    draw_circle(x, y, r + 1.0f, C_DARK);
    draw_circle(x, y, r, C_MASS);
    draw_rect(x, y - r + 1.0f, r - 1.0f, r - 1.0f, C_DARK);   // top right and bottom left quarters
    draw_rect(x - r + 1.0f, y, r - 1.0f, r - 1.0f, C_DARK);
}

static void arrow(float x, float tip, float tail) {   // tip and tail: screen y
    float s = tip < tail ? 1.0f : -1.0f;
    draw_line(x, tail, x, tip + s * 4.0f, 2.0f, C_PUSH);
    draw_tri(x - 4.0f, tip + s * 6.0f, x + 4.0f, tip + s * 6.0f, x, tip, C_PUSH);
}

void bld_draw_marks(const Camera *cam) {
    const Craft *bp = &g_game.blueprint;
    float mx, my, tx, ty, dir;
    if (!design_com(bp, &mx, &my)) return;
    Vec2f m = camera_to_screen(cam, v2d((double)mx, (double)my));
    if (design_thrust(bp, &tx, &ty, &dir)) {
        Vec2f t = camera_to_screen(cam, v2d((double)tx, (double)ty));
        // from just below the nozzles to past the centre of mass (the other way for a pusher upside down)
        if (dir > 0.0f) arrow(t.x, (m.y < t.y ? m.y : t.y) - 16.0f, t.y + 6.0f);
        else arrow(t.x, (m.y > t.y ? m.y : t.y) + 16.0f, (m.y < t.y ? m.y : t.y) - 10.0f);
    }
    disc(m.x, m.y, 4.0f);
}

void bld_draw_marks_key(float x, float y, float x2) {
    draw_panel(x, y, 54.0f, 12.0f, RGBA(10, 12, 16, 215), RGBA(255, 255, 255, 40));
    disc(x + 9.0f, y + 6.0f, 3.0f);
    font_draw(x + 34.0f, y + 6.0f, 1.0f, C_MASS, FONT_CENTER | FONT_VCENTER, "MASS");
    draw_panel(x2 - 54.0f, y, 54.0f, 12.0f, RGBA(10, 12, 16, 215), RGBA(255, 255, 255, 40));
    arrow(x2 - 47.0f, y + 1.0f, y + 11.0f);
    font_draw(x2 - 22.0f, y + 6.0f, 1.0f, C_PUSH, FONT_CENTER | FONT_VCENTER, "THRUST");
}
