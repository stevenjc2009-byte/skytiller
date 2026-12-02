"""Parts v2 - coupling and aero shells: stage separators, side separator (attach struts), conical
interstage adapters, ogive nose caps, fairing base ring and fairing shell halves (LEFT halves)."""
import numpy as np
from .common import *
from .detail import *
from .mech import ribbed

RING = (200, 203, 208)
SHELL = hexc('EFF0F2')
YEL = (222, 186, 40)


def hazard(cv, x, y, wd, ht, clip=None):
    """Small yellow-black pyro marking."""
    m = cv.mask().rect(x, y, x + wd, y + ht)
    if clip is not None:
        m = m & clip
    cv.flat(m, YEL)
    k = 0
    xx = x - ht
    while xx < x + wd:
        cv.flat(cv.mask().poly([(xx + 1.0, y), (xx + 2.0, y), (xx + 2.0 - ht, y + ht), (xx + 1.0 - ht, y + ht)]) & m,
                (34, 34, 36))
        xx += 2.2
        k += 1


def decoupler(wm, hm):
    """Stage separator: upper machined flange, dark frangible-joint band with bolts, lower flange."""
    w, h = px(wm), px(hm)
    cv = Cv(w, h)
    cx, hw = w / 2, w / 2
    xr = (cx, hw)
    body = cv.mask().rrect(0, 0, w, h, 0.5)
    cv.fill(body, RING, xr=xr)
    inner = body.erode(0.5)
    a, b = h * 0.36, h * 0.6
    band(cv, a, b, inner, (78, 81, 87), xr=xr)
    cv.lighten(cv.mask().rect(0, b, w, b + 0.6) & inner, 0.3)
    low = cv.mask().rect(0, b + 0.6, w, h) & inner
    tone(cv, low, 0.84)
    n = max(6, int(wm * 9))
    bolt_ring(cv, cx, hw, a * 0.5, n, 0.38, inner)
    bolt_ring(cv, cx, hw, (b + h) * 0.5, n, 0.38, inner)
    bolt_ring(cv, cx, hw, (a + b) * 0.5, n // 2, 0.3, inner)
    hazard(cv, cyl_x(cx, hw, 0.68 * np.pi), a + 0.3, max(3.0, M(0.12)), b - a - 0.6, inner)
    for th in (0.3 * np.pi, 0.86 * np.pi):  # pusher-spring housings
        x = cyl_x(cx, hw, th)
        cv.mul(cv.mask().rect(x - 1.0, b + 0.8, x + 1.0, h - 0.6) & inner, 0.62)
    return cv.finish()


def sidesep():
    """Side separator drawn for the RIGHT side: left plate = parent side, right plate = booster side,
    joined by forward and aft attach struts with ball fittings, a diagonal brace, a pyro bolt housing
    and a small separation thruster."""
    w, h = px(0.3), px(1.2)
    cv = Cv(w, h)
    lp = cv.mask().rrect(0, 0.6, 2.6, h - 0.6, 0.6)
    cv.fill(lp, (112, 116, 122), xr=(1.3, 1.3))
    rp = cv.mask().rrect(w - 2.6, 2.6, w, h - 2.6, 0.6)
    cv.fill(rp, (164, 168, 174), xr=(w - 1.3, 1.3))
    pipe(cv, [(2.4, 30.5), (w - 2.4, 9.0)], 1.2, (150, 154, 160))
    for y in (7.5, 30.5):
        pipe(cv, [(2.0, y), (w - 2.0, y)], 2.4, (190, 194, 200))
        for x in (2.4, w - 2.4):
            cv.fill(cv.mask().circle(x, y, 1.5), (168, 172, 178), xr=(x, 1.5))
            cv.mul(cv.mask().circle(x, y, 0.5), 0.5)
    pb = cv.mask().rrect(2.8, 16.0, w - 2.8, 22.6, 0.6)
    cv.fill(pb, (140, 144, 150), xr=(w / 2, w / 2 - 2.8))
    hazard(cv, 2.8, 18.4, w - 5.6, 1.6, pb)
    for y in (2.4, 13.0, 25.0, h - 2.4):
        cv.rivet(1.3, y, 0.45)
    noz = cv.mask().poly([(w - 2.2, h - 4.0), (w - 0.6, h - 4.0), (w - 0.2, h - 0.6), (w - 2.8, h - 0.6)])
    cv.fill(noz, (70, 72, 78), xr=(w - 1.4, 1.4))
    return cv.finish()


def adapter(top_m, bot_m, hm):
    """Conical interstage: corrugated (stringer) skin between bolted machined rings, two vent holes."""
    w, h = px(bot_m), px(hm)
    tw = M(top_m)
    cv = Cv(w, h)
    cx = w / 2
    body = cv.mask().poly([(cx - tw / 2, 0), (cx + tw / 2, 0), (w, h), (0, h)])
    cv.fill(body, (206, 209, 213))
    inner = body.erode(0.6)
    rt, rb = 2.2, 2.6
    skin = cv.mask().rect(0, rt, w, h - rb) & inner
    ribbed(cv, skin, int(w / 2.6), 0.30, ref=body)
    brushed(cv, skin, 0.02, 71)
    band(cv, 0, rt, body, RING, ref=body)
    band(cv, h - rb, h, body, RING, ref=body)

    def hw_at(y):
        return tw / 2 + (w / 2 - tw / 2) * y / h

    bolt_ring(cv, cx, hw_at(rt / 2), rt / 2, max(6, int(top_m * 8)), 0.34, body)
    bolt_ring(cv, cx, hw_at(h - rb / 2), h - rb / 2, max(6, int(bot_m * 8)), 0.34, body)
    y = h * 0.55  # one umbilical access plate with a small vent
    x = cyl_x(cx, hw_at(y), 0.62 * np.pi)
    pl = cv.mask().rrect(x - 2.4, y - 2.6, x + 2.4, y + 2.6, 0.5) & skin
    cv.fill(pl, (184, 188, 194), xr=(x, 2.4), outline=False)
    cv.mul(pl - pl.erode(0.5), 0.62)
    cv.mul(cv.mask().ellipse(x - 1.0, y - 0.8, x + 1.0, y + 0.8) & pl, 0.4)
    return cv.finish()


def nose(wm, hm, vents=False):
    """Ogive nose cap: metal tip, composite cap joined to a frustum, bolted base ring,
    optional separation-motor vents (booster caps)."""
    w, h = px(wm), px(hm)
    cv = Cv(w, h)
    cx = w / 2
    body = cv.mask().poly(ogive_poly(cx, h, h - 0.4, w / 2, n=40, tip=max(0.8, w * 0.025))).smooth(0.4)
    body = body | cv.mask().rect(0, h - 1.2, w, h)
    cv.fill(body, SHELL)
    inner = body.erode(0.6)
    brushed(cv, inner, 0.02, int(wm * 10))
    ty = h * 0.065
    tip = cv.mask().rect(0, 0, w, ty) & body
    cv.fill(tip, (150, 154, 160), ref=body, outline=False)
    cv.lighten(cv.mask().rect(0, ty * 0.2, w, ty * 0.5) & tip, 0.2)
    weld(cv, ty, inner, 0.62)
    jy = h * 0.42
    weld(cv, jy, inner, 0.78)
    hwj = ogive_hw(w / 2, h - 0.4, jy - 0.4)
    bolt_ring(cv, cx, hwj, jy + 1.2, max(5, int(wm * 7)), 0.3, inner)
    tone(cv, cv.mask().rect(0, ty, w, jy) & inner, 0.97)
    rb = M(0.07)
    band(cv, h - rb, h, body, RING, xr=(cx, w / 2))
    bolt_ring(cv, cx, w / 2, h - rb / 2, max(6, int(wm * 8)), 0.36, body)
    if vents:  # forward separation motor exits, angled outward on the right
        for k in range(2):
            y = h * 0.66 + k * M(0.11)
            hwv = ogive_hw(w / 2, h - 0.4, y - 0.4)
            x = cx + hwv * 0.55
            cv.flat(cv.mask().rrect(x - 1.6, y - 0.8, x + 1.6, y + 0.8, 0.4) & inner, (58, 60, 66))
    return cv.finish()


def fairing_base(wm, hm):
    """Payload fairing base: shell skirt (split line in the middle), separation rail, bolted base ring."""
    w, h = px(wm), px(hm)
    cv = Cv(w, h)
    cx, hw = w / 2, w / 2
    xr = (cx, hw)
    body = cv.mask().rrect(0, 0, w, h, 0.5)
    cv.fill(body, SHELL, xr=xr)
    inner = body.erode(0.5)
    a, b = h * 0.48, h * 0.62
    band(cv, a, b, inner, (84, 87, 93), xr=xr)
    band(cv, b, h, inner, RING, xr=xr)
    bolt_ring(cv, cx, hw, (b + h) / 2, max(6, int(wm * 9)), 0.36, inner)
    cv.mul(cv.mask().rect(cx - 0.6, 0, cx + 0.6, a) & inner, 0.62)
    hazard(cv, cyl_x(cx, hw, 0.74 * np.pi), a + 0.2, 3.0, b - a - 0.4, inner)
    weld(cv, a * 0.4, inner, 0.86)
    return cv.finish()


def fshell(wm, hm, cap):
    """LEFT half of a fairing; the split line (centre of the fairing) is the right edge x = w."""
    w, h = px(wm), px(hm)
    cv = Cv(w, h)
    R = w - 0.4
    cx = w
    xr = (cx, R + 0.4)
    if cap:
        pts = []
        for i in range(41):
            y = h * i / 40
            pts.append((cx - max(ogive_hw(R, h, y), 0.6 if i == 0 else 0), y))
        body = cv.mask().poly([(cx, 0)] + pts + [(cx, h)]).smooth(0.3)
        pad = False
    else:
        body = cv.mask().rect(0, -20, w, h + 20)
        pad = True
    cv.fill(body, SHELL, xr=xr, pad=pad)
    inner = body.erode(0.6, pad=pad)
    brushed(cv, inner, 0.018, int(wm * 10 + hm))
    cv.mul(cv.mask().rect(w - 1.2, 0, w, h) & inner, 0.6)
    cv.lighten(cv.mask().rect(w - 2.0, 0, w - 1.2, h) & inner, 0.15)
    y = 3.0
    while y < h - 2:  # split-line fasteners
        cv.rivet(w - 2.8, y, 0.35)
        y += 4.0
    if cap:
        cv.fill(cv.mask().rect(0, 0, w, h * 0.05) & body, (150, 154, 160), ref=body, outline=False)
        weld(cv, h * 0.05, inner, 0.66)
        weld(cv, h * 0.55, inner, 0.82)
    else:
        weld(cv, 0.6, inner, 0.7)
        weld(cv, h - 1.2, inner, 0.7)
        dx0 = w * 0.32  # small access door
        d = cv.mask().rrect(dx0, h * 0.35, dx0 + w * 0.2, h * 0.62, 0.6) & inner
        cv.mul(d - d.erode(0.5), 0.68)
        cv.rivet(w * 0.15, 3.0, 0.35)
        cv.rivet(w * 0.15, h - 3.0, 0.35)
    return cv.finish()


def shroud(wm):
    """Engine shroud skirt above a stage separator, 1 m tall tile drawn STRETCHED to the engine's height:
    only vertical detail (stringers, a seam, cylinder shading) so the stretch never shows."""
    w, h = px(wm), px(1.0)
    cv = Cv(w, h)
    cx, hw = w / 2, w / 2
    xr = (cx, hw)
    body = cv.mask().rect(0, -20, w, h + 20)
    cv.fill(body, (214, 217, 222), xr=xr, pad=True)
    inner = body.erode(0.5, pad=True)
    brushed(cv, inner, 0.016, int(wm * 10))
    n = max(4, int(wm * 5))
    for i in range(1, n):
        x = cyl_x(cx, hw, np.pi * i / n)
        cv.mul(cv.mask().rect(x - 0.35, -20, x + 0.35, h + 20) & inner, 0.8)
        cv.lighten(cv.mask().rect(x + 0.35, -20, x + 0.8, h + 20) & inner, 0.12)
    sx = cyl_x(cx, hw, 0.62 * np.pi)
    cv.mul(cv.mask().rect(sx - 0.5, -20, sx + 0.5, h + 20) & inner, 0.62)   # split seam
    return cv.finish()


def fshell_part(wm, hm):
    """Catalogue picture of one LEFT fairing shell half (2026-12-02 SFS-style fairings): an ogive cap
    of 2 x the half width on a straight body. The game draws placed halves from fshell*_body/_cap."""
    from PIL import Image
    ch = min(wm * 2.0, hm * 0.6)
    cap, body = fshell(wm, ch, True), fshell(wm, hm - ch, False)
    k = body.width // px(wm)                        # 1 or 2 output pixels per sprite pixel
    im = Image.new('RGBA', (px(wm) * k, px(hm) * k), (0, 0, 0, 0))
    im.alpha_composite(cap, (0, 0))
    im.alpha_composite(body, (0, px(hm) * k - body.height))
    return im
