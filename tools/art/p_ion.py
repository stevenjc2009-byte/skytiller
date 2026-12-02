"""FEAT-4 ion parts: the Halo Ion engine (1.2 x 1.0 m) and the Gas Flask (1.2 x 0.8 m).
Same brushed-metal style as the other engines; no plume here (that is an fx in render/craftdraw_fx.c)."""
from .common import *
from .detail import *
from .p_eng import mount, PLATE

GRID = (46, 50, 62)       # dark molybdenum-looking ion optics
GLOW = (92, 140, 230)     # faint blue where the beam leaves the grid
COPPER = (176, 118, 78)   # power-processing coils


def eng_ion():
    """Aft mount, a square power-processing box with coil bands and cooling fins, a gas feed line, and
    a shallow dished grid plate at the bottom that the beam leaves through."""
    w, h = px(1.2), px(1.0)
    cv = Cv(w, h)
    cx = w / 2
    # grid housing: short bell-ish cup at the bottom, dark dished plate across its mouth
    cup = cv.mask().poly([(cx - 9.0, 14.0), (cx + 9.0, 14.0), (cx + 14.5, h - 3.0), (cx - 14.5, h - 3.0)])
    cv.fill(cup, (120, 124, 130), xr=(cx, 14.5))
    brushed(cv, cup.erode(0.6), 0.02, 41)
    plate = cv.mask().ellipse(cx - 14.5, h - 6.0, cx + 14.5, h - 0.4)
    cv.fill(plate, GRID, xr=(cx, 14.5))
    for i in range(7):   # grid apertures
        gx = cx - 11.0 + i * 22.0 / 6
        cv.fill(cv.mask().circle(gx, h - 3.2, 0.9), GLOW, outline=False, flat=True)
    cv.fill(cv.mask().rect(cx - 14.5, h - 3.6, cx + 14.5, h - 3.0) & cup, (90, 94, 102), xr=(cx, 14.5), outline=False)
    # power-processing box with fins
    box = cv.mask().rrect(cx - 13.5, 2.4, cx + 13.5, 15.0, 1.0)
    cv.fill(box, (178, 182, 188), xr=(cx, 13.5))
    brushed(cv, box.erode(0.6), 0.025, 42)
    for fy in (5.2, 8.0, 10.8, 13.2):
        cv.mul(cv.mask().rect(cx - 13.5, fy, cx + 13.5, fy + 0.7) & box, 0.7)
    for sx in (-1, 1):   # copper coil drums on both sides
        drum(cv, cx + sx * 12.0 - 2.4, 5.0, cx + sx * 12.0 + 2.4, 13.0, COPPER, 0.9, rings=(7.0, 10.0))
    # xenon feed line from the top, down the side into the cup
    pipe(cv, [(cx + 5.0, 2.4), (cx + 5.0, 8.0), (cx + 2.5, 14.0)], 1.4, (168, 172, 178))
    pipe(cv, [(cx - 5.0, 2.4), (cx - 5.0, 7.0), (cx - 2.5, 14.0)], 1.0, (120, 124, 130))
    mount(cv, cx, 2.4, w)
    return cv.finish()


def gas_flask():
    """Squat high-pressure gas bottle: domed cylinder in a bolted cradle, pale blue band, valve boss."""
    w, h = px(1.2), px(0.8)
    cv = Cv(w, h)
    cx, hw = w / 2, w / 2
    body = cv.mask().rrect(1.0, 1.6, w - 1.0, h - 1.6, 7.0)
    cv.fill(body, (196, 200, 206), xr=(cx, hw - 1.0))
    brushed(cv, body.erode(0.6), 0.02, 43)
    cv.fill(cv.mask().rect(0, h * 0.40, w, h * 0.56) & body.erode(0.6), GLOW, xr=(cx, hw), outline=False)
    for y in (h * 0.22, h * 0.78):   # cradle straps
        cv.mul(cv.mask().rect(0, y - 0.6, w, y + 0.6) & body, 0.62)
        cv.lighten(cv.mask().rect(0, y + 0.6, w, y + 1.2) & body, 0.2)
    cv.fill(cv.mask().rrect(cx - 3.0, 0.0, cx + 3.0, 2.8, 0.6), PLATE, xr=(cx, 3.0))   # valve boss
    cv.fill(cv.mask().rrect(cx - 3.0, h - 2.8, cx + 3.0, h, 0.6), PLATE, xr=(cx, 3.0))
    cv.lighten(cv.mask().circle(cx - hw * 0.4, h * 0.3, 2.2) & body, 0.3)
    return cv.finish()


GROUP = [('eng_ion', eng_ion), ('gas_flask', gas_flask)]
