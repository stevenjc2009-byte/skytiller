"""Utility part sprites v2: slim low parachutes (chute, chute_big, drogue, radials) and antennas
(whip, dish, tower). Own drawing; styled to match p_util.chute."""
import numpy as np
from .common import *
from .detail import *

ORG = (232, 112, 40)
YEL = (222, 186, 40)
LIGHT = (208, 211, 216)
DOMEC = (214, 217, 222)
DRG = (150, 154, 160)
STEEL = (178, 182, 188)
DARKMOUTH = (52, 56, 64)


def _dome(cv, cx, y_bot, y_top, hw_bot, hw_top, p=2.4, n=28):
    """Low flattened dome: half width hw_bot at y_bot narrowing to hw_top with a flat-ish crown at y_top."""
    L, R = [], []
    for i in range(n + 1):
        t = i / n
        hw = hw_top + (hw_bot - hw_top) * np.sqrt(max(1 - t ** p, 0))
        y = y_bot - (y_bot - y_top) * t
        L.append((cx - hw, y))
        R.append((cx + hw, y))
    return cv.mask().poly(L + R[::-1]).smooth(0.3)


def _parachute(w, h, ring_h, hw_top, band_y, band_h, open_, lug=False, gores=0, pp=2.4):
    cv = Cv(w, h)
    cx = w / 2
    y_ring = h - ring_h
    top = 1.8 if lug else 0.0
    if open_:
        top = max(top, h * 0.3)
    dome = _dome(cv, cx, y_ring + 0.8, top, w / 2, hw_top, pp)
    ring = cv.mask().rrect(0, y_ring, w, h, 0.6)
    body = dome | ring
    if open_:
        body = body & cv.mask().rect(0, h * 0.30, w, h)
    cv.fill(body, DOMEC, xr=(cx, w / 2))
    inner = body.erode(0.6)
    brushed(cv, inner, 0.02, 5)
    if open_:
        yt = h * 0.30
        mw = hw_top + (w / 2 - hw_top) * 0.35
        lip = cv.mask().ellipse(cx - mw - 0.3, yt - 0.6, cx + mw + 0.3, yt + 3.6)
        cv.fill(lip, (176, 180, 186), xr=(cx, mw + 0.3))
        cv.flat(lip.erode(0.8), DARKMOUTH)
    else:
        if lug:
            cv.fill(cv.mask().rrect(cx - 2.0, 0, cx + 2.0, 3.0, 1.0), (130, 134, 140), xr=(cx, 2.0))
        for k in range(gores):
            f = (k + 1) / (gores + 1) * 2 - 1
            x1 = cx + f * (w / 2 - 1.0)
            cv.mul(cv.mask().line([(cx + f * hw_top * 0.9, top + 2.0), (x1, y_ring - 0.6)], 0.5) & inner, 0.84)
    cv.fill(cv.mask().rect(0, band_y, w, band_y + band_h) & inner, ORG, ref=body, outline=False)
    cv.fill(cv.mask().rect(0, y_ring, w, h) & inner, (196, 199, 204), ref=body, outline=False)
    cv.mul(cv.mask().rect(0, y_ring, w, y_ring + 0.7) & inner, 0.7)
    bolt_ring(cv, cx, w / 2 - 0.6, y_ring + ring_h / 2 + 0.2, 5 if w < 24 else 9, 0.34, body)
    return cv.finish()


def chute(open_=False):
    w, h = px(0.5625), px(0.32)
    return _parachute(w, h, 3.2, 4.8, 5.3, 1.1, open_, pp=2.2)


def chute_big(open_=False):
    w, h = px(1.2), px(0.55)
    return _parachute(w, h, 4.4, 12.0, 11.5, 1.8, open_, lug=True, gores=5, pp=2.6)


def drogue(open_=False):
    w, h = px(0.5625), px(0.36)
    cv = Cv(w, h)
    cx = w / 2
    body = cv.mask().rrect(0.6, 0, w - 0.6, h, 1.0)
    if open_:
        body = body & cv.mask().rect(0, h * 0.30, w, h)
    cv.fill(body, DRG, xr=(cx, w / 2))
    inner = body.erode(0.6)
    brushed(cv, inner, 0.02, 7)
    if open_:
        yt = h * 0.30
        lip = cv.mask().ellipse(1.2, yt - 0.6, w - 1.2, yt + 3.8)
        cv.fill(lip, (118, 122, 128), xr=(cx, w / 2 - 1.2))
        cv.flat(lip.erode(0.8), DARKMOUTH)
    else:
        lid = cv.mask().rect(0, 0, w, 2.6) & inner
        cv.fill(lid, YEL, xr=(cx, w / 2), outline=False)
        weld(cv, 2.6, inner, 0.6)
    yb = 6.2
    cv.fill(cv.mask().rect(0, yb, w, yb + 1.3) & inner, YEL, ref=body, outline=False)
    cv.fill(cv.mask().rect(0, h - 2.4, w, h) & inner, (110, 114, 120), ref=body, outline=False)
    cv.rivet(2.2, h - 5.0, 0.4)
    cv.rivet(w - 2.2, h - 5.0, 0.4)
    return cv.finish()


def _radial(w, h, base, bandc, open_, lid_c, band_y, cap_h=5.0):
    cv = Cv(w, h)
    sad = cv.mask().rrect(0, 2.0, 2.6, h - 2.0, 0.6)
    cv.fill(sad, (128, 132, 138), xr=(1.3, 1.3))
    body = cv.mask().rrect(1.6, 0.4, w - 0.3, h - 0.4, 3.4)
    if open_:
        body = body & cv.mask().rect(0, cap_h, w, h)
    xr = ((1.6 + w - 0.3) / 2, (w - 1.9) / 2)
    cv.fill(body, base, xr=xr)
    inner = body.erode(0.6)
    brushed(cv, inner, 0.02, 9)
    if open_:
        lip = cv.mask().ellipse(1.8, cap_h - 1.7, w - 0.4, cap_h + 1.8)
        cv.fill(lip, STEEL, xr=xr)
        cv.flat(lip.erode(0.7), DARKMOUTH)
    else:
        cv.fill(cv.mask().rect(0, 0, w, cap_h) & inner, lid_c, xr=xr, outline=False)
        weld(cv, cap_h, inner, 0.6)
    cv.fill(cv.mask().rect(0, band_y, w, band_y + 1.3) & inner, bandc, xr=xr, outline=False)
    weld(cv, h - 4.0, inner, 0.78)
    cv.rivet(1.3, h * 0.38, 0.4)
    cv.rivet(1.3, h * 0.72, 0.4)
    return cv.finish()


def chute_radial(open_=False):
    w, h = px(0.3), px(0.85)
    return _radial(w, h, LIGHT, ORG, open_, STEEL, 9.0)


def drogue_radial(open_=False):
    w, h = px(0.28), px(0.7)
    return _radial(w, h, DRG, YEL, open_, (112, 116, 122), 8.0, 4.2)


def _hullbox(cv, w, y0, h):
    b = cv.mask().rrect(0, y0, w, h, 0.8)
    cv.fill(b, (128, 132, 138), xr=(w / 2, w / 2))
    cv.lighten(cv.mask().rect(0.8, y0 + 0.8, w - 0.8, y0 + 1.6) & b, 0.2)
    cv.rivet(1.6, (y0 + h) / 2 + 0.4, 0.4)
    return b


def ant_whip():
    w, h = px(0.15), px(0.6)
    cv = Cv(w, h)
    cx = 0.09 * PPM
    _hullbox(cv, w, h - 6.0, h)
    t = cv.mask().rrect(cx - 1.8, 3.0, cx + 1.8, h - 5.0, 1.4)
    cv.fill(t, (200, 204, 210), xr=(cx, 1.8))
    cv.fill(cv.mask().rrect(cx - 1.8, 3.0, cx + 1.8, 6.0, 1.4), (150, 154, 160), xr=(cx, 1.8))
    cv.mul(cv.mask().rect(cx - 1.8, h - 8.5, cx + 1.8, h - 7.5) & t, 0.7)
    return cv.finish()


def ant_whip_mast():
    w, h = px(0.12), px(1.8)
    cv = Cv(w, h)
    cx = w / 2
    segs = [(36.0, h, 4.0), (19.0, 37.0, 3.0), (4.5, 20.0, 2.2)]
    for y0, y1, wd in reversed(segs):
        m = cv.mask().rect(cx - wd / 2, y0, cx + wd / 2, y1)
        cv.fill(m, (196, 200, 206), xr=(cx, wd / 2), outline=wd >= 4.0)
        cv.lighten(cv.mask().rect(cx - wd / 2, y0, cx - wd / 2 + 0.8, y1) & m, 0.35)
    for y, wd in ((36.5, 4.0), (19.5, 3.0)):
        cv.fill(cv.mask().rect(cx - wd / 2, y - 1.2, cx + wd / 2, y + 1.0), (120, 124, 130), flat=True, outline=False)
    cv.fill(cv.mask().circle(cx, 2.2, 2.0), (230, 232, 236), xr=(cx, 2.0), outline=False)
    return cv.finish()


def ant_dish():
    w, h = px(0.35), px(0.5)
    cv = Cv(w, h)
    cx = w / 2
    _hullbox(cv, w, h - 6.0, h)
    cv.fill(cv.mask().rect(cx - 1.0, h - 8.0, cx + 1.0, h - 5.0), (110, 114, 120), flat=True, outline=False)
    pts = [(cx - 4.2, h - 7.8), (cx + 4.2, h - 7.8), (cx + 3.2, 4.5), (cx + 1.0, 0.4), (cx - 1.0, 0.4), (cx - 3.2, 4.5)]
    cone = cv.mask().poly(pts).smooth(0.4)
    cv.fill(cone, (214, 217, 222), xr=(cx, 4.2))
    inner = cone.erode(0.6)
    for f in (-0.5, 0.0, 0.5):
        cv.mul(cv.mask().line([(cx + f * 1.4, 1.8), (cx + f * 7.0, h - 8.2)], 0.5) & inner, 0.78)
    cv.mul(cv.mask().rect(0, h - 10.2, w, h - 9.6) & inner, 0.72)
    return cv.finish()


def ant_dish_arm():
    w, h = px(0.7), px(0.14)
    cv = Cv(w, h)
    bar = cv.mask().rrect(0, 0.5, w - 2.0, h - 0.5, 0.8)
    cv.fill(bar, (196, 200, 206), xr=(w / 2, w / 2), outline=False)
    cv.mul(cv.mask().rect(0, h - 1.4, w, h - 0.5) & bar, 0.7)
    cv.lighten(cv.mask().rect(0, 0.5, w, 1.4) & bar, 0.3)
    cv.mul(cv.mask().rect(w * 0.5, 0.5, w * 0.5 + 0.6, h - 0.5) & bar, 0.7)
    kn = cv.mask().rrect(w - 4.6, 0, w, h, 1.2)
    cv.fill(kn, (128, 132, 138), xr=(w - 2.3, 2.3), outline=False)
    cv.mul(cv.mask().rect(w - 4.6, 0, w, 0.6) & kn, 0.8)
    return cv.finish()


def _bowl(cv, cx, hw, y_rim, y_low, thick, n=40):
    top, bot = [], []
    for i in range(n + 1):
        x = cx - hw + 2 * hw * i / n
        u = (x - cx) / hw
        y = y_low - (y_low - y_rim) * u * u
        top.append((x, y))
        bot.append((x, y + thick * (1 - 0.35 * u * u)))
    m = cv.mask().poly(top + bot[::-1]).smooth(0.25)
    cv.fill(m, (206, 209, 214), xr=(cx, hw))
    inner = m.erode(0.6)
    cv.lighten(cv.mask().poly(top + [(x, y + thick * 0.35) for x, y in top[::-1]]) & inner, 0.25)
    return m


def ant_dish_open():
    w, h = px(1.2), px(0.55)
    cv = Cv(w, h)
    cx = w / 2
    y_rim, y_low, th = 5.0, 12.2, 2.8
    _bowl(cv, cx, cx - 0.2, y_rim, y_low, th)
    stub = cv.mask().rect(cx - 2.4, y_low + th - 1.0, cx + 2.4, h)
    cv.fill(stub, (128, 132, 138), xr=(cx, 2.4))
    for p in ([(5.0, y_rim + 1.0), (cx, 2.4)], [(w - 5.0, y_rim + 1.0), (cx, 2.4)], [(cx, 2.4), (cx, y_low + 0.6)]):
        pipe(cv, p, 1.3, (186, 190, 196))
    horn = cv.mask().rrect(cx - 2.2, 0.0, cx + 2.2, 4.0, 1.0)
    cv.fill(horn, (150, 154, 160), xr=(cx, 2.2))
    return cv.finish()


def ant_tower():
    w, h = px(0.5), px(1.2)
    cv = Cv(w, h)
    cx = w / 2
    _hullbox(cv, w, h - 10.0, h)
    n = 20
    L, R = [], []
    for i in range(n + 1):
        t = i / n
        hw = max(1.0, 5.6 * (1 - t ** 3.0) ** 0.5 * (1 - 0.35 * t))
        y = h - 9.0 - (h - 9.6) * t
        L.append((cx - hw, y))
        R.append((cx + hw, y))
    bundle = cv.mask().poly(L + R[::-1]).smooth(0.3)
    cv.fill(bundle, (206, 209, 214), xr=(cx, 5.6))
    inner = bundle.erode(0.6)
    for f in (-0.55, 0.0, 0.55):
        cv.mul(cv.mask().line([(cx + f * 1.2, 3.0), (cx + f * 9.0, h - 10.0)], 0.6) & inner, 0.75)
    for y in (h - 14.0, h - 22.0, h - 29.0):
        cv.mul(cv.mask().rect(0, y, w, y + 0.7) & inner, 0.65)
        cv.lighten(cv.mask().rect(0, y + 0.7, w, y + 1.3) & inner, 0.2)
    cv.fill(cv.mask().rect(0, h - 11.0, w, h - 9.6) & bundle, (120, 124, 130), flat=True, outline=False)
    return cv.finish()


def ant_tower_mast():
    w, h = px(0.3), px(1.4)
    cv = Cv(w, h)
    cx = w / 2
    cv.fill(cv.mask().rrect(0, h - 3.2, w, h, 0.6), (150, 154, 160), xr=(cx, w / 2))
    cv.fill(cv.mask().rrect(0, 0, w, 3.2, 0.6), (150, 154, 160), xr=(cx, w / 2))
    rl, rr = 1.9, w - 1.9
    for x in (rl, rr):
        cv.fill(cv.mask().rect(x - 0.9, 2.0, x + 0.9, h - 2.0), (190, 194, 200), xr=(x, 0.9), outline=False)
    n = 7
    ys = [3.0 + (h - 6.2) * i / n for i in range(n + 1)]
    for i in range(n):
        a, b = (rl, rr) if i % 2 == 0 else (rr, rl)
        pipe(cv, [(a, ys[i]), (b, ys[i + 1])], 1.3, (176, 180, 186))
    for y in ys:
        cv.fill(cv.mask().rect(rl, y - 0.6, rr, y + 0.6), (176, 180, 186), flat=True, outline=False)
    return cv.finish()


def ant_tower_open():
    w, h = px(2.2), px(0.9)
    cv = Cv(w, h)
    cx = w / 2
    hw = cx - 0.3
    ry = 4.0
    yc = 10.0
    y_low = 23.0
    top, bot = [], []
    n = 40
    for i in range(n + 1):
        x = cx - hw + 2 * hw * i / n
        u = (x - cx) / hw
        top.append((x, yc))
        bot.append((x, y_low - (y_low - yc - 1.0) * u * u))
    body = cv.mask().poly(top + bot[::-1]).smooth(0.25)
    face = cv.mask().ellipse(cx - hw, yc - ry, cx + hw, yc + ry)
    cv.fill(body | face, (176, 180, 186), xr=(cx, hw))
    cv.fill(cv.mask().rect(cx - 3.0, y_low - 1.0, cx + 3.0, h), (128, 132, 138), xr=(cx, 3.0))
    fi = face.erode(0.6)
    cv.fill(fi, (222, 225, 230), xr=(cx, hw), outline=False)
    fy = yc + 1.2
    for k in range(-7, 8):
        f = k / 7.0
        xe = cx + f * (hw - 1.0)
        ye = yc + ry * 0.9 * np.sqrt(max(0, 1 - f * f)) * 0.8
        cv.mul(cv.mask().line([(cx + (xe - cx) * 0.06, fy), (xe, ye)], 0.7) & fi, 0.58)
    for s in (0.35, 0.65, 0.9):
        ring = cv.mask().ellipse(cx - hw * s, fy - ry * s * 0.85, cx + hw * s, fy + ry * s * 0.85)
        cv.mul((ring - ring.erode(0.6)) & fi, 0.66)
    for p in ([(3.0, yc - 1.0), (cx, 3.0)], [(w - 3.0, yc - 1.0), (cx, 3.0)], [(cx, 3.0), (cx, fy)]):
        pipe(cv, p, 1.5, (130, 134, 140))
    cv.fill(cv.mask().rrect(cx - 3.0, 0.0, cx + 3.0, 5.0, 1.2), (150, 154, 160), xr=(cx, 3.0))
    return cv.finish()
