"""Parts v3 - command: thimble lander can, duet and citadel capsules, speck / beacon / oracle probe cores."""
import numpy as np
from .common import *
from .detail import *
from .p_cmd import cone_body, outline_panel, POD_HULL, FOIL, ABL

ORANGE = (232, 112, 40)


def _lamp(cv, x, y, col, clip=None, r=0.7):
    m = cv.mask().circle(x, y, r)
    if clip is not None:
        m = m & clip
    cv.flat(m, col)


def _vents(cv, x0, y0, x1, y1, n, clip, f=0.5):
    for k in range(n):
        y = y0 + k * (y1 - y0) / max(n - 1, 1)
        cv.mul(cv.mask().rect(x0, y, x1, y + 0.7) & clip, f)


def _box(cv, x0, y0, x1, y1, base, foil=False, seed=1):
    m = cv.mask().rect(x0, y0, x1, y1)
    cv.fill(m, base, xr=((x0 + x1) / 2, (x1 - x0) / 2))
    if foil:
        cv.noise(m.erode(0.6), 0.16, seed, 1)
    return m


def pod_thimble():
    w, h = px(1.2), px(1.2)
    cv = Cv(w, h)
    cx = w / 2
    ct = 9.0  # collar half width: 18 px
    hb = w / 2
    sh = 12.0  # shoulder height
    rows = [(0, ct), (2.5, ct)]
    for i in range(1, 9):  # quarter-ellipse shoulder
        t = i / 8
        rows.append((2.5 + (sh - 2.5) * np.sin(t * np.pi / 2), ct + (hb - ct) * (1 - np.cos(t * np.pi / 2)) ** 0.7))
    rows += [(h - 3, hb), (h, hb)]
    body = cone_body(cv, cx, rows).smooth(0.3)
    cv.fill(body, POD_HULL, xr=(cx, w / 2))
    inner = body.erode(0.7)
    brushed(cv, inner, 0.03, 61)
    # collar ring
    band(cv, 0, 3.0, inner, (176, 180, 186), xr=(cx, ct))
    bolt_ring(cv, cx, ct, 1.5, 6, 0.3, inner)
    weld(cv, 3.0, inner, 0.7)
    # shoulder darker for roundness, base flange
    cv.mul(cv.mask().rect(0, 3.0, w, 6.0) & inner, 0.94)
    base = cv.mask().rect(0, h - 3.2, w, h) & body
    cv.fill(base, (150, 154, 160), xr=(cx, w / 2), outline=False)
    cv.mul(cv.mask().rect(0, h - 3.6, w, h - 3.0) & inner, 0.66)
    bolt_ring(cv, cx, w / 2 - 2.5, h - 1.6, 7, 0.4, inner)
    body_area = cv.mask().rect(0, 3.0, w, h - 3.2) & inner
    # big window, rounded, centre-left
    gl = cv.mask().rrect(cx - 12.5, 9.0, cx + 2.5, 22.0, 4.0) & body_area
    cv.mul(gl, 0.6)
    gi = cv.mask().rrect(cx - 11.0, 10.5, cx + 1.0, 20.5, 3.2) & body_area
    cv.flat(gi, (40, 50, 64))
    cv.lighten(cv.mask().line([(cx - 9.5, 18.5), (cx - 4.5, 12.0)], 1.4) & gi, 0.3)
    cv.lighten(cv.mask().rect(cx - 12.5, 21.4, cx + 2.5, 22.0) & gl, 0.2)
    # hatch with handle on the right
    outline_panel(cv, [(cx + 5.0, 8.0), (cx + 15.0, 8.0), (cx + 15.0, 26.0), (cx + 5.0, 26.0)], body_area, 0.72)
    cv.mul(cv.mask().rect(cx + 6.5, 17.0, cx + 9.5, 18.2) & body_area, 0.55)
    for y in (10.0, 22.5):
        cv.mul(cv.mask().rect(cx + 13.4, y, cx + 14.8, y + 2.0) & body_area, 0.7)
    # lower panel line and tiny lamp
    weld(cv, 26.8, body_area, 0.82)
    _lamp(cv, cx - 12.5, 30.0, ORANGE, body_area, 0.9)
    cv.mul(cv.mask().rect(cx - 8.0, 29.2, cx - 1.0, 30.4) & body_area, 0.6)
    return cv.finish()


def pod_duet():
    w, h = px(2.0), px(1.6)
    cv = Cv(w, h)
    cx = w / 2
    ct, hb = 19.0, w / 2
    rows = [(0, ct), (4.0, ct), (6.0, ct + 3.0), (h - 5.0, hb - 0.8), (h - 4.9, hb), (h, hb)]
    body = cone_body(cv, cx, rows).smooth(0.35)
    cv.fill(body, POD_HULL, xr=(cx, w / 2))
    inner = body.erode(0.7)
    brushed(cv, inner, 0.03, 71)
    band(cv, 0, 4.0, inner, (178, 182, 188), xr=(cx, ct))
    bolt_ring(cv, cx, ct, 2.0, 8, 0.32, inner)
    weld(cv, 6.0, inner, 0.7)
    cone = cv.mask().rect(0, 6.0, w, h - 5.0) & inner

    def hw_at(y):
        return ct + 3.0 + (hb - 0.8 - ct - 3.0) * (y - 6.0) / (h - 11.0)

    ths = angles(10, 0.05, 0.95)
    gen_lines(cv, cone, cx, ct + 3.0, hb - 0.8, 6.0, h - 5.0, ths, 0.9)
    weld(cv, 25.0, cone, 0.84)
    rng = np.random.RandomState(12)
    th2 = [0] + ths + [np.pi]
    for i in range(len(th2) - 1):
        poly = [(cyl_x(cx, hw_at(6.0), th2[i]), 6.0), (cyl_x(cx, hw_at(6.0), th2[i + 1]), 6.0),
                (cyl_x(cx, hw_at(h - 5), th2[i + 1]), h - 5.0), (cyl_x(cx, hw_at(h - 5), th2[i]), h - 5.0)]
        tone(cv, cv.mask().poly(poly) & cone, 1 + rng.uniform(-0.035, 0.035))
    # two trapezoid windows side by side with a hatch frame around them
    outline_panel(cv, [(cx - 20.0, 12.0), (cx + 20.0, 12.0), (cx + 24.0, 34.0), (cx - 24.0, 34.0)], cone, 0.78)
    window(cv, [(cx - 16.5, 15.0), (cx - 3.0, 15.0), (cx - 3.5, 27.0), (cx - 19.0, 27.0)], cone)
    window(cv, [(cx + 3.0, 15.0), (cx + 16.5, 15.0), (cx + 19.0, 27.0), (cx + 3.5, 27.0)], cone)
    cv.mul(cv.mask().rect(cx - 6, 30.0, cx + 6, 31.2) & cone, 0.58)
    for sx in (-1, 1):  # hinge blocks and RCS quad
        cv.mul(cv.mask().rect(cx + sx * 21.0 - 1.0, 17.0, cx + sx * 21.0 + 1.0, 20.0) & cone, 0.7)
    rcs_quad(cv, cx - hw_at(10.0) + 2.2, 10.0, 0.7, -1)
    rcs_quad(cv, cx + hw_at(10.0) - 2.2, 10.0, 0.7, 1)
    # orange accent stripe, aft band and shield lip
    cv.flat(cv.mask().rect(0, h - 11.0, w, h - 9.2) & cone, ORANGE)
    cv.mul(cv.mask().rect(0, h - 9.2, w, h - 8.6) & cone, 0.7)
    lip = cv.mask().rect(0, h - 5.0, w, h) & body
    cv.fill(lip, (132, 136, 142), xr=(cx, w / 2), outline=False)
    cv.mul(cv.mask().rect(0, h - 5.4, w, h - 4.8) & inner, 0.62)
    bolt_ring(cv, cx, hb - 2.0, h - 2.4, 11, 0.4, inner)
    return cv.finish()


def pod_citadel():
    w, h = px(3.0), px(2.6)
    cv = Cv(w, h)
    cx = w / 2
    ct, hb = 19.0, w / 2
    rows = [(0, ct), (5.0, ct)]
    for i in range(1, 11):  # gently bulged flank (convex)
        t = i / 10
        rows.append((5.0 + (h - 12.0 - 5.0) * t, ct + 4.0 + (hb - ct - 4.0) * np.sin(t * np.pi / 2) ** 1.15))
    rows += [(h - 11.0, hb), (h, hb)]
    body = cone_body(cv, cx, rows).smooth(0.4)
    cv.fill(body, POD_HULL, xr=(cx, w / 2))
    inner = body.erode(0.7)
    brushed(cv, inner, 0.028, 81)
    band(cv, 0, 5.0, inner, (176, 180, 186), xr=(cx, ct))
    bolt_ring(cv, cx, ct, 2.5, 8, 0.34, inner)
    weld(cv, 5.0, inner, 0.7)
    cone = cv.mask().rect(0, 5.0, w, h - 11.0) & inner
    # panel seams: rings + generators, faint per-panel tone
    ring_y = (24.0, 42.0, 60.0)
    for y in ring_y:
        weld(cv, y, cone, 0.84)
    ths = angles(13, 0.04, 0.96)
    for th in ths:
        cv.mul(cv.mask().line([(cyl_x(cx, ct + 4.0, th), 5.0), (cyl_x(cx, hb, th), h - 11.0)], 0.5) & cone, 0.9)
    rng = np.random.RandomState(14)
    for i in range(len(ths) + 1):
        for j in range(len(ring_y) + 1):
            if rng.rand() < 0.5:
                a0 = ([0] + ths + [np.pi])[i]
                a1 = ([0] + ths + [np.pi])[i + 1]
                ys = [5.0, *ring_y, h - 11.0]
                tone(cv, cv.mask().rect(cx - hb * 1.0, ys[j], cx + hb, ys[j + 1]).poly(
                    [(cyl_x(cx, hb, a0), ys[j]), (cyl_x(cx, hb, a1), ys[j]), (cyl_x(cx, hb, a1), ys[j + 1]),
                     (cyl_x(cx, hb, a0), ys[j + 1])]) & cone, 1 + rng.uniform(-0.03, 0.03)) if False else None
    # three windows in an arc, big hatch frame
    outline_panel(cv, [(cx - 22.0, 22.0), (cx + 22.0, 22.0), (cx + 26.0, 56.0), (cx - 26.0, 56.0)], cone, 0.78)
    window(cv, [(cx - 18.0, 27.0), (cx - 8.0, 27.0), (cx - 8.5, 38.0), (cx - 20.0, 38.0)], cone)
    window(cv, [(cx - 6.0, 25.0), (cx + 6.0, 25.0), (cx + 6.0, 38.0), (cx - 6.0, 38.0)], cone)
    window(cv, [(cx + 8.0, 27.0), (cx + 18.0, 27.0), (cx + 20.0, 38.0), (cx + 8.5, 38.0)], cone)
    cv.mul(cv.mask().rect(cx - 7, 47.0, cx + 7, 48.4) & cone, 0.58)
    for sx in (-1, 1):
        cv.mul(cv.mask().rect(cx + sx * 24.0 - 1.2, 28.0, cx + sx * 24.0 + 1.2, 32.0) & cone, 0.7)
        cv.mul(cv.mask().rect(cx + sx * 24.0 - 1.2, 46.0, cx + sx * 24.0 + 1.2, 50.0) & cone, 0.7)
    # RCS quads on the shoulders (two each side) and small stencil rectangles
    for y in (16.0, 40.0):
        rcs_quad(cv, cx - (ct + 4.0 + (hb - ct - 4.0) * np.sin((y - 5) / (h - 16.0) * np.pi / 2) ** 1.15) + 2.6, y, 0.75, -1)
        rcs_quad(cv, cx + (ct + 4.0 + (hb - ct - 4.0) * np.sin((y - 5) / (h - 16.0) * np.pi / 2) ** 1.15) - 2.6, y, 0.75, 1)
    for k in range(3):
        cv.mul(cv.mask().rect(cx - 36 + k * 3.0, 60.0 + 2.5, cx - 35 + k * 3.0, 60.0 + 4.5) & cone, 0.55)
    _lamp(cv, cx + 34.0, 64.0, ORANGE, cone, 1.0)
    # accent stripe, lower band, shield skirt
    cv.flat(cv.mask().rect(0, h - 17.0, w, h - 14.4) & cone, ORANGE)
    cv.mul(cv.mask().rect(0, h - 14.4, w, h - 13.6) & cone, 0.7)
    cv.mul(cv.mask().rect(0, h - 11.6, w, h - 10.8) & inner, 0.62)
    lip = cv.mask().rect(0, h - 11.0, w, h) & body
    cv.fill(lip, (128, 132, 138), xr=(cx, w / 2), outline=False)
    cv.noise(lip, 0.06, 83, 1)
    for x in range(8, w - 6, 8):
        cv.mul(cv.mask().rect(x, h - 10.0, x + 0.7, h - 1.0) & lip.erode(0.5), 0.66)
    bolt_ring(cv, cx, hb - 2.5, h - 5.5, 15, 0.45, inner)
    return cv.finish()


def _probe_base(cv, w, h, base=(150, 154, 160)):
    m = cv.mask().rect(0, 0, w, h)
    cv.fill(m, base, xr=(w / 2, w / 2))
    return m


def probe_speck():
    w, h = px(0.6), px(0.4)
    cv = Cv(w, h)
    m = _probe_base(cv, w, h, (176, 180, 186))
    inner = m.erode(0.8)
    # foil sides, grey centre box with a dark lens and a lamp
    for x0, x1 in ((0, 5.0), (w - 5.0, w)):
        fm = cv.mask().rect(x0, 0, x1, h)
        cv.fill(fm, FOIL, xr=((x0 + x1) / 2, 2.5), outline=False)
        cv.noise(fm, 0.18, 4, 1)
    cv.mul(cv.mask().rect(0, 0, w, h) - cv.mask().rect(0.8, 0.8, w - 0.8, h - 0.8), 0.78)
    mid = cv.mask().rect(5.0, 0, w - 5.0, h) & inner
    cv.mul(cv.mask().rect(5.0, 0, 5.7, h), 0.7)
    cv.mul(cv.mask().rect(w - 5.7, 0, w - 5.0, h), 0.7)
    cx = w / 2
    cv.mul(cv.mask().circle(cx - 1.0, h / 2, 3.0) & inner, 0.55)
    cv.flat(cv.mask().circle(cx - 1.0, h / 2, 2.0) & inner, (22, 26, 34))
    cv.lighten(cv.mask().circle(cx - 1.8, h / 2 - 0.8, 0.6) & inner, 0.5)
    _lamp(cv, cx + 3.2, h / 2 - 1.8, (232, 80, 60), inner, 0.6)
    _vents(cv, cx + 1.8, h / 2 + 0.2, cx + 4.2, h / 2 + 2.4, 2, mid, 0.5)
    return cv.finish()


def probe_beacon():
    w, h = px(2.0), px(0.7)
    cv = Cv(w, h)
    cx = w / 2
    m = _probe_base(cv, w, h, (190, 194, 200))
    inner = m.erode(0.8)
    brushed(cv, inner, 0.03, 91)
    # foil end blocks
    for x0, x1 in ((0, 11.0), (w - 11.0, w)):
        fm = cv.mask().rect(x0, 0, x1, h)
        cv.fill(fm, FOIL, xr=((x0 + x1) / 2, 5.5), outline=False)
        cv.noise(fm, 0.16, 7, 1)
        cv.mul(cv.mask().rect(x0 + 2.0, 0, x0 + 2.6, h) & fm, 0.75)
    cv.mul(cv.mask().rect(10.4, 0, 11.4, h), 0.65)
    cv.mul(cv.mask().rect(w - 11.4, 0, w - 10.4, h), 0.65)
    cv.mul(cv.mask().rect(0, 0, w, h) - cv.mask().rect(0.8, 0.8, w - 0.8, h - 0.8), 0.78)
    # central guidance ring: a dark lens in a bolted collar
    ring = cv.mask().circle(cx, h / 2, 8.2) & inner & cv.mask().rect(0, 2.0, w, h - 2.0)
    cv.fill(ring, (120, 124, 130), xr=(cx, 8.2))
    cv.flat(cv.mask().circle(cx, h / 2, 5.4) & ring, (28, 34, 46))
    cv.flat(cv.mask().circle(cx, h / 2, 3.2) & ring, (46, 62, 86))
    cv.lighten(cv.mask().circle(cx - 1.5, h / 2 - 1.5, 1.0) & ring, 0.5)
    bolt_ring(cv, cx, 7.0, h / 2, 4, 0.3, ring, 0.3, 0.7)
    # flanking avionics boxes with vents, lamps
    for sx in (-1, 1):
        x0 = cx + sx * 11.0 - (6.0 if sx < 0 else 0)
        bx = cv.mask().rect(x0, 3.0, x0 + 6.0, h - 3.0) & inner
        cv.fill(bx, (170, 174, 180), xr=(x0 + 3, 3), outline=False)
        _vents(cv, x0 + 1.0, 4.4, x0 + 5.0, h - 7.0, 3, bx, 0.55)
        _lamp(cv, x0 + 3.0, h - 6.0, (80, 220, 120) if sx < 0 else (232, 80, 60), bx, 0.7)
    for sx in (-1, 1):  # side star-tracker eyes beside the foil
        cv.flat(cv.mask().circle(cx + sx * 25.0, h / 2, 2.2) & inner, (30, 36, 46))
        cv.lighten(cv.mask().circle(cx + sx * 25.0 - 0.6, h / 2 - 0.7, 0.6) & inner, 0.5)
    cv.mul(cv.mask().rect(11.4, h - 3.0, w - 11.4, h - 2.4) & inner, 0.7)
    return cv.finish()


def probe_oracle():
    w, h = px(3.0), px(0.9)
    cv = Cv(w, h)
    cx = w / 2
    m = _probe_base(cv, w, h, (176, 180, 186))
    inner = m.erode(0.8)
    brushed(cv, inner, 0.03, 101)
    cv.mul(cv.mask().rect(0, 0, w, h) - cv.mask().rect(0.8, 0.8, w - 0.8, h - 0.8), 0.78)
    # central computer block, dark with grille and lamps
    core = cv.mask().rect(cx - 15.0, 2.5, cx + 15.0, h - 2.5) & inner
    cv.fill(core, (96, 100, 108), xr=(cx, 15.0), outline=True)
    _vents(cv, cx - 12.5, 5.0, cx + 2.5, h - 9.0, 5, core, 0.45)
    for i in range(5):
        _lamp(cv, cx + 6.0 + i * 1.8, 6.0 + (i % 2) * 2.4, ((80, 220, 120), (232, 180, 60), (232, 80, 60), (80, 180, 232), (80, 220, 120))[i], core, 0.6)
    cv.flat(cv.mask().circle(cx + 9.0, h - 8.5, 2.8) & core, (28, 34, 46))
    cv.lighten(cv.mask().circle(cx + 8.2, h - 9.3, 0.7) & core, 0.5)
    # foil blocks next to the core
    for sx in (-1, 1):
        x0 = cx + sx * 18.0 - (11.0 if sx < 0 else 0)
        fm = cv.mask().rect(x0, 2.5, x0 + 11.0, h - 2.5) & inner
        cv.fill(fm, FOIL, xr=(x0 + 5.5, 5.5), outline=False)
        cv.noise(fm, 0.16, 9 + sx, 1)
        cv.mul(fm - fm.erode(0.6), 0.75)
    # outer rows of small boxes: vented, lit, dark lens
    for sx in (-1, 1):
        ox = cx + sx * (29.0 + 8.0)  # box centre
        for k, (dx, wd) in enumerate(((0, 8.0), (10.0, 5.5))):
            x0 = cx + sx * (31.0 + dx) - (wd if sx < 0 else 0)
            bx = cv.mask().rect(x0, 3.0, x0 + wd, h - 3.0) & inner
            cv.fill(bx, (200, 203, 208) if k == 0 else (150, 154, 160), xr=(x0 + wd / 2, wd / 2), outline=True)
            if k == 0:
                _vents(cv, x0 + 1.2, 5.0, x0 + wd - 1.2, h - 8.0, 4, bx, 0.5)
            else:
                cv.flat(cv.mask().circle(x0 + wd / 2, h / 2, 1.8) & bx, (28, 34, 46))
                cv.lighten(cv.mask().circle(x0 + wd / 2 - 0.6, h / 2 - 0.7, 0.5) & bx, 0.5)
        _lamp(cv, cx + sx * 21.0, h - 4.2, (232, 80, 60) if sx < 0 else (80, 220, 120), inner, 0.6)
    cv.mul(cv.mask().rect(0, h - 3.0, w, h - 2.4) & inner, 0.7)
    return cv.finish()
