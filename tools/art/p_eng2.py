"""Engines, second batch: finch, robin, plover, magpie, albatross, condor and two side thrusters
(limpet, barnacle). Same procedural style as p_eng; no flames (fx draw those)."""
import numpy as np
from .common import *
from .detail import *
from .p_eng import mount, thrust_frame, volute, PLATE, PUMP, EXT

ORANGE = (232, 112, 40)
POD = (206, 209, 214)
DKGREY = (96, 100, 106)


def _vac_bell(cv, cx, y0, y1, tw, ew, curve, jt, rings=(0.5, 0.8)):
    """Short dark regen section down to a joint ring, then a lighter radiative extension."""
    w = cv.w
    full = regen_bell(cv, cx, y0, y1, tw, ew, hat=(), curve=curve, base=EXT, tubes=0, tube_amp=0.0, lip=1.2)
    jy = y0 + (y1 - y0) * jt
    up = cv.mask().rect(0, 0, w, jy) & full
    cv.fill(up, BELLC, ref=full, outline=False)

    def tube_f(u, x, y):
        th = np.arccos(1 - 2 * np.clip(u, 0, 1))
        return 0.9 + 0.1 * np.abs(np.sin(th * 14))

    cv.modulate(up, tube_f, ref=full)
    for t in rings:  # stiffener ridges on the extension
        y = jy + (y1 - jy) * t
        cv.lighten(cv.mask().rect(0, y - 0.6, w, y + 0.3) & full, 0.2)
        cv.mul(cv.mask().rect(0, y + 0.3, w, y + 1.0) & full, 0.7)
    hwj = bell_profile(tw, ew, jt, curve)
    ring = cv.mask().rrect(cx - hwj - 0.8, jy - 1.0, cx + hwj + 0.8, jy + 1.4, 0.5)
    cv.fill(ring, (170, 174, 180), xr=(cx, hwj + 0.8))
    bolt_ring(cv, cx, hwj, jy + 0.2, 8, 0.3, ring)
    return full


def eng_finch():
    """Tiny pressure-fed engine: two valve bodies on a short mount, small bell."""
    w, h = px(0.6), px(0.8)
    cv = Cv(w, h)
    cx = w / 2
    regen_bell(cv, cx, 9.0, h, 4.4, 16.0, hat=(0.5,), curve=0.4, tubes=14, lip=1.0)
    chamber(cv, cx, 2.0, 10.0, 9.0, 4.4, (176, 180, 186))
    drum(cv, cx - 7.6, 2.0, cx - 3.6, 7.6, (198, 202, 208), 0.6, rings=(5.0,))
    drum(cv, cx + 3.6, 2.0, cx + 7.6, 7.6, (198, 202, 208), 0.6, rings=(5.0,))
    mount(cv, cx, 2.2, w)
    return cv.finish()


def eng_robin():
    """Mid sea-level engine: symmetric twin turbopumps on a thrust cone, manifold ring around the bell."""
    w, h = px(1.2), px(1.6)
    cv = Cv(w, h)
    cx = w / 2
    y0 = 19.0
    regen_bell(cv, cx, y0, h, 8.0, 30.4, hat=(0.3, 0.62), curve=0.4, tubes=28)
    man = cv.mask().rrect(cx - 7.6, y0 - 0.6, cx + 7.6, y0 + 2.6, 1.2)
    cv.fill(man, (166, 170, 176), xr=(cx, 7.6))
    cv.lighten(cv.mask().rect(0, y0 - 0.2, w, y0 + 0.4) & man, 0.25)
    chamber(cv, cx, 8.0, y0 + 0.4, 12.0, 8.0, (156, 160, 166))
    thrust_frame(cv, cx, 2.2, 8.0, 34.0, 12.0, 4, 1.0)
    for sx in (-1, 1):
        px0 = cx + sx * 11.0
        drum(cv, px0 - 3.6, 5.5, px0 + 3.6, 16.5, PUMP, 1.0, rings=(9.0, 13.0))
        pipe(cv, [(px0 - sx * 3.0, 15.0), (cx + sx * 6.5, y0 + 0.6)], 2.0, (150, 154, 160))
        pipe(cv, [(px0 - sx * 2.0, 8.0), (cx + sx * 6.0, 9.0)], 1.6, (170, 174, 180))
    mount(cv, cx, 2.6, w)
    return cv.finish()


def eng_plover():
    """Small vacuum engine: compact machinery, short dark regen throat, long pale radiative extension."""
    w, h = px(1.2), px(2.0)
    cv = Cv(w, h)
    cx = w / 2
    y0 = 14.0
    _vac_bell(cv, cx, y0, h, 7.0, 35.2, 0.25, 0.3, rings=(0.35, 0.7))
    chamber(cv, cx, 5.0, y0 + 0.6, 10.0, 7.0)
    thrust_frame(cv, cx, 2.2, 5.0, 28.0, 12.0, 3, 0.8)
    for sx in (-1, 1):
        volute(cv, cx + sx * 8.6, 8.4, 3.4)
        pipe(cv, [(cx + sx * 8.6, 8.4), (cx + sx * 3.5, 8.8)], 2.6, (160, 164, 170))
    mount(cv, cx, 2.6, w)
    return cv.finish()


def eng_magpie():
    """Twin-bell engine: wide shared thrust structure, a pump block between the two chambers."""
    w, h = px(2.0), px(2.6)
    cv = Cv(w, h)
    cx = w / 2
    y0 = 25.0
    thrust_frame(cv, cx, 2.4, 11.0, 60.0, 34.0, 5, 1.2)
    for sx in (-1, 1):
        bx = cx + sx * 15.2
        regen_bell(cv, bx, y0, h, 8.0, 27.2, hat=(0.3, 0.64), curve=0.4, tubes=26)
        chamber(cv, bx, 12.0, y0 + 0.4, 12.0, 8.0, (160, 164, 170))
    drum(cv, cx - 8.5, 5.0, cx + 8.5, 24.0, PUMP, 1.4, rings=(10.0, 19.0))
    volute(cv, cx, 14.0, 4.6)
    for sx in (-1, 1):
        pipe(cv, [(cx + sx * 8.0, 8.0), (cx + sx * 15.2, 12.5)], 2.2, (176, 180, 186))
    mount(cv, cx, 3.0, w)
    return cv.finish()


def eng_albatross():
    """Big vacuum engine: wide conical frame, side pumps, huge thin radiative extension."""
    w, h = px(3.0), px(4.4)
    cv = Cv(w, h)
    cx = w / 2
    y0 = 40.0
    _vac_bell(cv, cx, y0, h, 20.0, 86.4, 0.2, 0.28, rings=(0.2, 0.4, 0.6, 0.8))
    chamber(cv, cx, 14.0, y0 + 0.6, 28.0, 20.0, (156, 160, 166))
    thrust_frame(cv, cx, 3.2, 14.0, 88.0, 28.0, 6, 1.8)
    for sx in (-1, 1):
        x0 = cx + sx * 29.0
        drum(cv, x0 - 7.0, 6.0, x0 + 7.0, 33.0, PUMP, 1.4, rings=(14.0, 24.0))
        volute(cv, x0, 19.0, 4.6)
        pipe(cv, [(x0 - sx * 6.0, 28.0), (cx + sx * 12.0, 34.0)], 3.2, (160, 164, 170))
    mount(cv, cx, 3.6, w)
    return cv.finish()


def eng_condor():
    """Three-bell cluster under a wide shared skirt; the middle bell is drawn last, in front."""
    w, h = px(3.0), px(3.2)
    cv = Cv(w, h)
    cx = w / 2
    y0 = 28.0
    skirt = cv.mask().rrect(1.0, 2.0, w - 1.0, 28.0, 3.0)
    cv.fill(skirt, (132, 136, 142), xr=(cx, w / 2 - 1.0))
    brushed(cv, skirt.erode(0.8), 0.03, 52)
    gen_lines(cv, skirt.erode(0.6), cx, w / 2 - 1.0, w / 2 - 1.0, 4.0, 26.0, angles(9, 0.08, 0.92), 0.8, 0.5)
    cv.mul(cv.mask().rect(0, 14.0, w, 14.8) & skirt, 0.7)
    for sx in (-1, 1):  # pump housings on the skirt face between bells
        x0 = cx + sx * 16.0
        drum(cv, x0 - 5.0, 8.0, x0 + 5.0, 26.0, PUMP, 1.2, rings=(13.0, 21.0))
    for bx in (cx - 32.0, cx + 32.0, cx):
        regen_bell(cv, bx, y0, h, 10.0, 28.8, hat=(0.3, 0.64), curve=0.4, tubes=26)
        chamber(cv, bx, 22.0, y0 + 0.4, 15.0, 10.0, (160, 164, 170))
    mount(cv, cx, 3.2, w)
    return cv.finish()


def eng_limpet():
    """Radial thruster for the right side of a rocket: left edge x=0 sits flat on the hull. Smooth light
    pod, dark band, orange band, ribbed dark bell below."""
    w, h = px(0.4), px(1.0)
    cv = Cv(w, h)
    bx = 7.0
    bell = cv.mask().poly([(bx - 3.2, 19.0), (bx + 3.2, 19.0), (bx + 4.5, h), (bx - 4.5, h)])
    cv.fill(bell, (62, 64, 70), xr=(bx, 4.5))
    for i in range(1, 5):
        y = 19.0 + i * 2.4
        cv.mul(cv.mask().rect(0, y, w, y + 0.7) & bell, 0.65)
        cv.lighten(cv.mask().rect(0, y + 0.7, w, y + 1.3) & bell, 0.18)
    cv.lighten(cv.mask().rect(0, h - 1.0, w, h) & bell, 0.25)
    pod = cv.mask().poly([(0, 2.0), (1.5, 0.6), (4.0, 0.2), (6.8, 1.6), (9.2, 5.0), (11.3, 10.5), (12.6, 16.0),
                          (13.0, 20.0), (12.5, 23.0), (0, 23.0)]).smooth(0.5)
    pod = pod & cv.mask().rect(0, 0, w, h)
    pod = pod | cv.mask().rect(0, 2.0, 2.0, 23.0)   # re-square the left edge after smoothing
    cv.fill(pod, POD, xr=(6.5, 6.5))
    inn = pod.erode(0.5)
    cv.fill(cv.mask().rect(0, 16.0, w, 18.2) & inn, DKGREY, xr=(6.5, 6.5), outline=False)
    cv.fill(cv.mask().rect(0, 18.2, w, 21.4) & inn, ORANGE, xr=(6.5, 6.5), outline=False)
    cv.mul(cv.mask().rect(0, 21.4, w, 22.0) & inn, 0.6)
    cv.lighten(cv.mask().rect(2.5, 3.0, 4.2, 12.0) & inn, 0.25)
    return cv.finish()


def eng_barnacle():
    """Bigger radial thruster: two-segment pod, small side tank on a strut, pump volute, ribbed bell."""
    w, h = px(0.6), px(1.6)
    cv = Cv(w, h)
    bx = 10.24
    regen_bell(cv, bx, 36.0, h, 7.0, 14.4, hat=(0.45,), curve=0.4, base=(70, 72, 78), tubes=12, lip=1.0)
    chamber(cv, bx, 30.0, 37.0, 11.0, 7.0, (150, 154, 160))
    tank = cv.mask().rrect(12.5, 6.0, 18.5, 24.0, 2.6)
    cv.fill(tank, (196, 200, 206), xr=(15.5, 3.0))
    cv.mul(cv.mask().rect(12.5, 11.0, 18.5, 11.8) & tank, 0.65)
    cv.mul(cv.mask().rect(12.5, 18.0, 18.5, 18.8) & tank, 0.65)
    low = cv.mask().poly([(0, 14.0), (10.0, 14.0), (14.5, 18.0), (16.5, 24.0), (17.0, 30.0), (14.0, 34.0),
                          (0, 34.0)]).smooth(0.4)
    low = low | cv.mask().rect(0, 14.0, 2.0, 34.0)
    up = cv.mask().poly([(0, 1.2), (2.0, 0.3), (7.0, 0.3), (10.5, 3.0), (12.0, 8.0), (12.0, 16.0), (0, 16.0)]).smooth(0.4)
    up = up | cv.mask().rect(0, 1.2, 2.0, 16.0)
    cv.fill(low, POD, xr=(8.5, 8.5))
    cv.fill(up, POD, xr=(6.0, 6.0))
    cv.mul(cv.mask().rect(0, 14.4, w, 15.6) & low.erode(0.4), 0.6)  # segment joint
    inl = low.erode(0.5)
    cv.fill(cv.mask().rect(0, 27.0, w, 29.0) & inl, DKGREY, xr=(8.5, 8.5), outline=False)
    cv.fill(cv.mask().rect(0, 29.0, w, 32.2) & inl, ORANGE, xr=(8.5, 8.5), outline=False)
    cv.lighten(cv.mask().rect(2.5, 3.0, 4.2, 12.0) & up.erode(0.5), 0.25)
    pipe(cv, [(11.0, 10.0), (14.0, 10.0)], 2.0, (150, 154, 160))
    pipe(cv, [(11.5, 22.0), (15.0, 22.0)], 2.0, (150, 154, 160))
    volute(cv, 9.0, 21.0, 3.0)
    return cv.finish()
