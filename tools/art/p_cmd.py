"""Parts v2 - command: 1-seat capsule (Gemini-like), 3-seat capsule (Apollo/Orion-like), probe core."""
import numpy as np
from .common import *
from .detail import *

POD_HULL = hexc('E6E8EB')
FOIL = hexc('C9A24E')


def outline_panel(cv, pts, clip, f=0.7):
    """Engraved panel outline (hatch): dark line with a faint light line inside."""
    m = cv.mask().poly(pts).smooth(0.3)
    edge = (m - m.erode(0.55)) & clip
    cv.mul(edge, f)
    inner = (m.erode(0.55) - m.erode(1.1)) & clip
    cv.lighten(inner, 0.12)
    return m


def cone_body(cv, cx, rows):
    """rows: list of (y, half width) from top to bottom -> symmetric polygon mask."""
    L = [(cx - hw, y) for y, hw in rows]
    R = [(cx + hw, y) for y, hw in rows]
    return cv.mask().poly(L + R[::-1])


def pod1():
    w, h = px(1.2), px(1.4)  # PARTS-1 (2026-12-01): 1.6 -> 1.2 m base; detail x offsets scale by kx
    kx = 0.78
    cv = Cv(w, h)
    cx = w / 2
    hb = w / 2 - 0.3
    # docking / chute cap, nose cylinder (RCS section), cone, aft shield lip
    nk = 1.0  # neck +1 px a side (2026-12-02): 18 px wide, the shared 18 px Canopy sits flush
    rows = [(0.4, M(0.31 * kx) + nk), (2.2, M(0.31 * kx) + nk), (2.6, M(0.29 * kx) + nk), (10.0, M(0.30 * kx) + nk),
            (11.4, M(0.40 * kx)), (h - 4.2, hb), (h - 1.0, hb), (h, hb - 1.2)]
    body = cone_body(cv, cx, rows).smooth(0.35)
    xr = (cx, w / 2)
    cv.fill(body, POD_HULL)
    inner = body.erode(0.7)
    brushed(cv, inner, 0.03, 21)
    # nose: darker RCS / recovery section with a bolted cap ring
    nose = cv.mask().rect(0, 0, w, 11.0) & inner
    tone(cv, nose, 0.86)
    band(cv, 0.4, 2.4, inner, (176, 180, 186), xr=(cx, M(0.31 * kx) + nk))
    bolt_ring(cv, cx, M(0.31 * kx) + nk, 1.4, 7, 0.35, inner)
    weld(cv, 6.4, inner, 0.8)
    weld(cv, 11.0, inner, 0.7)
    rcs_quad(cv, cx + M(0.30 * kx) + nk - 1.2, 5.6, 0.75, 1)
    rcs_quad(cv, cx - M(0.30 * kx) - nk + 1.2, 5.6, 0.75, -1)
    # cone: shingle panel lines along the generators, two rings
    cone = cv.mask().rect(0, 11.4, w, h - 4.2) & inner
    gen_lines(cv, cone, cx, M(0.40 * kx), hb, 11.4, h - 4.2, angles(9, 0.05, 0.95), 0.9)
    for y in (22.0, 32.5):
        weld(cv, y, cone, 0.82)
    rng = np.random.RandomState(5)
    ths = [0] + angles(9, 0.05, 0.95) + [np.pi]
    for i in range(len(ths) - 1):  # faint shingle-to-shingle tone variation
        a0, a1 = ths[i], ths[i + 1]
        poly = [(cyl_x(cx, M(0.40 * kx), a0), 11.4), (cyl_x(cx, M(0.40 * kx), a1), 11.4),
                (cyl_x(cx, hb, a1), h - 4.2), (cyl_x(cx, hb, a0), h - 4.2)]
        tone(cv, cv.mask().poly(poly) & cone, 1 + rng.uniform(-0.03, 0.03))
    # hatch with its one small trapezoid window (left of the highlight, like a Gemini hatch)
    hatch = [(cx - 9.5 * kx, 14.0), (cx + 1.0 * kx, 14.0), (cx + 2.4 * kx, 35.5), (cx - 11.6 * kx, 35.5)]
    outline_panel(cv, hatch, cone)
    window(cv, [(cx - 7.4 * kx, 16.6), (cx - 1.6 * kx, 16.6), (cx - 1.0 * kx, 23.2), (cx - 8.2 * kx, 23.2)], cone)
    cv.mul(cv.mask().rect(cx - 6 * kx, 30.0, cx - 2.5 * kx, 31.2) & cone, 0.6)  # hatch handle recess
    for y in (17.5, 31.0):  # hinge blocks on the hatch edge
        cv.mul(cv.mask().rect(cx + 1.2 * kx + (y - 14) * 0.065 * kx, y, cx + 2.6 * kx + (y - 14) * 0.065 * kx, y + 2.2) & cone, 0.7)
    # small umbilical / access door on the right
    outline_panel(cv, [(cx + 11.5 * kx, 25.0), (cx + 15.5 * kx, 25.0), (cx + 16.2 * kx, 30.5), (cx + 12.0 * kx, 30.5)], cone, 0.76)
    # thin dark aft band and the ablative shield lip
    cv.mul(cv.mask().rect(0, h - 6.6, w, h - 5.4) & inner, 0.62)
    lip = cv.mask().rect(0, h - 4.2, w, h) & body
    cv.fill(lip, ABL, xr=xr, outline=False)
    cv.noise(lip, 0.12, 31, 1)
    cv.lighten(cv.mask().rect(0, h - 4.2, w, h - 3.6) & lip, 0.25)
    return cv.finish()


def pod3():
    w, h = px(2.0), px(2.0)  # PARTS-1 (2026-12-01): 2.6 -> 2.0 m base; detail x offsets scale by kx
    kx = 0.78
    cv = Cv(w, h)
    cx = w / 2
    hb = w / 2 - 0.3
    rows = [(0.3, M(0.40 * kx)), (2.4, M(0.40 * kx)), (2.8, M(0.34 * kx)), (7.6, M(0.34 * kx)), (8.4, M(0.46 * kx)),
            (10.6, M(0.58 * kx)), (12.6, M(0.64 * kx)), (h - 5.4, hb), (h - 1.4, hb), (h, hb - 2.0)]
    body = cone_body(cv, cx, rows).smooth(0.4)
    xr = (cx, w / 2)
    cv.fill(body, POD_HULL)
    inner = body.erode(0.7)
    brushed(cv, inner, 0.028, 33)
    # docking ring + tunnel + forward bay cover
    band(cv, 0.3, 2.6, inner, (182, 186, 192), xr=(cx, M(0.40 * kx)))
    bolt_ring(cv, cx, M(0.40 * kx), 1.5, 9, 0.38, inner)
    tunnel = cv.mask().rect(0, 2.6, w, 8.2) & inner
    tone(cv, tunnel, 0.8)
    gen_lines(cv, tunnel, cx, M(0.34 * kx), M(0.34 * kx), 2.8, 8.0, angles(6, 0.1, 0.9), 0.82)
    fwd = cv.mask().rect(0, 8.2, w, 12.8) & inner
    tone(cv, fwd, 0.93)
    weld(cv, 12.8, inner, 0.66)
    cone = cv.mask().rect(0, 12.8, w, h - 5.4) & inner
    # panel grid: generators + two rings, faint per-panel tone
    ths = angles(12, 0.04, 0.96)
    gen_lines(cv, cone, cx, M(0.64 * kx), hb, 12.8, h - 5.4, ths, 0.9)
    rings = (25.5, 39.0)
    for y in rings:
        weld(cv, y, cone, 0.84)
    rng = np.random.RandomState(9)
    ys = [12.8, *rings, h - 5.4]
    th2 = [0] + ths + [np.pi]

    def hw_at(y):
        return M(0.64 * kx) + (hb - M(0.64 * kx)) * (y - 12.8) / (h - 5.4 - 12.8)

    for j in range(len(ys) - 1):
        for i in range(len(th2) - 1):
            y0, y1 = ys[j], ys[j + 1]
            a0, a1 = th2[i], th2[i + 1]
            poly = [(cyl_x(cx, hw_at(y0), a0), y0), (cyl_x(cx, hw_at(y0), a1), y0),
                    (cyl_x(cx, hw_at(y1), a1), y1), (cyl_x(cx, hw_at(y1), a0), y1)]
            tone(cv, cv.mask().poly(poly) & cone, 1 + rng.uniform(-0.035, 0.035))
    # RCS: pitch/yaw clusters at the upper limbs, small recessed roll nozzles on the face
    rcs_quad(cv, cx - hw_at(17.5) + 2.0, 17.5, 0.9, -1)
    rcs_quad(cv, cx + hw_at(17.5) - 2.0, 17.5, 0.9, 1)
    for x, y in ((cx + 15.5 * kx, 15.8), (cx + 18.2 * kx, 15.8), (cx - 20.5 * kx, 34.0)):
        cv.mul(cv.mask().ellipse(x - 1.0, y - 0.7, x + 1.0, y + 0.7) & cone, 0.42)
        cv.lighten(cv.mask().ellipse(x - 1.0, y + 0.2, x + 1.0, y + 0.9) & cone, 0.15)
    # windows: one small rendezvous window up-left, one hatch window (2 visible, small)
    window(cv, [(cx - 13.0 * kx, 15.4), (cx - 8.6 * kx, 15.4), (cx - 8.2 * kx, 20.6), (cx - 13.8 * kx, 20.6)], cone)
    hatch = [(cx - 5.5 * kx, 24.0), (cx + 10.5 * kx, 24.0), (cx + 12.4 * kx, 45.5), (cx - 7.6 * kx, 45.5)]
    outline_panel(cv, hatch, cone)
    window(cv, [(cx + 0.6 * kx, 27.0), (cx + 5.8 * kx, 27.0), (cx + 6.2 * kx, 32.4), (cx + 0.3 * kx, 32.4)], cone)
    cv.mul(cv.mask().rect(cx - 1.5 * kx, 39.5, cx + 4.5 * kx, 40.8) & cone, 0.6)
    for y in (27.0, 40.5):
        cv.mul(cv.mask().rect(cx + 10.6 * kx + (y - 24) * 0.09 * kx, y, cx + 12.2 * kx + (y - 24) * 0.09 * kx, y + 2.6) & cone, 0.68)
    # small mission emblem (our own: white field, grey ring, orange dot) and stencil marks
    fx0, fy0 = cx + 17.8 * kx, 29.6
    f = cv.mask().rrect(fx0, fy0, fx0 + 5.6, fy0 + 4.2, 0.4) & cone
    cv.flat(f, (238, 239, 242))
    ecx, ecy = fx0 + 2.8, fy0 + 2.1
    cv.mul((cv.mask().circle(ecx, ecy, 1.8) - cv.mask().circle(ecx, ecy, 1.15)) & f, 0.5)
    cv.flat(cv.mask().circle(ecx, ecy, 0.7) & f, (232, 112, 40))
    cv.mul(f - f.erode(0.4), 0.82)
    for k in range(4):
        cv.mul(cv.mask().rect(cx - 25 * kx + k * 1.6 * kx, 46.5, cx - 24.2 * kx + k * 1.6 * kx, 48.0) & cone, 0.55)
    # thin dark band near the base, ablative aft lip
    cv.mul(cv.mask().rect(0, h - 8.6, w, h - 7.4) & inner, 0.6)
    lip = cv.mask().rect(0, h - 5.4, w, h) & body
    cv.fill(lip, ABL, xr=xr, outline=False)
    cv.noise(lip, 0.12, 41, 1)
    cv.lighten(cv.mask().rect(0, h - 5.4, w, h - 4.7) & lip, 0.28)
    return cv.finish()


def probe():
    w, h = px(1.2), px(0.6)
    cv = Cv(w, h)
    cx = w / 2
    # antenna stub with a small disc, star tracker with a dark lens
    pipe(cv, [(cx + 9.5, 6.0), (cx + 9.5, 1.6)], 1.0, (196, 200, 206))
    cv.fill(cv.mask().ellipse(cx + 7.2, 0.3, cx + 11.8, 2.1), (214, 217, 222), xr=(cx + 9.5, 2.3))
    st = cv.mask().rect(cx - 13.5, 3.0, cx - 8.5, 6.4)
    cv.fill(st, (96, 100, 106), xr=(cx - 11, 2.5))
    cv.flat(cv.mask().ellipse(cx - 12.4, 3.3, cx - 9.6, 5.0), (22, 26, 34))
    # top deck (slightly narrower), main avionics ring, bolted bottom ring
    deck = cv.mask().rrect(cx - M(0.5), 5.6, cx + M(0.5), 8.4, 0.6)
    cv.fill(deck, (200, 203, 208), xr=(cx, M(0.5)))
    ring = cv.mask().rrect(0.3, 7.6, w - 0.3, h - 2.0, 0.8)
    cv.fill(ring, (112, 116, 122), xr=(cx, w / 2))
    rin = ring.erode(0.6)
    hw = w / 2 - 0.3
    ths = angles(5, 0.0, 1.0)
    rng = np.random.RandomState(3)
    for i, th in enumerate(ths):  # avionics boxes between frame posts
        a0, a1 = th - np.pi / 10 + 0.07, th + np.pi / 10 - 0.07
        x0, x1 = cyl_x(cx, hw, a0), cyl_x(cx, hw, a1)
        if x1 - x0 < 1.5:
            continue
        box = cv.mask().rect(x0, 9.0, x1, h - 3.2) & rin
        if i == 1:
            cv.fill(box, FOIL, xr=(cx, w / 2), outline=False)
            cv.noise(box, 0.16, 17, 1)
        else:
            cv.fill(box, (186, 190, 196), xr=(cx, w / 2), outline=False)
            tone(cv, box, 1 + rng.uniform(-0.05, 0.03))
        cv.mul(cv.mask().rect(x0, h - 3.8, x1, h - 3.2) & box, 0.7)
        if i == 2:
            for k in range(3):
                cv.mul(cv.mask().rect(x0 + 1.2, 10.4 + k * 1.3, x1 - 1.2, 11.0 + k * 1.3) & box, 0.55)
        if i == 3:
            cv.mul(cv.mask().circle((x0 + x1) / 2, 12.0, 1.1) & box, 0.5)
    base = cv.mask().rect(0.3, h - 2.4, w - 0.3, h)
    cv.fill(base, (150, 154, 160), xr=(cx, w / 2))
    bolt_ring(cv, cx, hw, h - 1.2, 9, 0.35)
    return cv.finish()
