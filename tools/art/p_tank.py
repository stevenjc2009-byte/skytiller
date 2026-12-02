"""Parts v2 - propellant tanks. Each size is its own stage section: machined end rings, dome weld lines,
barrel welds every ~1.6 m with per-panel tone, raceway with clamps, intertank on the long 2/3 m tanks,
small fittings and decals only on some."""
import numpy as np
from .common import *
from .detail import *
from .mech import ribbed

TANK_HULL = hexc('EEF0F2')
RING = (200, 203, 208)

# per-size extras: raceway, intertank fraction (or None), decal kind, fittings
STYLE = {
    '1x1': dict(race=False, inter=None, decal=None, fit='vent'),
    '1x2': dict(race=True, inter=None, decal=None, fit='port'),
    '1x4': dict(race=True, inter=None, decal='band', fit=None),
    '2x1': dict(race=False, inter=None, decal=None, fit='feed'),
    '2x2': dict(race=True, inter=None, decal=None, fit='port'),
    '2x4': dict(race=True, inter=None, decal='stencil', fit=None),
    '2x6': dict(race=True, inter=0.46, decal=None, fit=None),
    '2x8': dict(race=True, inter=0.40, decal='stencil', fit=None),
    '3x2': dict(race=True, inter=None, decal=None, fit='feed'),
    '3x4': dict(race=True, inter=None, decal='band', fit='port'),
    '3x8': dict(race=True, inter=0.38, decal='flag', fit=None),
}


def raceway(cv, cx, hw, y0, y1, clip, wm, th=0.70 * np.pi):
    x = cyl_x(cx, hw, th)
    rw = max(1.8, M(0.04 * wm + 0.03))
    cv.mul(cv.mask().rect(x + rw / 2, y0, x + rw / 2 + 0.8, y1) & clip, 0.78)  # shadow (light from up-left)
    bar = cv.mask().rect(x - rw / 2, y0, x + rw / 2, y1) & clip
    cv.fill(bar, (214, 217, 222), xr=(x, rw / 2), outline=False)
    cv.mul(cv.mask().rect(x + rw / 2 - 0.5, y0, x + rw / 2, y1) & bar, 0.8)
    step = M(0.8)
    y = y0 + step * 0.5
    while y < y1 - 2:
        cv.mul(cv.mask().rect(x - rw / 2 - 0.6, y, x + rw / 2 + 0.6, y + 1.0) & clip, 0.6)
        y += step
    if wm >= 2.0:  # thin pressurisation line beside it
        x2 = x - rw - 1.4
        cv.mul(cv.mask().rect(x2 + 0.6, y0 + 2, x2 + 1.1, y1 - 2) & clip, 0.82)
        cv.lighten(cv.mask().rect(x2 - 0.1, y0 + 2, x2 + 0.6, y1 - 2) & clip, 0.3)


def intertank(cv, cx, hw, y0, y1, inner, xr):
    m = cv.mask().rect(0, y0, cv.w, y1) & inner
    cv.fill(m, (168, 172, 178), xr=xr, outline=False)
    ribbed(cv, m, int(hw / 1.6), 0.22, xr=xr)
    for y in (y0, y1 - 1.6):
        band(cv, y, y + 1.6, inner, RING, xr=xr)
    bolt_ring(cv, cx, hw, y0 + 0.8, int(hw / 2.4), 0.32, inner)
    bolt_ring(cv, cx, hw, y1 - 0.8, int(hw / 2.4), 0.32, inner)
    vx = cyl_x(cx, hw, 0.32 * np.pi)  # umbilical / vent door
    door = cv.mask().rect(vx - 2.2, y0 + 3.2, vx + 2.2, y1 - 3.2) & inner
    cv.fill(door, (190, 194, 200), xr=xr, outline=False)
    cv.mul((door - door.erode(0.5)), 0.6)


def decal(cv, kind, cx, hw, y, inner):
    if kind == 'band':  # thin dark identification band
        cv.mul(cv.mask().rect(0, y, cv.w, y + M(0.05)) & inner, 0.62)
    elif kind == 'stencil':  # small stencilled marks (unreadable text blocks)
        x = cyl_x(cx, hw, 0.42 * np.pi)
        for k, ln in enumerate((5.0, 3.4, 4.2)):
            cv.mul(cv.mask().rect(x, y + k * 1.7, x + ln, y + k * 1.7 + 0.9) & inner, 0.5)
    elif kind == 'flag':  # our own small flag: white field, grey ring, orange dot
        x = cyl_x(cx, hw, 0.40 * np.pi)
        f = cv.mask().rect(x, y, x + 7, y + 4.6) & inner
        cv.flat(f, (236, 237, 240))
        cv.mul((cv.mask().ellipse(x + 1.6, y + 0.8, x + 5.4, y + 3.8) - cv.mask().ellipse(x + 2.4, y + 1.4, x + 4.6, y + 3.2)) & f, 0.45)
        cv.flat(cv.mask().circle(x + 3.5, y + 2.3, 0.8) & f, (232, 112, 40))
        cv.mul(f - f.erode(0.4), 0.85)


def fitting(cv, kind, cx, hw, y, inner):
    if kind == 'vent':
        x = cyl_x(cx, hw, 0.62 * np.pi)
        v = cv.mask().circle(x, y, 2.3) & inner
        cv.fill(v, (170, 174, 180), xr=(x, 2.3), outline=False)
        cv.mul(v - v.erode(0.5), 0.66)
        cv.mul(cv.mask().circle(x, y, 0.9) & inner, 0.45)
    elif kind == 'port':
        x = cyl_x(cx, hw, 0.30 * np.pi)
        p = cv.mask().rrect(x - 2.9, y - 2.1, x + 2.9, y + 2.1, 0.6) & inner
        cv.fill(p, (178, 182, 188), xr=(x, 2.9), outline=False)
        cv.mul(p - p.erode(0.5), 0.6)
        cv.mul(cv.mask().circle(x, y, 0.9) & inner, 0.5)
        for dx in (-2.0, 2.0):
            cv.rivet(x + dx, y, 0.3)
    elif kind == 'feed':
        x = cyl_x(cx, hw, 0.80 * np.pi)
        pipe(cv, [(x, y - M(0.25)), (x, cv.h - 2.4)], max(2.0, M(0.07)), (196, 200, 206), inner)
        flange(cv, x, y - M(0.25), 3.4, 1.4)


def tank(key, wm, hm):
    w, h = px(wm), px(hm)
    st = STYLE[key]
    cv = Cv(w, h)
    cx = w / 2
    hw = w / 2
    xr = (cx, hw)
    body = cv.mask().rrect(0, 0, w, h, 0.6)
    cv.fill(body, TANK_HULL, xr=xr)
    inner = body.erode(0.6)
    seed = sum(map(ord, key))
    brushed(cv, inner, 0.026, seed)
    rh = M(0.07)
    # dome welds; barrel sections between them, welded every ~1.6 m, each a slightly different tone
    dw = M(min(0.22 * wm, 0.34))
    y_top, y_bot = rh + dw, h - rh - dw
    inter = None
    if st['inter'] is not None:
        iy = h * st['inter']
        inter = (iy, iy + M(0.42))
    spans = [(y_top, y_bot)] if inter is None else [(y_top, inter[0] - dw), (inter[1] + dw, y_bot)]
    rng = np.random.RandomState(seed)
    for a, b in spans:
        n = max(1, int(round((b - a) / M(1.6))))
        cuts = [a + (b - a) * i / n for i in range(n + 1)]
        for i in range(n):
            sec = cv.mask().rect(0, cuts[i], w, cuts[i + 1]) & inner
            tone(cv, sec, 1 + rng.uniform(-0.03, 0.03))
            th = np.pi * rng.uniform(0.15, 0.85)  # longitudinal weld, staggered like brickwork
            gen_lines(cv, sec, cx, hw, hw, cuts[i], cuts[i + 1], [th], 0.9)
            if 0 < i:
                weld(cv, cuts[i], inner, 0.84)
        weld(cv, a, inner, 0.8)
        weld(cv, b, inner, 0.8)
    if inter is not None:
        weld(cv, inter[0] - dw, inner, 0.8)
        weld(cv, inter[1] + dw, inner, 0.8)
    # machined end rings with bolts (the stack joints)
    for y0 in (0, h - rh):
        band(cv, y0, y0 + rh, inner | cv.mask().rect(0, y0, w, y0 + rh) & body, RING, xr=xr)
        bolt_ring(cv, cx, hw, y0 + rh / 2, max(4, int(wm * 7)), 0.38, body)
    if inter is not None:
        intertank(cv, cx, hw, inter[0], inter[1], inner, xr)
    if st['race']:
        segs = [(rh + 1, h - rh - 1)] if inter is None else [(rh + 1, inter[0]), (inter[1], h - rh - 1)]
        for a, b in segs:
            raceway(cv, cx, hw, a, b, inner, wm)
    if st['decal']:
        decal(cv, st['decal'], cx, hw, y_top + M(0.25), inner)
    if st['fit']:
        fitting(cv, st['fit'], cx, hw, min(h * 0.55, y_bot - M(0.3)) if st['fit'] != 'vent' else y_top + M(0.18),
                inner)
    return cv.finish()


TANKS = [('1x1', 1.2, 1.2), ('1x2', 1.2, 2.4), ('1x4', 1.2, 4.8), ('2x1', 2, 1), ('2x2', 2, 2), ('2x4', 2, 4),
         ('2x6', 2, 6), ('2x8', 2, 8), ('3x2', 3, 2), ('3x4', 3, 4), ('3x8', 3, 8)]
