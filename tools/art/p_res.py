"""Parts v2 - attitude + resources (2026-12-01 batch): RCS blocks, monopropellant tanks, ore drills
(plus the deployed bit segments the renderer extends), ore bins and the ore converter.
Radial parts are drawn for the RIGHT side: the mount edge is on the left (x = 0)."""
import numpy as np
from .common import *
from .detail import *
from .mech import ribbed, isogrid
from .p_couple import hazard
from .p_power import mount

MONO = (238, 232, 212)      # cream monoprop shell
ORG = (232, 112, 40)
ORE = (138, 124, 104)       # brown-grey ore bin
ORE_HI = (168, 154, 132)
RING = (200, 203, 208)
HOUS = (120, 124, 130)


def _nozzle(cv, x, y, dx, dy, s):
    """One small cone nozzle pointing (dx, dy) from (x, y)."""
    tip = (x + dx * 2.4 * s, y + dy * 2.4 * s)
    pxn, pyn = -dy, dx
    m = cv.mask().poly([(x + pxn * 0.6 * s, y + pyn * 0.6 * s), (x - pxn * 0.6 * s, y - pyn * 0.6 * s),
                        (tip[0] - pxn * 1.2 * s, tip[1] - pyn * 1.2 * s), (tip[0] + pxn * 1.2 * s, tip[1] + pyn * 1.2 * s)])
    cv.fill(m, (66, 68, 74), flat=True, outline=False)
    cv.lighten(cv.mask().line([(x, y), tip], 0.4 * s) & m, 0.25)


def rcs_quad():
    """4-way RCS block: saddle, dark block with a lit top face, nozzles up / down / out, feed line."""
    w, h = px(0.3), px(0.4)
    cv = Cv(w, h)
    mount(cv, h, 2.0, 1.0)
    bx0, bx1, by0, by1 = 1.6, w - 2.8, 3.0, h - 3.0
    _nozzle(cv, (bx0 + bx1) / 2, by0, 0, -1, 1.0)
    _nozzle(cv, (bx0 + bx1) / 2, by1, 0, 1, 1.0)
    _nozzle(cv, bx1, h / 2, 1, 0, 1.0)
    b = cv.mask().rrect(bx0, by0, bx1, by1, 0.8)
    cv.fill(b, HOUS, xr=((bx0 + bx1) / 2, (bx1 - bx0) / 2))
    cv.lighten(cv.mask().rect(bx0, by0, bx1, by0 + 1.0) & b, 0.3)
    cv.rivet((bx0 + bx1) / 2, h / 2, 0.5)
    return cv.finish()


def rcs_single():
    """Single linear RCS port: small saddle, cylinder valve body, one nozzle pointing out."""
    w, h = px(0.25), px(0.3)
    cv = Cv(w, h)
    mount(cv, h, 2.0, 0.6)
    _nozzle(cv, w - 3.2, h / 2, 1, 0, 0.95)
    b = cv.mask().rrect(1.6, 2.0, w - 2.6, h - 2.0, 0.8)
    cv.fill(b, (150, 154, 160), xr=((1.6 + w - 2.6) / 2, (w - 4.2) / 2))
    cv.mul(cv.mask().rect(1.6, h / 2 - 0.3, w - 2.6, h / 2 + 0.3) & b, 0.6)
    return cv.finish()


def mono_radial():
    """Side monoprop bottle: saddle with two straps, cream capsule, orange band, top valve."""
    w, h = px(0.4), px(0.9)
    cv = Cv(w, h)
    mount(cv, h, 2.4, 3.0)
    x0, x1 = 1.8, w - 0.3
    xr = ((x0 + x1) / 2, (x1 - x0) / 2)
    body = cv.mask().rrect(x0, 2.0, x1, h - 0.4, (x1 - x0) / 2)
    cv.fill(body, MONO, xr=xr)
    inner = body.erode(0.6)
    brushed(cv, inner, 0.018, 71)
    cv.fill(cv.mask().rect(0, h * 0.42, w, h * 0.52) & inner, ORG, xr=xr, outline=False)
    for y in (h * 0.25, h * 0.75):
        cv.mul(cv.mask().rect(0, y - 0.5, w, y + 0.5) & inner, 0.6)  # straps
    cv.fill(cv.mask().rrect(xr[0] - 1.4, 0.2, xr[0] + 1.4, 2.6, 0.4), (150, 154, 160), xr=(xr[0], 1.4))
    return cv.finish()


def _mono_stack(wm, hm, nb):
    """Stack monoprop section: bolted end rings joined by struts, nb cream spheres with orange equator
    bands sitting in the cage, feed manifold along the bottom."""
    w, h = px(wm), px(hm)
    cv = Cv(w, h)
    cx, hw = w / 2, w / 2
    rh = 2.6
    back = cv.mask().rect(1.0, rh, w - 1.0, h - rh)
    cv.fill(back, (84, 88, 96), xr=(cx, hw - 1.0), outline=False)  # dark interior behind the cage
    isogrid(cv, back, hw, 3.0, 0.2, xr=(cx, hw))
    r = min((w - 4.0) / (2 * nb), (h - 2 * rh - 2.0) / 2)
    for i in range(nb):
        sx = 2.0 + r + i * (w - 4.0 - 2 * r) / max(nb - 1, 1) if nb > 1 else cx
        sy = h / 2
        sp = cv.mask().circle(sx, sy, r)
        cv.fill(sp, MONO, xr=(sx, r))
        cv.modulate(sp.erode(0.6), lambda u, x, y, sy=sy, r=r: 1.08 - 0.22 * ((y - sy + r * 0.4) / r) ** 2)
        eq = cv.mask().rect(0, sy - 1.0, w, sy + 1.0) & sp.erode(0.6)
        cv.fill(eq, ORG, xr=(sx, r), outline=False)
        cv.lighten(cv.mask().circle(sx - r * 0.35, sy - r * 0.4, r * 0.22) & sp, 0.35)
    for th in angles(4, 0.0, 1.0):  # cage struts in front
        x = cyl_x(cx, hw - 1.0, th)
        pipe(cv, [(x, rh), (x, h - rh)], 1.3, (176, 180, 186))
    for y0 in (0, h - rh):
        m = cv.mask().rrect(0, y0, w, y0 + rh, 0.5)
        cv.fill(m, RING, xr=(cx, hw))
        bolt_ring(cv, cx, hw, y0 + rh / 2, max(5, int(wm * 7)), 0.34, m)
    pipe(cv, [(3.0, h - rh - 1.4), (w - 3.0, h - rh - 1.4)], 1.1, (150, 154, 160))
    return cv.finish()


def mono_1():
    return _mono_stack(1.2, 1.0, 1)


def mono_2():
    return _mono_stack(2.0, 1.2, 2)


def _drill(wm, hm, seed):
    """Radial drill: saddle, motor can on top (cooling fins), gearbox, dark rail housing with the
    stowed bit (helical flutes) poking out of the bottom, hazard stripes on the rail foot."""
    w, h = px(wm), px(hm)
    cv = Cv(w, h)
    mount(cv, h, 2.6, 1.6)
    x0, x1 = 2.0, w - 0.3
    cx = (x0 + x1) / 2
    xr = (cx, (x1 - x0) / 2)
    mh = h * 0.22
    mot = cv.mask().rrect(x0, 0.4, x1, mh, 1.2)
    cv.fill(mot, (188, 192, 198), xr=xr)
    ribbed(cv, mot.erode(0.6), max(5, int(wm * 16)), 0.3, xr=xr)
    gb = cv.mask().rrect(x0 + 0.4, mh - 0.4, x1 - 0.4, mh + h * 0.08, 0.6)
    cv.fill(gb, (150, 154, 160), xr=xr)
    rail = cv.mask().rrect(x0 + 0.8, mh + h * 0.08, x1 - 0.8, h * 0.78, 0.8)
    cv.fill(rail, HOUS, xr=xr)
    ri = rail.erode(0.6)
    cv.mul(cv.mask().rect(cx - 0.4, 0, cx + 0.4, h) & ri, 0.6)  # guide slot
    hazard(cv, x0 + 0.8, h * 0.78 - 2.4, x1 - x0 - 1.6, 2.0, rail)
    bw = (x1 - x0) * 0.42
    bit = cv.mask().poly([(cx - bw, h * 0.78), (cx + bw, h * 0.78), (cx + bw, h - 3.0), (cx, h - 0.2),
                          (cx - bw, h - 3.0)])
    cv.fill(bit, (176, 180, 186), xr=(cx, bw))
    bi = bit.erode(0.5)
    y = h * 0.78 + 0.6
    while y < h - 1.0:  # helical flutes
        cv.mul(cv.mask().line([(cx - bw, y + 1.2), (cx + bw, y - 0.4)], 0.6) & bi, 0.55)
        y += 2.2
    for yy in (3.0, h * 0.5):
        cv.rivet(1.3, yy, 0.4)
    cv.noise(rail, 0.06, seed, 1)
    return cv.finish()


def drill_small():
    return _drill(0.5, 1.4, 81)


def drill_big():
    return _drill(0.8, 2.0, 82)


def drill_bit(phase):
    """Deployed auger segment (0.3 x 0.6 m, tileable vertically): polished shaft with helical flutes.
    Two phases (half a flute apart) alternate to show it spinning."""
    w, h = px(0.3), px(0.6)
    cv = Cv(w, h)
    cx = w / 2
    m = cv.mask().rect(0.4, 0, w - 0.4, h)
    cv.fill(m, (190, 194, 200), xr=(cx, cx - 0.4), outline=False, pad=True)
    cv.mul(cv.mask().rect(0.4, 0, 1.2, h) & m, 0.75)
    cv.mul(cv.mask().rect(w - 1.2, 0, w - 0.4, h) & m, 0.8)
    pitch = h / 4
    y = -pitch + phase * pitch
    while y < h + pitch:  # flute edges as diagonal dark / light pairs
        cv.mul(cv.mask().line([(0.4, y + 2.0), (w - 0.4, y - 1.0)], 0.9) & m, 0.5)
        cv.lighten(cv.mask().line([(0.4, y + 3.0), (w - 0.4, y)], 0.5) & m, 0.35)
        y += pitch
    return cv.finish()


def drill_tip():
    """Deployed bit tip (0.3 x 0.3 m): carbide cone, darkened cutting edges."""
    w, h = px(0.3), px(0.3)
    cv = Cv(w, h)
    cx = w / 2
    m = cv.mask().poly([(0.4, 0), (w - 0.4, 0), (cx + 0.6, h - 0.4), (cx - 0.6, h - 0.4)])
    cv.fill(m, (150, 154, 160), xr=(cx, cx - 0.4))
    cv.mul(cv.mask().line([(1.0, 1.5), (cx, h - 1.0)], 0.6) & m, 0.5)
    cv.mul(cv.mask().line([(w - 1.0, 3.0), (cx + 0.4, h - 1.6)], 0.6) & m, 0.6)
    return cv.finish()


def _ore_stack(wm, hm, seed):
    """Stack ore bin: bolted rings, ribbed brown-grey hopper wall, a darker loading hatch with hazard
    stripe, a sight-glass strip of gravel, two clamp bands."""
    w, h = px(wm), px(hm)
    cv = Cv(w, h)
    cx, hw = w / 2, w / 2
    xr = (cx, hw)
    body = cv.mask().rrect(0, 0, w, h, 0.5)
    cv.fill(body, ORE, xr=xr)
    inner = body.erode(0.6)
    ribbed(cv, inner, max(8, int(wm * 9)), 0.24, xr=xr)
    cv.noise(inner, 0.07, seed, 1)
    rh = M(0.08)
    for y0 in (0, h - rh):
        band(cv, y0, y0 + rh, inner | cv.mask().rect(0, y0, w, y0 + rh) & body, RING, xr=xr)
        bolt_ring(cv, cx, hw, y0 + rh / 2, max(5, int(wm * 7)), 0.36, body)
    for y in (h * 0.3, h * 0.72):  # clamp bands
        band(cv, y, y + 1.6, inner, ORE_HI, xr=xr)
    hx = cyl_x(cx, hw, 0.36 * np.pi)
    hd = cv.mask().rrect(hx - M(0.16), h * 0.36, hx + M(0.16), h * 0.66, 0.6) & inner
    cv.fill(hd, (96, 88, 76), xr=xr, outline=False)
    cv.mul(hd - hd.erode(0.5), 0.6)
    hazard(cv, hx - M(0.16), h * 0.36 + 0.6, M(0.32), 1.6, hd)
    sx = cyl_x(cx, hw, 0.68 * np.pi)
    sg = cv.mask().rect(sx - 1.0, h * 0.34, sx + 1.0, h * 0.68) & inner
    cv.flat(sg, (60, 54, 48))
    rng = np.random.RandomState(seed)
    for _ in range(int(h * 0.12)):  # gravel in the sight glass
        y = rng.uniform(h * 0.46, h * 0.68)
        cv.flat(cv.mask().circle(sx + rng.uniform(-0.6, 0.6), y, 0.45) & sg,
                mix((150, 130, 104), (190, 170, 140), rng.rand()))
    return cv.finish()


def ore_1():
    return _ore_stack(1.2, 1.6, 91)


def ore_2():
    return _ore_stack(2.0, 2.0, 92)


def ore_radial():
    """Side ore pod: saddle, ribbed brown capsule, top loading chute."""
    w, h = px(0.5), px(1.2)
    cv = Cv(w, h)
    mount(cv, h, 2.6, 3.0)
    x0, x1 = 2.0, w - 0.3
    xr = ((x0 + x1) / 2, (x1 - x0) / 2)
    body = cv.mask().rrect(x0, 3.0, x1, h - 0.6, 3.0)
    cv.fill(body, ORE, xr=xr)
    inner = body.erode(0.6)
    ribbed(cv, inner, 6, 0.24, xr=xr)
    cv.noise(inner, 0.07, 93, 1)
    for y in (h * 0.35, h * 0.7):
        band(cv, y, y + 1.4, inner, ORE_HI, xr=xr)
    ch = cv.mask().poly([(x0 + 1.0, 3.2), (x1 - 1.0, 3.2), (x1 - 2.0, 0.4), (x0 + 2.0, 0.4)])
    cv.fill(ch, (120, 124, 130), xr=xr)
    return cv.finish()


def converter():
    """Ore converter: bolted rings, dark processing housing, two cream reactor drums with orange bands,
    a radiator fin bank on the right, pipes between drums, warning stripe."""
    w, h = px(2.0), px(1.6)
    cv = Cv(w, h)
    cx, hw = w / 2, w / 2
    xr = (cx, hw)
    body = cv.mask().rrect(0, 0, w, h, 0.5)
    cv.fill(body, (110, 114, 120), xr=xr)
    inner = body.erode(0.6)
    cv.noise(inner, 0.05, 95, 1)
    rh = M(0.08)
    for y0 in (0, h - rh):
        band(cv, y0, y0 + rh, inner | cv.mask().rect(0, y0, w, y0 + rh) & body, RING, xr=xr)
        bolt_ring(cv, cx, hw, y0 + rh / 2, 13, 0.36, body)
    for th in (0.24 * np.pi, 0.5 * np.pi):  # reactor drums
        x = cyl_x(cx, hw, th)
        d = drum(cv, x - M(0.22), rh + 3.0, x + M(0.22), h - rh - 3.0, MONO, 2.0)
        cv.fill(cv.mask().rect(0, h * 0.46, w, h * 0.54) & d.erode(0.5), ORG, xr=(x, M(0.22)), outline=False)
    x0 = cyl_x(cx, hw, 0.24 * np.pi) + M(0.22)
    x1 = cyl_x(cx, hw, 0.5 * np.pi) - M(0.22)
    for y in (h * 0.3, h * 0.7):
        pipe(cv, [(x0 - 0.4, y), (x1 + 0.4, y)], 1.6, (176, 180, 186))
    rx0, rx1 = cyl_x(cx, hw, 0.66 * np.pi), cyl_x(cx, hw, 0.92 * np.pi)
    fins = cv.mask().rect(rx0, rh + 3.0, rx1, h - rh - 3.0) & inner
    cv.fill(fins, (196, 200, 206), xr=xr, outline=False)
    y = rh + 3.6
    while y < h - rh - 3.4:
        cv.mul(cv.mask().rect(rx0, y, rx1, y + 0.6) & fins, 0.62)
        y += 1.8
    cv.mul(fins - fins.erode(0.5), 0.6)
    hazard(cv, cyl_x(cx, hw, 0.08 * np.pi), h - rh - 2.6, M(0.4), 1.8, inner)
    return cv.finish()
