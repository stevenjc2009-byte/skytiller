"""Parts v2 - aero and utility: fin, parachute canisters, heat shields, landing leg (one piece),
EVA astronaut and the planted flag (our own emblem)."""
import numpy as np
from .common import *
from .detail import *

SKIN = (214, 217, 222)
ORG = (232, 112, 40)


def fin():
    """Swept trapezoid fin for the RIGHT side: root (with mount rail) on the left, swept leading edge,
    tip chord on the right, trailing edge flat at the bottom."""
    w, h = px(0.5), px(2.0)
    cv = Cv(w, h)
    pts = [(0, 1.0), (2.2, 1.0), (w - 0.4, h * 0.50), (w - 0.4, h - 3.2), (w - 1.6, h - 0.6), (0, h - 0.6)]
    body = cv.mask().poly(pts).smooth(0.3)
    cv.fill(body, SKIN, flat=True)
    inner = body.erode(0.6)
    cv.modulate(inner, lambda u, x, y: 1.05 - 0.010 * (x * 1.4 + y * 0.25))
    le = cv.mask().line([(2.2, 1.0), (w - 0.4, h * 0.50)], 1.6) & inner  # leading-edge cap
    cv.fill(le, (190, 194, 200), flat=True, outline=False)
    cv.lighten(cv.mask().line([(1.8, 1.6), (w - 1.0, h * 0.50 + 0.4)], 0.5) & inner, 0.35)
    rail = cv.mask().rect(0, 0, 2.4, h) & body  # root mount rail
    cv.fill(rail, (150, 154, 160), xr=(1.2, 1.2), outline=False)
    cv.mul(cv.mask().rect(2.2, 0, 2.8, h) & inner, 0.72)
    y = 4.0
    while y < h - 2:
        cv.rivet(1.2, y, 0.38)
        y += 5.0
    for t in (0.42, 0.72):  # rib lines parallel to the root
        x = 2.6 + (w - 3.0) * t
        y0 = 1.0 + (h * 0.5 - 1.0) * (x - 2.2) / (w - 2.6) + 1.2
        cv.seam(x, y0, x, h - 1.4, inner, 0.4, 0.86)
    cv.seam(2.8, h * 0.66, w - 0.8, h * 0.66, inner, 0.4, 0.88)
    cv.mul(cv.mask().rect(0, h - 2.0, w, h) & inner, 0.82)  # trailing-edge strip
    return cv.finish()


def chute(open_=False):
    """Nose parachute canister: frustum body, domed mortar lid with a lifting lug, thin orange band,
    retaining strap and a bolted base ring. open_: the lid has popped (craftdraw_dev.c flies it
    off), leaving the canister mouth open and dark."""
    w, h = px(0.5625), px(0.5)  # 18 px base (2026-12-02): one Canopy that sits flush on both pod necks
    tw = M(0.34)
    cv = Cv(w, h)
    cx = w / 2
    lid_h = 4.2
    body = cv.mask().poly([(cx - tw / 2, lid_h - 0.6), (cx + tw / 2, lid_h - 0.6), (w - 0.4, h - 2.0), (w - 0.4, h),
                           (0.4, h), (0.4, h - 2.0)])
    cv.fill(body, (208, 211, 216))
    inner = body.erode(0.6)
    brushed(cv, inner, 0.02, 5)
    if open_:
        lip = cv.mask().ellipse(cx - tw / 2 - 0.2, lid_h - 1.8, cx + tw / 2 + 0.2, lid_h + 0.6)
        cv.fill(lip, (176, 180, 186), xr=(cx, tw / 2 + 0.2))
        cv.flat(lip.erode(0.7), (52, 56, 64))  # empty mortar tube
    else:
        lid = cv.mask().ellipse(cx - tw / 2 - 0.4, 0.8, cx + tw / 2 + 0.4, lid_h * 2 - 0.4) & cv.mask().rect(0, 0, w, lid_h)
        cv.fill(lid, (176, 180, 186), xr=(cx, tw / 2 + 0.4))
        cv.fill(cv.mask().rrect(cx - 1.0, 0, cx + 1.0, 1.6, 0.4), (130, 134, 140), xr=(cx, 1.0))  # lifting lug
    band(cv, h - 2.0, h, inner | cv.mask().rect(0, h - 2.0, w, h) & body, (196, 199, 204))
    bolt_ring(cv, cx, w / 2 - 0.4, h - 1.0, 5, 0.34, body)
    yb = lid_h + 2.6
    cv.fill(cv.mask().rect(0, yb, w, yb + 1.1) & inner, ORG, ref=body, outline=False)
    if not open_:
        sx = cx - tw * 0.12  # retaining strap over the lid
        cv.mul(cv.mask().line([(sx, 1.4), (sx - 1.6, h - 2.2)], 1.0) & (inner | lid), 0.74)
    return cv.finish()


def chute_radial(open_=False):
    """Side-mounted drogue canister for the RIGHT side: mount saddle on the left, capsule body,
    orange band, end cap with pull-out lid seam. open_: the end cap has popped, the capsule
    ends in an open dark mouth at the seam."""
    w, h = px(0.4), px(1.0)
    cv = Cv(w, h)
    sad = cv.mask().rrect(0, 3.0, 2.6, h - 3.0, 0.6)
    cv.fill(sad, (128, 132, 138), xr=(1.3, 1.3))
    body = cv.mask().rrect(1.6, 0.4, w - 0.2, h - 0.4, 3.6)
    if open_:
        body = body & cv.mask().rect(0, 5.0, w, h)
    xr = ((1.6 + w - 0.2) / 2, (w - 1.8) / 2)
    cv.fill(body, (208, 211, 216), xr=xr)
    inner = body.erode(0.6)
    brushed(cv, inner, 0.02, 9)
    if open_:
        lip = cv.mask().ellipse(1.7, 3.3, w - 0.3, 6.7)
        cv.fill(lip, (178, 182, 188), xr=xr)
        cv.flat(lip.erode(0.7), (52, 56, 64))  # empty tube
    else:
        cv.fill(cv.mask().rect(0, 0, w, 5.0) & inner, (178, 182, 188), xr=xr, outline=False)  # lid
        weld(cv, 5.0, inner, 0.6)
    cv.fill(cv.mask().rect(0, 8.4, w, 9.6) & inner, ORG, xr=xr, outline=False)
    weld(cv, h - 4.0, inner, 0.78)
    for y in (6.0, h - 6.0):
        cv.rivet(1.3, y, 0.4)
    return cv.finish()


def heatshield(wm, hm):
    """Ablative heat shield: light carrier ring on top, mottled brown-grey ablator (filled honeycomb
    block lines) curving to a shallow convex face."""
    w, h = px(wm), px(hm)
    cv = Cv(w, h)
    cx = w / 2
    ring_h = M(0.08)
    pts = [(0, 0), (w, 0), (w, ring_h + 0.8)]
    n = 64
    for i in range(n + 1):
        x = w - w * i / n
        u = (x - cx) / (w / 2)
        pts.append((x, ring_h + 0.8 + (h - ring_h - 0.8) * max(1 - abs(u) ** 14, 0) ** 0.5 * (0.95 + 0.05 * (1 - u * u))))
    pts.append((0, ring_h + 0.8))
    body = cv.mask().poly(pts).smooth(0.3)
    xr = (cx, w / 2)
    cv.fill(body, ABL, xr=xr)
    inner = body.erode(0.6)
    cv.noise(inner, 0.14, int(wm * 7), 3)
    cv.noise(inner, 0.08, int(wm * 7) + 1, 1)
    for th in angles(int(wm * 5), 0.04, 0.96):  # block / gore lines on the ablator
        x = cyl_x(cx, w / 2, th)
        cv.mul(cv.mask().rect(x - 0.3, ring_h, x + 0.3, h) & inner, 0.8)
    cv.mul(cv.mask().rect(0, ring_h + (h - ring_h) * 0.45, w, ring_h + (h - ring_h) * 0.45 + 0.6) & inner, 0.84)
    rm = cv.mask().rect(0, 0, w, ring_h) & body
    cv.fill(rm, (184, 186, 188), xr=xr, outline=False)
    cv.mul(cv.mask().rect(0, ring_h - 0.6, w, ring_h) & body, 0.6)
    bolt_ring(cv, cx, w / 2, ring_h / 2, int(wm * 7), 0.34, body)
    cv.lighten(cv.mask().rect(0, ring_h, w, ring_h + 1.0) & inner, 0.1)
    return cv.finish()


# Landing leg (2026-12-02: "one big landing leg", no bar from the tank to the leg). Drawn stowed,
# for the RIGHT side: pointing UP from its hinge hub near the bottom. The game swings the whole sprite
# outward about the hinge; the foot pad is angled so it lands flat at full swing.
# Keep LEG_HINGE / LEG_TIP / LEG_SWING / LEG_HUB in step with source/sim/craft.h.
LEG_HINGE, LEG_TIP, LEG_SWING_DEG, LEG_HUB = 0.11, 0.08, 145.0, 0.46


def _leg_frame(wm, hm):
    w, h = px(wm), px(hm)
    return Cv(w, h), w / 2, h * (1.0 - LEG_HINGE), h * LEG_TIP, LEG_HUB * w, w


def _leg_foot(cv, cx, ty, w):
    """Wide foot pad, flat on the ground at full swing."""
    a = np.radians(LEG_SWING_DEG)
    # The game turns the sprite clockwise by a (y-down): v -> (x cos a - y sin a, x sin a + y cos a).
    # Image vectors that land on screen-horizontal (u) and screen-up (m) once fully deployed.
    u = (np.cos(a), -np.sin(a))    # along the pad face (image coords)
    m = (-np.sin(a), -np.cos(a))   # into the pad, away from the ground face
    fa, fb, ft = 0.56 * w, 0.36 * w, 0.22 * w
    pad = cv.mask().poly([(cx - fa * u[0], ty - fa * u[1]), (cx + fa * u[0], ty + fa * u[1]),
                          (cx + fb * u[0] + ft * m[0], ty + fb * u[1] + ft * m[1]),
                          (cx - fb * u[0] + ft * m[0], ty - fb * u[1] + ft * m[1])]).smooth(0.3)
    cv.fill(pad, (176, 180, 186), xr=(cx, fa))
    cv.mul(pad - pad.erode(0.7), 0.72)
    bx, by = cx + ft * m[0] * 0.8, ty + ft * m[1] * 0.8
    cv.fill(cv.mask().circle(bx, by, 0.13 * w), (140, 144, 150), xr=(bx, 0.13 * w))   # ball joint


def _leg_hub(cv, cx, hy, r, n=6):
    """Round hinge hub: rim, recessed face, bolt circle, axle."""
    cv.fill(cv.mask().circle(cx, hy, r), (150, 154, 160), xr=(cx, r))
    face = cv.mask().circle(cx, hy, r * 0.74)
    cv.fill(face, (186, 190, 196), xr=(cx, r * 0.74), outline=False)
    for i in range(n):
        t = 2 * np.pi * i / n + 0.3
        cv.mul(cv.mask().circle(cx + np.cos(t) * r * 0.56, hy + np.sin(t) * r * 0.56, max(0.45, r * 0.08)), 0.6)
    cv.fill(cv.mask().circle(cx, hy, r * 0.26), (112, 116, 122), xr=(cx, r * 0.26), outline=False)


def leg_piece(wm, hm, seed):
    """Whole leg: big hub, wide tapering beam with a recessed panel, short polished rod, big foot."""
    cv, cx, hy, ty, r, w = _leg_frame(wm, hm)
    L = hy - ty
    mid = ty + L * 0.2
    beam = cv.mask().poly([(cx - 0.27 * w, mid), (cx + 0.27 * w, mid), (cx + 0.44 * w, hy), (cx - 0.44 * w, hy)]).smooth(0.4)
    rod = cv.mask().rrect(cx - 0.13 * w, ty + 0.12 * w, cx + 0.13 * w, mid + 1, 0.5)
    cv.fill(rod, (232, 235, 239), xr=(cx, 0.13 * w))
    cv.lighten(cv.mask().rect(cx - 0.07 * w, ty + 0.2 * w, cx - 0.02 * w, mid) & rod, 0.35)
    _leg_foot(cv, cx, ty, w)
    cv.fill(beam, SKIN, xr=(cx, 0.44 * w))
    brushed(cv, beam.erode(0.5), 0.02, seed)
    panel = cv.mask().poly([(cx - 0.15 * w, mid + 0.16 * L), (cx + 0.15 * w, mid + 0.16 * L),
                            (cx + 0.26 * w, hy - r - 0.04 * L), (cx - 0.26 * w, hy - r - 0.04 * L)])
    cv.mul(panel, 0.86)
    cv.mul(panel - panel.erode(0.5), 0.82)
    for t in (0.36, 0.56):
        y = mid + (hy - mid) * t
        cv.fill(cv.mask().rect(0, y - 0.6, w, y + 0.6) & beam.erode(0.5), (170, 174, 180), xr=(cx, 0.4 * w), outline=False)
    cv.fill(cv.mask().rect(cx - 0.32 * w, mid - 0.5, cx + 0.32 * w, mid + 0.14 * w), (150, 154, 160), xr=(cx, 0.32 * w))
    _leg_hub(cv, cx, hy, r)
    return cv.finish()


def legs_truss():
    """Lattice leg: two rails that meet at the foot, cross braces between them."""
    cv, cx, hy, ty, r, w = _leg_frame(0.9, 4.2)
    L = hy - ty
    top, t0 = 0.10 * w, ty + 0.16 * w
    hw = lambda y: top + (0.38 * w - top) * (y - t0) / (hy - t0)
    tube = 0.075 * w
    ys = [t0 + L * k for k in (0.14, 0.30, 0.47, 0.66)] + [hy - r * 0.6]
    for i in range(len(ys) - 1):
        for s in (-1, 1):
            m = cv.mask().line([(cx - s * hw(ys[i]), ys[i]), (cx + s * hw(ys[i + 1]), ys[i + 1])], tube * 0.8)
            cv.fill(m, (138, 142, 148), xr=(cx, 0.4 * w))
    for y in ys[:-1]:
        m = cv.mask().rect(cx - hw(y), y - tube * 0.45, cx + hw(y), y + tube * 0.45)
        cv.fill(m, (164, 168, 174), xr=(cx, 0.4 * w))
    for s in (-1, 1):
        x0, x1 = cx + s * top, cx + s * 0.38 * w
        rail = cv.mask().poly([(x0 - tube, t0), (x0 + tube, t0), (x1 + tube, hy), (x1 - tube, hy)])
        cv.fill(rail, (214, 218, 223), xr=((x0 + x1) / 2, abs(x1 - x0) / 2 + tube))
    cv.fill(cv.mask().rrect(cx - 0.2 * w, t0 - 0.02 * w, cx + 0.2 * w, t0 + 0.1 * w, 0.5), (150, 154, 160), xr=(cx, 0.2 * w))
    _leg_foot(cv, cx, ty, w)
    _leg_hub(cv, cx, hy, r, 8)
    return cv.finish()


def legs_shell():
    """Covered leg: one smooth tapered shell over the strut, dark foot."""
    cv, cx, hy, ty, r, w = _leg_frame(0.7, 4.0)
    L = hy - ty
    _leg_foot(cv, cx, ty, w)
    n = 24
    prof = [(0.16 + 0.29 * np.sin(np.pi / 2 * min(1.0, k / n * 1.15)) ** 1.1) * w for k in range(n + 1)]
    y0 = ty + 0.2 * w
    ys = [y0 + (hy - y0) * k / n for k in range(n + 1)]
    pts = [(cx - a, y) for a, y in zip(prof, ys)] + [(cx + a, y) for a, y in zip(reversed(prof), reversed(ys))]
    shell = cv.mask().poly(pts).smooth(0.4)
    cv.fill(shell, (243, 244, 246), xr=(cx, 0.5 * w))
    cv.lighten(cv.mask().rect(cx - 0.16 * w, y0 + 2, cx - 0.04 * w, hy - r) & shell.erode(1.0), 0.18)
    for t in (0.30, 0.62):
        y = y0 + (hy - y0) * t
        cv.mul(cv.mask().rect(0, y - 0.35, w, y + 0.35) & shell.erode(0.6), 0.75)
    cv.fill(cv.mask().rect(0, y0, w, y0 + 0.16 * w) & shell, (96, 100, 106), xr=(cx, 0.3 * w))
    _leg_hub(cv, cx, hy, r)
    return cv.finish()


def legs_xl():
    return leg_piece(1.0, 6.0, 104)


def legs():
    return leg_piece(0.5, 3.0, 13)


def astronaut():
    """EVA suit facing right: life-support backpack on the left, white suit with joints, chest control
    box, gold visor in a white helmet, grey boots and gloves."""
    w, h = px(0.6), px(1.4)
    cv = Cv(w, h)
    SUIT = (234, 236, 240)
    JNT = (196, 200, 206)
    cx = w * 0.54
    pack = cv.mask().rrect(0.4, 11.0, 6.8, 26.0, 1.2)
    cv.fill(pack, (206, 209, 214), xr=(3.6, 3.2))
    cv.mul(cv.mask().rect(0, 17.0, 6.8, 17.8) & pack, 0.66)
    cv.fill(cv.mask().rect(1.2, 22.0, 3.0, 25.0) & pack, (120, 124, 130), flat=True, outline=False)
    for lx0, lx1, sh in ((cx - 4.2, cx - 0.4, 0.92), (cx - 0.2, cx + 3.8, 1.0)):  # legs, far one darker
        lm = cv.mask().rrect(lx0, 26.0, lx1, h - 3.0, 1.4)
        cv.fill(lm, tuple(int(c * sh) for c in SUIT), xr=((lx0 + lx1) / 2, (lx1 - lx0) / 2))
        cv.mul(cv.mask().rect(lx0, 34.0, lx1, 35.0) & lm, 0.78)  # knee
        bm = cv.mask().rrect(lx0 - 0.4, h - 4.4, lx1 + 1.0, h - 0.3, 1.0)
        cv.fill(bm, (150, 154, 160), xr=((lx0 + lx1) / 2 + 0.3, (lx1 - lx0) / 2 + 0.7))
    torso = cv.mask().rrect(cx - 4.8, 11.0, cx + 4.6, 28.0, 2.6)
    cv.fill(torso, SUIT, xr=(cx, 4.8))
    ti = torso.erode(0.6)
    cv.mul(cv.mask().rect(0, 25.6, w, 26.6) & ti, 0.72)  # waist bearing
    box = cv.mask().rrect(cx + 0.6, 15.0, cx + 4.8, 19.6, 0.6)  # display and control module
    cv.fill(box, (176, 180, 186), xr=(cx + 2.7, 2.1))
    cv.flat(cv.mask().rect(cx + 1.4, 15.8, cx + 2.6, 16.8) & box, ORG)
    arm = cv.mask().line([(cx + 1.0, 13.6), (cx + 2.4, 20.0), (cx + 4.6, 24.4)], 3.2)
    cv.fill(arm, SUIT, flat=False, xr=(cx + 3.0, 2.4))
    cv.mul(cv.mask().circle(cx + 2.4, 20.0, 1.2) & arm, 0.82)  # elbow
    cv.fill(cv.mask().circle(cx + 4.9, 25.2, 1.6), (150, 154, 160), xr=(cx + 4.9, 1.6))  # glove
    hcx, hcy, hr = cx + 0.4, 6.0, 5.4
    helm = cv.mask().circle(hcx, hcy, hr)
    cv.fill(helm, SUIT, xr=(hcx, hr))
    cv.fill(cv.mask().rect(hcx - 4.6, 9.8, hcx + 4.6, 11.6) & helm, JNT, xr=(hcx, 4.6), outline=False)  # neck ring
    visor = cv.mask().ellipse(hcx - 1.2, 1.8, hcx + hr + 0.2, 9.6) & helm.erode(0.4)
    cv.fill(visor, (206, 158, 58), xr=(hcx + 2.2, 3.4), outline=False)
    cv.mul(visor - visor.erode(0.6), 0.55)
    cv.lighten(cv.mask().ellipse(hcx + 0.4, 2.8, hcx + 2.6, 4.6) & visor, 0.6)
    cv.fill(cv.mask().rrect(hcx - 1.6, 0.4, hcx + 1.6, 1.8, 0.5) & helm, JNT, xr=(hcx, 1.6), outline=False)  # lamp
    return cv.finish()


def flag():
    """Planted flag: pole with a top crossbar holding the cloth out (no air), our own emblem -
    white field, grey ring, orange dot."""
    w, h = px(1.0), px(2.0)
    cv = Cv(w, h)
    px0 = 3.0
    pole = cv.mask().rect(px0, 2.0, px0 + 1.6, h)
    cv.fill(pole, (210, 213, 218), xr=(px0 + 0.8, 0.8))
    cv.mul(cv.mask().rect(px0, h - 6.0, px0 + 1.6, h) & pole, 0.72)  # dusty end
    cv.fill(cv.mask().rect(px0, 2.0, w - 0.6, 3.2), (196, 200, 206), xr=((px0 + w) / 2, (w - px0) / 2))
    cv.fill(cv.mask().circle(px0 + 0.8, 2.0, 1.2), (176, 180, 186), xr=(px0 + 0.8, 1.2))
    N = 12
    top = [(px0 + 1.6 + (w - px0 - 2.4) * i / (N - 1), 3.2) for i in range(N)]
    low = [(x, 3.2 + 19.0 + np.sin(i * 0.7) * 0.8 + i * 0.05) for i, (x, _) in enumerate(top)]
    cloth = cv.mask().poly(top + low[::-1])
    cv.fill(cloth, (236, 238, 241), flat=True, outline=False)
    ex, ey = px0 + 1.6 + (w - px0 - 2.4) * 0.5, 12.8
    ring = cv.mask().circle(ex, ey, 6.2) - cv.mask().circle(ex, ey, 4.4)
    cv.flat(ring & cloth, (84, 88, 96), cloth)
    cv.flat(cv.mask().circle(ex, ey, 2.2) & cloth, ORG, cloth)
    cv.modulate(cloth, lambda u, x, y: 0.86 + 0.14 * np.sin(x * 0.55 + 0.6))
    cv.mul(cloth - cloth.erode(0.4), 0.8)
    return cv.finish()
