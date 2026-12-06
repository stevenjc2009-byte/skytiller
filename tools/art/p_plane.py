"""Parts v2 - planes (FEAT-1, 2026-12-02): wings and an all-moving tail flap seen side-on as airfoil
profiles (leading edge at the top = the craft's nose end, drawn for the RIGHT side), and two
air-breathing jets: a mount plate, a nacelle with side intake scoops, a hot section and a dark
converging nozzle (no rocket bell)."""
import numpy as np
from .common import *
from .detail import *

SKIN = (214, 217, 222)
CHAR = hexc('4A4E54')


def _airfoil(w, h, x0, n=40, root=False):
    """4-digit-style thickness (thickest at 30 % chord) across the strip x0..w, chord top->bottom.
    root: flat on the hull side (x0) and the whole thickness bulging outward, like a wing root seen
    side-on; else symmetric about the strip's middle."""
    cx, hw = (x0 + w) / 2.0, (w - x0) / 2.0 - 0.3
    left, right = [], []
    for i in range(n + 1):
        t = i / n
        th = 5 * 0.2 * (0.2969 * np.sqrt(t) - 0.126 * t - 0.3516 * t ** 2 + 0.2843 * t ** 3 - 0.1036 * t ** 4)
        k = th / 0.1
        y = 0.4 + t * (h - 0.8)
        if root:
            left.append((x0, y))
            right.append((x0 + 2 * hw * max(k, 0.12), y))
        else:
            left.append((cx - hw * k, y))
            right.append((cx + hw * k, y))
    return left + right[::-1], cx, hw


def _wing(wm, hm, flap=True, rail=True, ribs=(), seed=3):
    w, h = px(wm), px(hm)
    cv = Cv(w, h)
    x0 = 0.0   # the root edge on the sprite's edge: an inset left a see-through column (a seam at the hull)
    pts, cx, hw = _airfoil(w, h, x0, root=rail)
    body = cv.mask().poly(pts).smooth(0.25)
    cv.fill(body, SKIN, xr=(cx, hw), outline=False)
    brushed(cv, body, 0.03, seed)
    inner = body.erode(0.5)
    cv.mul(cv.mask().ellipse(cx - hw, 0.0, cx + hw, h * 0.07) & body, 0.8)        # leading-edge cap
    cv.lighten(cv.mask().line([(cx - hw * 0.35, h * 0.05), (cx - hw * 0.35, h * 0.62)], 0.5) & inner, 0.25)
    if flap:   # flap hinge line and a slightly darker flap behind it
        yf = h * 0.74
        cv.seam(cx - hw, yf, cx + hw, yf, inner, 0.45, 0.8)
        cv.mul(cv.mask().rect(0, yf + 0.6, w, h) & inner, 0.9)
    for t in ribs:
        cv.seam(cx - hw, h * t, cx + hw, h * t, inner, 0.35, 0.88)
    cv.mul(cv.mask().rect(0, h - 1.6, w, h) & body, 0.8)                           # thin trailing edge
    if rail:   # root mount rail on the hull side, with rivets
        r = cv.mask().rect(0, h * 0.04, 1.6, h * 0.90) & body
        cv.fill(r, (150, 154, 160), xr=(0.8, 0.8), outline=False)
        y = h * 0.08 + 2.0
        while y < h * 0.86 - 1.5:
            cv.rivet(0.8, y, 0.32)
            y += 6.0
    return cv.finish()


def wing_short():
    return _wing(0.3, 2.4, ribs=(0.36,), seed=11)


def wing_long():
    return _wing(0.4, 4.0, ribs=(0.24, 0.48), seed=12)


def elevator():
    """All-moving tail flap: it swings about its middle, so no root rail; a hinge pin at the pivot."""
    im = _wing(0.25, 1.2, flap=False, rail=False, seed=13)
    w, h = px(0.25), px(1.2)                        # im may have 1 or 2 output pixels per sprite pixel
    cv = Cv(w, h)
    cv.rgb[...] = np.asarray(im.resize((w * S, h * S), Image.NEAREST), np.float32)[..., :3]
    cv.al[...] = np.asarray(im.resize((w * S, h * S), Image.NEAREST))[..., 3] > 127
    pin = cv.mask().circle(w / 2.0, h / 2.0, 1.3)
    cv.fill(pin, (120, 124, 130), xr=(w / 2.0, 1.3), outline=False)
    cv.lighten(cv.mask().circle(w / 2.0 - 0.4, h / 2.0 - 0.4, 0.5), 0.4)
    return cv.finish()


def _jet(wm, hm, botm, seed):
    w, h = px(wm), px(hm)
    cv = Cv(w, h)
    cx = w / 2.0
    plate_h = max(2.4, h * 0.04)
    sc = max(2.0, w * 0.09)                # intake scoop depth either side
    cw = w / 2.0 - sc                       # casing half width
    y_hot, y_noz = h * 0.58, h * 0.74
    nb = px(botm) / 2.0 * 0.9               # nozzle exit half width
    # mount plate (stack node) with bolts
    plate = cv.mask().rrect(0.2, 0, w - 0.2, plate_h, 0.5)
    cv.fill(plate, (132, 136, 142), xr=(cx, w / 2.0), outline=False)
    bolt_ring(cv, cx, w / 2.0 - 0.4, plate_h * 0.5, max(5, int(w / 6)), 0.35, plate)
    # nacelle casing
    case = cv.mask().rrect(cx - cw, plate_h - 0.2, cx + cw, y_noz + 0.5, 1.0)
    cv.fill(case, SKIN, xr=(cx, cw), outline=False)
    brushed(cv, case, 0.03, seed)
    ci = case.erode(0.5)
    for t in (0.30, 0.46):
        cv.seam(cx - cw, h * t, cx + cw, h * t, ci, 0.45, 0.82)
    cv.seam(cx + cw * 0.35, plate_h + 1, cx + cw * 0.35, h * 0.46, ci, 0.35, 0.9)  # access panel edge
    # hot section: darker, slightly warm band of turbine casing with cooling rings
    hot = cv.mask().rect(0, y_hot, w, y_noz + 0.5) & case
    cv.fill(hot, (150, 146, 142), xr=(cx, cw), outline=False)
    k = 0
    y = y_hot + 1.5
    while y < y_noz - 0.5:
        cv.mul(cv.mask().rect(0, y, w, y + 0.6) & hot, 0.82 if k % 2 == 0 else 0.9)
        y += max(1.6, h * 0.025)
        k += 1
    weld(cv, y_hot, case)
    # side intake scoops: a wedge out of each side, dark mouth facing forward (up)
    y0, y1 = plate_h + h * 0.06, h * 0.40
    for sx in (-1, 1):
        xe = cx + sx * cw
        xo = cx + sx * (w / 2.0 - 0.3)
        sc_m = cv.mask().poly([(xe, y0 - 0.5), (xo, y0 + 1.0), (xo, y1 - h * 0.08), (xe, y1)])
        cv.fill(sc_m, (196, 200, 206), xr=(cx + sx * (cw + sc / 2.0), sc / 2.0 + 0.5), outline=False)
        mouth = cv.mask().poly([(xe, y0 - 0.2), (xo, y0 + 1.0), (xo, y0 + 2.6), (xe, y0 + 1.6)])
        cv.flat(mouth, (34, 37, 42), sc_m)
        cv.lighten(cv.mask().line([(xe, y0 - 0.4), (xo, y0 + 0.8)], 0.4) & sc_m, 0.4)   # lip
        cv.mul(cv.mask().line([(xe, y0 + 2.0), (xe, y1)], 0.5) & sc_m, 0.75)           # joint to casing
    # converging nozzle: dark charcoal petals narrowing to the exit
    noz = cv.mask().poly([(cx - cw + 0.4, y_noz), (cx + cw - 0.4, y_noz), (cx + nb, h - 0.6), (cx - nb, h - 0.6)])
    cv.fill(noz, CHAR, xr=(cx, cw), outline=False)
    n_pet = max(5, int(w / 5))
    for i in range(1, n_pet):
        t = i / n_pet
        xa, xb = cx - cw + 0.4 + (2 * cw - 0.8) * t, cx - nb + 2 * nb * t
        cv.mul(cv.mask().line([(xa, y_noz + 0.5), (xb, h - 0.8)], 0.4) & noz, 0.72)
    cv.lighten(cv.mask().rect(0, h - 1.6, w, h) & noz, 0.18)                       # exit lip
    cv.mul(cv.mask().rect(0, y_noz, w, y_noz + 0.9) & noz, 0.7)
    return cv.finish()


def jet_small():
    return _jet(1.2, 2.0, 0.9, 21)


def jet_big():
    return _jet(2.0, 3.2, 1.5, 22)


GROUP = [('wing_short', wing_short), ('wing_long', wing_long), ('elevator', elevator),
         ('jet_small', jet_small), ('jet_big', jet_big)]
