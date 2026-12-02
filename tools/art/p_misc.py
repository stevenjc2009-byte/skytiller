"""Parts v2 - utility / structure (2026-12-01 batch): lamps, ladders, flag mast, small and big landing
legs, small heat shield, big side separator, small and large fins, small fairing base, solid boosters.
Radial parts are drawn for the RIGHT side: the mount edge is on the left (x = 0)."""
import numpy as np
from .common import *
from .detail import *
from .p_couple import hazard, fairing_base
from .p_util import heatshield, leg_piece
from .p_power import mount

SKIN = (214, 217, 222)
ORG = (232, 112, 40)
LENS = (255, 222, 150)
RING = (200, 203, 208)


def _lens(cv, m):
    """Warm lamp lens: pale centre, amber rim, small specular dot."""
    cv.fill(m, LENS, flat=True, outline=True, ow=0.6)
    cv.modulate(m, lambda u, x, y: 0.82 + 0.3 * np.sin(np.pi * u))
    cv.lighten(m.erode(1.2), 0.35)


def light_small():
    """Spot lamp: saddle, dark round housing, warm lens on the outer face."""
    w, h = px(0.3), px(0.3)
    cv = Cv(w, h)
    mount(cv, h, 2.0, 0.6)
    hs = cv.mask().rrect(1.6, 1.2, w - 1.6, h - 1.2, 2.4)
    cv.fill(hs, (84, 88, 96), xr=((1.6 + w) / 2, (w - 3.2) / 2))
    _lens(cv, cv.mask().ellipse(w - 3.4, 2.0, w - 0.2, h - 2.0))
    return cv.finish()


def light_flood():
    """Flood lamp: bracket arm, finned rear housing, wide rectangular lens angled outward-down."""
    w, h = px(0.4), px(0.5)
    cv = Cv(w, h)
    mount(cv, h, 2.2, 1.2)
    pipe(cv, [(2.0, h * 0.5), (5.0, h * 0.5)], 1.6, (150, 154, 160))
    hs = cv.mask().poly([(4.0, 2.6), (w - 3.0, 1.0), (w - 0.4, h - 3.6), (5.0, h - 1.2)]).smooth(0.4)
    cv.fill(hs, (84, 88, 96), xr=(w * 0.55, w * 0.4))
    hi = hs.erode(0.6)
    for k in range(4):  # rear cooling fins
        y = 4.4 + k * 2.4
        cv.mul(cv.mask().rect(4.0, y, 7.0, y + 0.8) & hi, 0.6)
    _lens(cv, cv.mask().poly([(w - 3.4, 1.8), (w - 1.0, 1.6), (w - 0.6, h - 4.2), (w - 3.0, h - 3.0)]).smooth(0.3))
    return cv.finish()


def _ladder(hm):
    """Fold-flat ladder: two rails with stand-off brackets to the hull every ~1 m, rungs every 0.3 m."""
    w, h = px(0.25), px(hm)
    cv = Cv(w, h)
    for y in np.arange(M(0.5), h - 2, M(1.0)):  # stand-off brackets
        cv.fill(cv.mask().rect(0, y - 0.8, w - 0.6, y + 0.8), (112, 116, 122), flat=True)
    rung = M(0.3)
    y = rung * 0.5
    while y < h - 1:
        m = cv.mask().rect(1.6, y - 0.6, w - 1.6, y + 0.6)
        cv.fill(m, (196, 200, 206), flat=True, outline=False)
        cv.mul(cv.mask().rect(1.6, y + 0.2, w - 1.6, y + 0.6) & m, 0.7)
        y += rung
    for x0 in (0.6, w - 2.4):  # rails
        r = cv.mask().rrect(x0, 0.2, x0 + 1.8, h - 0.2, 0.6)
        cv.fill(r, (224, 226, 230), xr=(x0 + 0.9, 0.9))
    cv.fill(cv.mask().rect(0.6, 0.2, w - 0.6, 1.8), ORG, flat=True)  # top grab bar marker
    return cv.finish()


def ladder():
    return _ladder(2.0)


def ladder_long():
    return _ladder(4.0)


def flag_mast():
    """Flag mast: clamp foot, telescoping pole (two sleeves), finial and two hoist clips. The cloth itself
    is drawn in game (source/render/craftdraw_dep.c cd_draw_flag) so it can wave."""
    w, h = px(0.15), px(2.4)
    cv = Cv(w, h)
    cx = w / 2
    pole = cv.mask().rect(cx - 1.0, 2.0, cx + 1.0, h - 3.0)
    cv.fill(pole, (210, 213, 218), xr=(cx, 1.0))
    for y in (h * 0.45, h * 0.7):  # sleeve joints
        cv.fill(cv.mask().rect(cx - 1.6, y, cx + 1.6, y + 1.6), (160, 164, 170), xr=(cx, 1.6))
    foot = cv.mask().rrect(0, h - 4.0, w, h, 0.6)
    cv.fill(foot, (112, 116, 122), xr=(cx, cx))
    for y in (3.4, 3.4 + 0.8 * 32 - 1.2):  # hoist clips at the cloth's top and bottom corners
        cv.fill(cv.mask().rrect(cx - 1.9, y, cx + 1.9, y + 1.2, 0.4), ORG, xr=(cx, 1.9))
    cv.fill(cv.mask().circle(cx, 1.6, 1.4), (176, 180, 186), xr=(cx, 1.4))  # finial
    return cv.finish()


def legs_small():
    return leg_piece(0.35, 2.0, 101)


def legs_big():
    return leg_piece(0.7, 4.4, 102)


def heatshield_1():
    return heatshield(1.2, 0.3)


def fairing_1():
    return fairing_base(1.2, 0.3)


def sidesep_big():
    """Heavy side separator (RIGHT side): parent plate left, booster plate right, three attach struts with
    ball fittings, two diagonal braces, pyro housing with hazard stripe, separation thruster at the foot."""
    w, h = px(0.4), px(2.0)
    cv = Cv(w, h)
    lp = cv.mask().rrect(0, 0.6, 3.0, h - 0.6, 0.6)
    cv.fill(lp, (112, 116, 122), xr=(1.5, 1.5))
    rp = cv.mask().rrect(w - 3.0, 2.6, w, h - 2.6, 0.6)
    cv.fill(rp, (164, 168, 174), xr=(w - 1.5, 1.5))
    ys = (h * 0.14, h * 0.5, h * 0.86)
    pipe(cv, [(2.6, ys[1] - 2), (w - 2.6, ys[0] + 2)], 1.3, (150, 154, 160))
    pipe(cv, [(2.6, ys[2] - 2), (w - 2.6, ys[1] + 2)], 1.3, (150, 154, 160))
    for y in ys:
        pipe(cv, [(2.2, y), (w - 2.2, y)], 2.8, (190, 194, 200))
        for x in (2.6, w - 2.6):
            cv.fill(cv.mask().circle(x, y, 1.8), (168, 172, 178), xr=(x, 1.8))
            cv.mul(cv.mask().circle(x, y, 0.6), 0.5)
    pb = cv.mask().rrect(3.2, h * 0.3, w - 3.2, h * 0.4, 0.6)
    cv.fill(pb, (140, 144, 150), xr=(w / 2, w / 2 - 3.2))
    hazard(cv, 3.2, h * 0.33, w - 6.4, 2.0, pb)
    for y in (2.4, h * 0.32, h * 0.68, h - 2.4):
        cv.rivet(1.5, y, 0.45)
    noz = cv.mask().poly([(w - 2.6, h - 5.0), (w - 0.6, h - 5.0), (w - 0.2, h - 0.6), (w - 3.2, h - 0.6)])
    cv.fill(noz, (70, 72, 78), xr=(w - 1.6, 1.6))
    return cv.finish()


def _fin(wm, hm, seed):
    """Swept trapezoid fin for the RIGHT side (same design as `fin`, scaled): root rail with rivets,
    swept leading-edge cap, tip chord, rib lines, trailing-edge strip."""
    w, h = px(wm), px(hm)
    cv = Cv(w, h)
    rw = min(2.4, w * 0.24)
    pts = [(0, 1.0), (rw, 1.0), (w - 0.4, h * 0.50), (w - 0.4, h - h * 0.05), (w - w * 0.1, h - 0.6), (0, h - 0.6)]
    body = cv.mask().poly(pts).smooth(0.3)
    cv.fill(body, SKIN, flat=True)
    inner = body.erode(0.6)
    cv.modulate(inner, lambda u, x, y: 1.05 - 0.010 * (x * 1.4 * 16 / w + y * 0.25 * 64 / h))
    le = cv.mask().line([(rw, 1.0), (w - 0.4, h * 0.50)], max(1.2, w * 0.1)) & inner
    cv.fill(le, (190, 194, 200), flat=True, outline=False)
    rail = cv.mask().rect(0, 0, rw, h) & body
    cv.fill(rail, (150, 154, 160), xr=(rw / 2, rw / 2), outline=False)
    cv.mul(cv.mask().rect(rw - 0.2, 0, rw + 0.4, h) & inner, 0.72)
    y = 4.0
    while y < h - 2:
        cv.rivet(rw / 2, y, 0.38)
        y += 5.0
    for t in (0.42, 0.72):
        x = rw + 0.4 + (w - rw - 0.8) * t
        y0 = 1.0 + (h * 0.5 - 1.0) * (x - rw) / (w - 0.4 - rw) + 1.2
        cv.seam(x, y0, x, h - 1.4, inner, 0.4, 0.86)
    cv.seam(rw + 0.6, h * 0.66, w - 0.8, h * 0.66, inner, 0.4, 0.88)
    cv.mul(cv.mask().rect(0, h - 2.0, w, h) & inner, 0.82)
    if wm >= 0.6:  # big fin: orange tip stripe
        cv.fill(cv.mask().rect(w - 2.6, h * 0.5, w, h) & inner, ORG, flat=True, outline=False)
    cv.noise(inner, 0.02, seed, 2)
    return cv.finish()


def fin_small():
    return _fin(0.35, 1.2, 111)


def fin_large():
    return _fin(0.8, 3.0, 112)


def _srb(wm, hm, botm, seed):
    """Solid booster: white casing in segments joined by dark bolted field joints, forward skirt ring,
    one orange band, raceway, aft skirt tapering to the bottom node, dark ablative nozzle (botW)."""
    w, h = px(wm), px(hm)
    cv = Cv(w, h)
    cx, hw = w / 2, w / 2
    xr = (cx, hw)
    nh = M(0.10 * hm)
    ah = M(0.07 * hm)
    yb = h - nh - ah
    body = cv.mask().rrect(0, 0, w, yb + 0.6, 0.6)
    cv.fill(body, (240, 241, 243), xr=xr)
    inner = body.erode(0.6)
    brushed(cv, inner, 0.02, seed)
    bw = M(botm) / 2
    sk = cv.mask().poly([(0.3, yb), (w - 0.3, yb), (cx + bw, yb + ah), (cx - bw, yb + ah)])
    cv.fill(sk, (176, 180, 186), xr=xr)
    gen_lines(cv, sk.erode(0.5), cx, hw, bw, yb, yb + ah, angles(6, 0.08, 0.92), 0.78)
    nz = cv.mask().poly([(cx - bw * 0.55, yb + ah - 0.4), (cx + bw * 0.55, yb + ah - 0.4), (cx + bw, h),
                         (cx - bw, h)])
    cv.fill(nz, (72, 66, 62), xr=(cx, bw))
    cv.noise(nz, 0.1, seed + 1, 1)
    cv.mul(cv.mask().rect(0, h - 1.6, w, h) & nz, 0.7)
    rh = M(0.1)
    band(cv, 0, rh, inner | cv.mask().rect(0, 0, w, rh) & body, RING, xr=xr)
    bolt_ring(cv, cx, hw, rh / 2, max(5, int(wm * 7)), 0.36, body)
    nseg = max(2, int(round(hm / 2.0)))
    for k in range(1, nseg):  # field joints
        y = rh + (yb - rh) * k / nseg
        band(cv, y - 1.2, y + 1.2, inner, (96, 100, 108), xr=xr)
        bolt_ring(cv, cx, hw, y, max(5, int(wm * 7)), 0.3, inner)
    oy = rh + M(0.2)
    cv.fill(cv.mask().rect(0, oy, w, oy + M(0.18)) & inner, ORG, xr=xr, outline=False)
    x = cyl_x(cx, hw, 0.74 * np.pi)  # raceway
    rw = max(1.6, M(0.05 * wm))
    cv.fill(cv.mask().rect(x - rw / 2, rh + 1, x + rw / 2, yb - 1) & inner, (214, 217, 222), xr=(x, rw / 2),
            outline=False)
    cv.mul(cv.mask().rect(x + rw / 2, rh + 1, x + rw / 2 + 0.7, yb - 1) & inner, 0.78)
    return cv.finish()


def srb_small():
    return _srb(1.2, 4.0, 1.0, 121)


def srb_big():
    return _srb(2.0, 8.0, 1.6, 122)
