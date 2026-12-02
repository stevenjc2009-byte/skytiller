"""Parts v2 - engines (no flames: those are fx). Mount plate on top, thrust frame / gimbal, turbomachinery,
combustion chamber, dark regeneratively cooled bell with axial tubes and hat-band stiffeners."""
import numpy as np
from .common import *
from .detail import *

PLATE = (132, 136, 142)
PUMP = (190, 194, 200)
EXT = hexc('8E8A86')  # radiatively cooled nozzle extension (lighter, slightly warm grey)


def mount(cv, cx, h0, pw):
    """Full-width aft mount ring (stack node) with bolts."""
    m = cv.mask().rrect(0.2, 0, cv.w - 0.2, h0, 0.5)
    cv.fill(m, PLATE, xr=(cx, cv.w / 2))
    cv.lighten(cv.mask().rect(0, 0, cv.w, 0.6) & m, 0.25)
    bolt_ring(cv, cx, cv.w / 2 - 0.2, h0 * 0.5, max(5, int(cv.w / 5)), 0.35, m)
    return m


def thrust_frame(cv, cx, y0, y1, top_w, bot_w, n=4, wd=1.4):
    """Conical thrust structure (skinned cone with longerons) from the mount down to the gimbal block."""
    cone = cv.mask().poly([(cx - top_w / 2, y0), (cx + top_w / 2, y0), (cx + bot_w / 2, y1), (cx - bot_w / 2, y1)])
    cv.fill(cone, (126, 130, 136), xr=(cx, top_w / 2))
    gen_lines(cv, cone.erode(0.5), cx, top_w / 2, bot_w / 2, y0, y1, angles(n + 2, 0.05, 0.95), 0.72, wd * 0.5)
    cv.mul(cv.mask().rect(0, (y0 + y1) / 2 - 0.4, cv.w, (y0 + y1) / 2 + 0.4) & cone, 0.72)
    cv.fill(cv.mask().rrect(cx - bot_w / 2 - 1, y1 - 1.5, cx + bot_w / 2 + 1, y1 + 1.5, 0.6), (150, 154, 160),
            xr=(cx, bot_w / 2 + 1))


def volute(cv, x, y, r):
    m = cv.mask().circle(x, y, r)
    cv.fill(m, PUMP, xr=(x, r))
    cv.mul(cv.mask().circle(x, y, r * 0.42) & m, 0.75)
    cv.lighten(cv.mask().circle(x - r * 0.35, y - r * 0.35, r * 0.25) & m, 0.3)


# Engine heights (m) the game uses now; the art follows these. Base = the height each design was drawn at.
ENG_BASE_H = {'eng_wren': 0.8, 'eng_kestrel': 1.2, 'eng_heron': 1.4, 'eng_lumen': 1.8, 'eng_goliath': 2.0}
ENG_H = {"eng_wren": 1.5, "eng_kestrel": 1.8, "eng_heron": 2.8, "eng_lumen": 3.2, "eng_goliath": 4.2}   # ASK-3 (2026-12-02 08:50)


def _stretch(name, hm):
    """Taller engines: the machinery block grows a little (k), the bell takes the rest of the height."""
    hm = ENG_H[name] if hm is None else hm
    k = 1.0 + 0.35 * (hm / ENG_BASE_H[name] - 1.0)
    return hm, k


def eng_wren(hm=None):
    """Pressure-fed lander engine: no turbopump, two valve bodies, radiatively cooled bell."""
    hm, k = _stretch('eng_wren', hm)
    w, h = px(1.2), px(hm)
    cv = Cv(w, h)
    cx = w / 2
    regen_bell(cv, cx, 9.5 * k, h, 6.4, 28.0, hat=(0.35, 0.72), curve=0.45, base=hexc('5A5D63'), tubes=26)
    chamber(cv, cx, 4.2 * k, 10.2 * k, 9.6, 6.4, (176, 180, 186))
    for sx in (-1, 1):
        vx = cx + sx * 9.5
        drum(cv, vx - 2.2, 3.4 * k, vx + 2.2, 8.6 * k, (198, 202, 208), 0.8, rings=(5.2 * k,))
        pipe(cv, [(vx - sx * 2.0, 6.4 * k), (cx + sx * 4.6, 6.4 * k)], 1.2, (160, 164, 170))
        pipe(cv, [(cx + sx * 5.5, 2.2), (cx + sx * 2.8, 4.6 * k)], 1.0, (120, 124, 130))  # gimbal actuators
    mount(cv, cx, 2.4, w)
    return cv.finish()


def eng_kestrel(hm=None):
    """1 m sea-level booster engine (Merlin-like): turbopump beside the chamber, gas-generator
    exhaust duct running down beside a regenerative bell."""
    hm, k = _stretch('eng_kestrel', hm)
    w, h = px(1.2), px(hm)
    cv = Cv(w, h)
    cx = w / 2
    y0 = 13.6 * k

    def B(yo):  # a y drawn on the base-height art, moved down the longer bell in proportion
        hb, yb = px(ENG_BASE_H['eng_kestrel']), 13.6
        return round(y0 + (h - y0) * (yo - yb) / (hb - yb), 9)

    regen_bell(cv, cx, y0, h, 7.4, 31.4, hat=(0.22, 0.5, 0.78), curve=0.45, tubes=34)
    chamber(cv, cx, 5.0 * k, 14.6 * k, 11.2, 7.4)
    drum(cv, cx - 15.2, 4.0 * k, cx - 7.0, 14.0 * k, PUMP, 1.0, rings=(6.4 * k, 11.2 * k))
    volute(cv, cx - 11.1, 9.0 * k, 2.4)
    drum(cv, cx + 6.6, 4.4 * k, cx + 10.6, 9.6 * k, (176, 180, 186), 0.7, rings=(6.6 * k,))  # gas generator
    pipe(cv, [(cx - 7.0, 7.2 * k), (cx - 5.6, 7.2 * k)], 1.6, (168, 172, 178))
    pipe(cv, [(cx + 8.6, 9.6 * k), (cx + 8.6, 12.2 * k), (cx - 4.0, 12.2 * k), (cx - 7.0, 11.6 * k)], 1.2,
         (150, 154, 160))
    pipe(cv, [(cx - 11.1, 14.0 * k), (cx - 12.6, B(18.0)), (cx - 15.4, B(23.0)), (cx - 16.6, B(30.0))], 2.6,
         (150, 154, 160))
    ey = B(30.0)
    cv.fill(cv.mask().ellipse(cx - 18.2, ey - 0.6, cx - 15.0, ey + 1.6), (40, 40, 44), outline=False, flat=True)
    pipe(cv, [(cx - 3.0, 2.2), (cx - 9.0, 4.4 * k)], 1.8, (176, 180, 186))  # propellant feed lines
    pipe(cv, [(cx + 3.0, 2.2), (cx + 8.6, 4.6 * k)], 1.8, (176, 180, 186))
    mount(cv, cx, 2.4, w)
    return cv.finish()


def eng_heron(hm=None):
    """2 m all-round engine: strut thrust frame, turbopump with volute, gas-generator pipe, regen bell."""
    hm, k = _stretch('eng_heron', hm)
    w, h = px(2.0), px(hm)
    cv = Cv(w, h)
    cx = w / 2
    y0 = 19.0 * k

    def B(yo):  # a y drawn on the base-height art, moved down the longer bell in proportion
        hb, yb = px(ENG_BASE_H['eng_heron']), 19.0
        return round(y0 + (h - y0) * (yo - yb) / (hb - yb), 9)

    regen_bell(cv, cx, y0, h, 11.0, 51.0, hat=(0.18, 0.42, 0.66, 0.86), curve=0.4, tubes=48)
    chamber(cv, cx, 9.6 * k, 20.0 * k, 16.0, 11.0)
    thrust_frame(cv, cx, 2.6, 9.8 * k, 42.0, 12.0, 4, 1.6)
    drum(cv, cx - 23.0, 7.0 * k, cx - 12.0, 20.0 * k, PUMP, 1.2, rings=(9.6 * k, 16.4 * k))
    volute(cv, cx - 17.5, 13.0 * k, 3.4)
    drum(cv, cx + 10.0, 8.0 * k, cx + 15.0, 15.0 * k, (178, 182, 188), 0.8, rings=(10.6 * k,))  # gas generator
    pipe(cv, [(cx + 12.5, 15.0 * k), (cx + 12.5, 17.0 * k), (cx - 8.0, 17.0 * k), (cx - 12.0, 16.0 * k)], 1.4,
         (150, 154, 160))
    pipe(cv, [(cx - 12.0, 11.0 * k), (cx - 8.0, 11.0 * k)], 2.2, (170, 174, 180))
    pipe(cv, [(cx - 17.5, 20.0 * k), (cx - 20.0, B(25.0)), (cx - 23.6, B(31.0)), (cx - 25.6, B(39.0))], 3.0,
         (150, 154, 160))
    ey = B(39.0)
    cv.fill(cv.mask().ellipse(cx - 27.6, ey - 0.6, cx - 23.6, ey + 1.8), (40, 40, 44), outline=False, flat=True)
    pipe(cv, [(cx - 6.0, 2.6), (cx - 15.0, 7.4 * k)], 2.4, (182, 186, 192))
    pipe(cv, [(cx + 6.0, 2.6), (cx + 12.5, 8.2 * k)], 2.0, (182, 186, 192))
    mount(cv, cx, 2.8, w)
    return cv.finish()


def eng_lumen(hm=None):
    """2 m vacuum engine (RL10-like): compact machinery, short dark regen section, then a long thin
    radiatively cooled nozzle extension in lighter grey with a bolted joint ring."""
    hm, k = _stretch('eng_lumen', hm)
    w, h = px(2.0), px(hm)
    cv = Cv(w, h)
    cx = w / 2
    y0, tw, ew = 13.0 * k, 8.6, 57.4
    full = regen_bell(cv, cx, y0, h, tw, ew, hat=(), curve=0.2, base=EXT, tubes=0, tube_amp=0.0, lip=1.2)
    cv.modulate(full.erode(0.6), lambda u, x, y: 1.0 - 0.06 * (np.sin((y - y0) * 0.9) > 0.6), ref=full)
    jt = 0.36
    jy = y0 + (h - y0) * jt
    up = cv.mask().rect(0, 0, w, jy) & full
    cv.fill(up, BELLC, ref=full, outline=False)

    def tube_f(u, x, y):
        th = np.arccos(1 - 2 * np.clip(u, 0, 1))
        return 0.9 + 0.1 * np.abs(np.sin(th * 18))

    cv.modulate(up, tube_f, ref=full)
    for t in (0.35, 0.7):
        y = y0 + (jy - y0) * t
        cv.lighten(cv.mask().rect(0, y - 0.6, w, y + 0.3) & up, 0.2)
        cv.mul(cv.mask().rect(0, y + 0.3, w, y + 1.0) & up, 0.65)
    hwj = bell_profile(tw, ew, jt, 0.2)
    ring = cv.mask().rrect(cx - hwj - 0.8, jy - 1.0, cx + hwj + 0.8, jy + 1.4, 0.5)
    cv.fill(ring, (170, 174, 180), xr=(cx, hwj + 0.8))
    bolt_ring(cv, cx, hwj, jy + 0.2, 10, 0.3, ring)
    chamber(cv, cx, 5.0 * k, 13.6 * k, 12.0, 8.6)
    for sx in (-1, 1):
        drum(cv, cx + sx * 11.5 - 3.0, 3.4 * k, cx + sx * 11.5 + 3.0, 11.0 * k, PUMP, 0.9, rings=(5.6 * k, 8.8 * k))
        pipe(cv, [(cx + sx * 8.5, 9.0 * k), (cx + sx * 6.0, 10.0 * k)], 1.4, (160, 164, 170))
        pipe(cv, [(cx + sx * 4.0, 2.6), (cx + sx * 9.6, 3.8 * k)], 1.6, (178, 182, 188))
    pipe(cv, [(cx + 14.5, 6.0 * k), (cx + 17.5, 8.0 * k), (cx + 18.5, 14.0 * k)], 1.2, (150, 154, 160))
    mount(cv, cx, 2.6, w)
    return cv.finish()


def eng_goliath(hm=None):
    """3 m first-stage engine (F-1-like): heavy thrust structure, big side turbopump, turbine exhaust
    manifold ring around the bell, lighter nozzle extension below it, many hat bands."""
    hm, k = _stretch('eng_goliath', hm)
    w, h = px(3.0), px(hm)
    cv = Cv(w, h)
    cx = w / 2
    y0, tw, ew = 22.5 * k, 18.0, 83.0
    regen_bell(cv, cx, y0, h, tw, ew, hat=(0.12, 0.24, 0.36, 0.62, 0.74, 0.86), curve=0.45, tubes=64)
    mt = 0.48
    my = y0 + (h - y0) * mt
    lower = cv.mask().rect(0, my, w, h - 1.6) & cv.mask().rect(0, 0, w, h)
    hwm = bell_profile(tw, ew, mt, 0.45)
    ext = cv.mask().poly([(cx - hwm, my), (cx + hwm, my), (cx + ew / 2, h), (cx - ew / 2, h)]) & lower
    cv.lighten(ext, 0.10)
    man = cv.mask().rrect(cx - hwm - 1.6, my - 2.2, cx + hwm + 1.6, my + 2.4, 1.6)
    cv.fill(man, (166, 170, 176), xr=(cx, hwm + 1.6))
    cv.lighten(cv.mask().rect(0, my - 1.4, w, my - 0.6) & man, 0.25)
    cv.mul(cv.mask().rect(0, my + 1.4, w, my + 2.4) & man, 0.7)
    chamber(cv, cx, 11.0 * k, 23.5 * k, 26.0, 18.0, (156, 160, 166))
    # heavy conical thrust structure
    thrust_frame(cv, cx, 3.0, 12.0 * k, 80.0, 24.0, 6, 2.0)
    cv.fill(cv.mask().rrect(cx - 14, 10.6 * k, cx + 14, 13.8 * k, 0.8), (160, 164, 170), xr=(cx, 14))
    # turbopump on the right, exhaust duct down into the manifold, big feed ducts
    drum(cv, cx + 16.0, 9.0 * k, cx + 30.0, 28.0 * k, PUMP, 1.6, rings=(12.0 * k, 19.0 * k, 24.6 * k))
    volute(cv, cx + 23.0, 16.0 * k, 4.6)
    pipe(cv, [(cx + 26.0, 28.0 * k), (cx + 27.6, my - 6.0), (cx + hwm - 2.0, my - 1.0)], 5.0, (160, 164, 170))
    pipe(cv, [(cx + 18.0, 4.0), (cx + 20.0, 9.4 * k)], 4.0, (182, 186, 192))
    pipe(cv, [(cx - 18.0, 4.0), (cx - 13.6, 13.0 * k), (cx - 13.0, 16.0 * k)], 4.0, (182, 186, 192))
    pipe(cv, [(cx + 16.0, 22.0 * k), (cx + 12.6, 22.0 * k)], 3.0, (170, 174, 180))
    mount(cv, cx, 3.4, w)
    return cv.finish()
