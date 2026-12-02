"""Parts v2 - power (2026-12-01 batch): solar tile / drum / folding wing / folding array, batteries,
fuel cell, isotope core, plus the deployed solar panel segment the renderer unfolds.
Radial parts are drawn for the RIGHT side: the mount edge is on the left (x = 0)."""
import numpy as np
from .common import *
from .detail import *

CELL = (34, 58, 118)        # solar cell blue
CELL_HI = (92, 132, 210)    # grid / sheen
FRAME = (196, 200, 206)
FOIL = hexc('C9A24E')
BOX = (112, 116, 122)       # dark structural housing
SKIN = (214, 217, 222)
YEL = (222, 186, 40)


def mount(cv, h, wd=2.6, y0=1.0, base=(128, 132, 138)):
    """Radial mount saddle on the left edge with two rivets."""
    m = cv.mask().rrect(0, y0, wd, h - y0, 0.6)
    cv.fill(m, base, xr=(wd / 2, wd / 2))
    for y in (y0 + 2.0, h - y0 - 2.0):
        cv.rivet(wd / 2, y, 0.38)
    return m


def cells(cv, m, nx, ny, x0, y0, x1, y1, sheen=True):
    """Solar cell field inside mask m: deep blue, light grid, a soft diagonal sheen (catches the light)."""
    cv.fill(m, CELL, flat=True, outline=False)
    for i in range(1, nx):
        x = x0 + (x1 - x0) * i / nx
        cv.flat(cv.mask().rect(x - 0.25, y0, x + 0.25, y1) & m, mix(CELL, CELL_HI, 0.55))
    for j in range(1, ny):
        y = y0 + (y1 - y0) * j / ny
        cv.flat(cv.mask().rect(x0, y - 0.25, x1, y + 0.25) & m, mix(CELL, CELL_HI, 0.55))
    if sheen:
        def f(u, x, y):
            d = (x - x0) / max(x1 - x0, 1) + (y - y0) / max(y1 - y0, 1) * 0.6
            return 1.0 + 0.45 * np.exp(-((d - 0.45) / 0.18) ** 2)
        cv.modulate(m, f)


def solar_tile():
    """Body-mounted tile: thin saddle, framed cell plate (edge-lit), 5 cell rows."""
    w, h = px(0.3), px(1.0)
    cv = Cv(w, h)
    mount(cv, h, 2.4, 2.0)
    fr = cv.mask().rrect(1.8, 0.6, w - 0.2, h - 0.6, 0.6)
    cv.fill(fr, FRAME, xr=((1.8 + w) / 2, (w - 2.0) / 2))
    c = cv.mask().rect(3.0, 1.8, w - 1.2, h - 1.8)
    cells(cv, c, 2, 6, 3.0, 1.8, w - 1.2, h - 1.8)
    return cv.finish()


def solar_drum():
    """Stack band of curved cells: machined rings top and bottom, cell columns foreshortened round the drum."""
    w, h = px(1.2), px(0.5)
    cv = Cv(w, h)
    cx, hw = w / 2, w / 2
    xr = (cx, hw)
    body = cv.mask().rrect(0, 0, w, h, 0.5)
    cv.fill(body, SKIN, xr=xr)
    inner = body.erode(0.6)
    rh = 2.4
    band(cv, 0, rh, body, (200, 203, 208), xr=xr)
    band(cv, h - rh, h, body, (200, 203, 208), xr=xr)
    bolt_ring(cv, cx, hw, rh / 2, 7, 0.32, body)
    bolt_ring(cv, cx, hw, h - rh / 2, 7, 0.32, body)
    cm = cv.mask().rect(0, rh + 0.6, w, h - rh - 0.6) & inner
    cv.fill(cm, CELL, xr=xr, outline=False)
    for th in angles(10, 0.0, 1.0)[:-1]:  # column gaps, bunched toward the limbs
        x = cyl_x(cx, hw, th + np.pi / 20)
        cv.mul(cv.mask().rect(x - 0.3, rh, x + 0.3, h - rh) & cm, 0.55)
    cv.lighten(cv.mask().rect(0, h / 2 - 0.25, w, h / 2 + 0.25) & cm, 0.25)
    cv.modulate(cm, lambda u, x, y: 1.0 + 0.7 * np.exp(-((u - 0.33) / 0.09) ** 2))  # sun glint
    return cv.finish()


def _stowed(wm, hm, n, drum):
    """Folding wing / array, stowed: mount, dark housing, accordion stack of panel edges (blue), hinge
    yoke on top, gold-foil drive box (array: a boom canister in the middle)."""
    w, h = px(wm), px(hm)
    cv = Cv(w, h)
    mount(cv, h, 2.6, 1.0)
    hous = cv.mask().rrect(2.0, 0.4, w - 0.2, h - 0.4, 0.8)
    cv.fill(hous, BOX, xr=((2.0 + w) / 2, (w - 2.2) / 2))
    inner = hous.erode(0.6)
    y0, y1 = 3.4, h - 3.4
    for j in range(n):  # folded panels seen edge-on: blue cell face strip + light frame edge
        a = y0 + (y1 - y0) * j / n
        b = y0 + (y1 - y0) * (j + 1) / n
        pm = cv.mask().rect(3.0, a + 0.4, w - 1.0, b - 0.3) & inner
        cv.fill(pm, CELL, xr=((3.0 + w) / 2, (w - 4.0) / 2), outline=False)
        cv.lighten(cv.mask().rect(3.0, a + 0.4, w - 1.0, a + 1.0) & pm, 0.45)
        cv.mul(cv.mask().rect(3.0, b - 0.8, w - 1.0, b - 0.3) & pm, 0.6)
    yk = cv.mask().rect(2.4, 0.4, w - 0.4, 2.8) & hous  # hinge yoke
    cv.fill(yk, FRAME, xr=((2.4 + w) / 2, (w - 2.8) / 2), outline=False)
    cv.rivet((2.4 + w) / 2, 1.6, 0.5)
    ft = cv.mask().rect(2.4, h - 2.8, w - 0.4, h - 0.4) & hous  # drive box (gold foil)
    cv.fill(ft, FOIL, xr=((2.4 + w) / 2, (w - 2.8) / 2), outline=False)
    cv.noise(ft, 0.16, int(wm * 100 + hm * 10), 1)
    if drum:
        dy = h * 0.5
        d = cv.mask().rrect(2.4, dy - 2.6, w - 0.4, dy + 2.6, 1.0)
        cv.fill(d, (176, 180, 186), xr=((2.4 + w) / 2, (w - 2.8) / 2))
        cv.mul(cv.mask().rect(2.4, dy - 0.3, w - 0.4, dy + 0.3) & d, 0.6)
    return cv.finish()


def solar_wing():
    return _stowed(0.3, 1.2, 5, False)


def solar_array():
    return _stowed(0.4, 1.6, 8, True)


def solar_panel():
    """One DEPLOYED panel segment, face on (1 x 1 m): light frame, 3 x 4 cells, hinge tabs left/right.
    The renderer stretches it to each segment's span and tints it by the sun."""
    w, h = px(1.0), px(1.0)
    cv = Cv(w, h)
    fr = cv.mask().rect(0, 0, w, h)
    cv.fill(fr, FRAME, flat=True, ow=1.0)
    c = cv.mask().rect(1.6, 1.6, w - 1.6, h - 1.6)
    cells(cv, c, 3, 4, 1.6, 1.6, w - 1.6, h - 1.6, sheen=False)
    for y in (h * 0.25, h * 0.75):  # hinge tabs
        cv.fill(cv.mask().rect(0, y - 1.2, 1.6, y + 1.2), (150, 154, 160), flat=True, outline=False)
        cv.fill(cv.mask().rect(w - 1.6, y - 1.2, w, y + 1.2), (150, 154, 160), flat=True, outline=False)
    cv.modulate(c, lambda u, x, y: 1.0 + 0.18 * np.sin((x * 0.6 + y * 0.35)))  # faint cell-to-cell tone
    return cv.finish()


def _batt_marks(cv, x, y, s, clip):
    """Small +/- terminal marks."""
    cv.flat(cv.mask().rect(x - 1.2 * s, y - 0.3 * s, x + 1.2 * s, y + 0.3 * s) & clip, (30, 30, 32))
    cv.flat(cv.mask().rect(x - 0.3 * s, y - 1.2 * s, x + 0.3 * s, y + 1.2 * s) & clip, (30, 30, 32))


def battery_pack():
    """Side battery: dark ribbed case on a saddle, yellow charge label, terminal cap."""
    w, h = px(0.3), px(0.8)
    cv = Cv(w, h)
    mount(cv, h, 2.4, 2.4)
    case = cv.mask().rrect(1.8, 1.0, w - 0.2, h - 1.0, 1.0)
    cv.fill(case, (88, 92, 100), xr=((1.8 + w) / 2, (w - 2.0) / 2))
    inner = case.erode(0.6)
    lab = cv.mask().rect(0, h * 0.36, w, h * 0.64) & inner
    cv.fill(lab, YEL, xr=((1.8 + w) / 2, (w - 2.0) / 2), outline=False)
    _batt_marks(cv, (2.0 + w) / 2, h * 0.5, 1.0, lab)
    for y in (3.2, 5.0, h - 5.0, h - 3.2):  # cooling ribs
        cv.mul(cv.mask().rect(0, y - 0.3, w, y + 0.3) & inner, 0.62)
    cv.fill(cv.mask().rect(2.6, 0, w - 1.0, 1.6), (176, 180, 186), xr=((2.6 + w) / 2, (w - 3.6) / 2))
    return cv.finish()


def _battery_ring(wm, hm, nmod):
    """Stack battery: bolted rings, dark band of cell modules (foreshortened), yellow tab strip, terminals."""
    w, h = px(wm), px(hm)
    cv = Cv(w, h)
    cx, hw = w / 2, w / 2
    xr = (cx, hw)
    body = cv.mask().rrect(0, 0, w, h, 0.5)
    cv.fill(body, (200, 203, 208), xr=xr)
    inner = body.erode(0.5)
    rh = max(2.0, h * 0.16)
    bolt_ring(cv, cx, hw, rh / 2, max(6, int(wm * 7)), 0.34, body)
    bolt_ring(cv, cx, hw, h - rh / 2, max(6, int(wm * 7)), 0.34, body)
    mods = cv.mask().rect(0, rh, w, h - rh) & inner
    cv.fill(mods, (78, 82, 90), xr=xr, outline=False)
    for k in range(1, nmod):  # module gaps, equally spaced in angle (bunch toward the limbs)
        x = cyl_x(cx, hw, np.pi * k / nmod)
        cv.mul(cv.mask().rect(x - 0.35, rh, x + 0.35, h - rh) & mods, 0.5)
    ty = h * 0.5
    strip = cv.mask().rect(0, ty - 1.4, w, ty + 1.4) & mods
    cv.fill(strip, YEL, xr=xr, outline=False)
    _batt_marks(cv, cyl_x(cx, hw, 0.42 * np.pi), ty, 0.9, strip)
    for th in angles(3, 0.15, 0.85):  # terminal posts on the top ring
        x = cyl_x(cx, hw, th)
        cv.fill(cv.mask().rect(x - 1.0, rh - 1.2, x + 1.0, rh + 0.4) & inner, (150, 154, 160), xr=(x, 1.0),
                outline=False)
    return cv.finish()


def battery_1():
    return _battery_ring(1.2, 0.4, 7)


def battery_2():
    return _battery_ring(2.0, 0.5, 11)


def fuelcell():
    """Fuel cell stack: white shell with silver end rings, a window of stacked plates (dark/light),
    feed pipes and a small vent on the right."""
    w, h = px(1.2), px(0.8)
    cv = Cv(w, h)
    cx, hw = w / 2, w / 2
    xr = (cx, hw)
    body = cv.mask().rrect(0, 0, w, h, 0.5)
    cv.fill(body, SKIN, xr=xr)
    inner = body.erode(0.6)
    brushed(cv, inner, 0.02, 61)
    rh = 2.6
    band(cv, 0, rh, body, (196, 199, 204), xr=xr)
    band(cv, h - rh, h, body, (196, 199, 204), xr=xr)
    bolt_ring(cv, cx, hw, rh / 2, 7, 0.34, body)
    bolt_ring(cv, cx, hw, h - rh / 2, 7, 0.34, body)
    wx0, wx1 = cyl_x(cx, hw, 0.18 * np.pi), cyl_x(cx, hw, 0.62 * np.pi)
    win = cv.mask().rrect(wx0, rh + 2.0, wx1, h - rh - 2.0, 0.6) & inner
    cv.fill(win, (70, 74, 82), xr=xr, outline=False)
    x = wx0 + 1.0
    k = 0
    while x < wx1 - 0.6:  # stacked plates
        cv.flat(cv.mask().rect(x, rh + 2.6, x + 0.7, h - rh - 2.6) & win,
                (150, 170, 190) if k % 2 == 0 else (110, 124, 140))
        x += 1.4
        k += 1
    cv.mul(win - win.erode(0.5), 0.6)
    pipe(cv, [(cyl_x(cx, hw, 0.72 * np.pi), rh), (cyl_x(cx, hw, 0.72 * np.pi), h - rh)], 1.6, (190, 194, 200),
         inner)
    vx = cyl_x(cx, hw, 0.86 * np.pi)
    cv.mul(cv.mask().ellipse(vx - 1.2, h / 2 - 1.0, vx + 1.2, h / 2 + 1.0) & inner, 0.5)
    return cv.finish()


def rtg():
    """Isotope core: bracket on the left, dark finned cylinder (fins stick out right), caps, a yellow
    warning band."""
    w, h = px(0.5), px(1.2)
    cv = Cv(w, h)
    mount(cv, h, 2.4, 4.0)
    pipe(cv, [(2.2, h * 0.3), (6.0, h * 0.3)], 1.4, (150, 154, 160))
    pipe(cv, [(2.2, h * 0.7), (6.0, h * 0.7)], 1.4, (150, 154, 160))
    cx = w * 0.6
    cw = 3.2
    y0, y1 = 3.6, h - 3.6
    for j in range(9):  # radiator fins, edge-on (stick out on both sides of the core)
        y = y0 + 2.2 + j * (y1 - y0 - 4.4) / 8
        fm = cv.mask().rect(cx - cw - 2.6, y - 0.55, w - 0.2, y + 0.55)
        cv.fill(fm, (96, 100, 108), xr=(cx, w - cx), outline=False)
        cv.lighten(cv.mask().rect(cx - cw - 2.6, y - 0.55, w - 0.2, y - 0.1) & fm, 0.3)
    core = cv.mask().rrect(cx - cw, y0, cx + cw, y1, 1.2)
    cv.fill(core, (70, 74, 82), xr=(cx, cw))
    ci = core.erode(0.6)
    yb = h * 0.5
    cv.fill(cv.mask().rect(0, yb - 1.2, w, yb + 1.2) & ci, YEL, xr=(cx, cw), outline=False)
    for k in range(3):
        xx = cx - cw + 1.0 + k * 2.0
        cv.flat(cv.mask().poly([(xx, yb + 1.2), (xx + 0.8, yb + 1.2), (xx + 1.6, yb - 1.2), (xx + 0.8, yb - 1.2)])
                & ci, (34, 34, 36))
    for y in (y0, y1 - 2.0):  # end caps
        cv.fill(cv.mask().rrect(cx - cw - 0.4, y, cx + cw + 0.4, y + 2.0, 0.6), (176, 180, 186), xr=(cx, cw + 0.4))
    return cv.finish()
