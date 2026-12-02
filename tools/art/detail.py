"""Parts v2 detail toolkit: metre scale, brushed metal, welds, panel lines, pipes, windows, RCS, bells.
All coordinates are sprite pixels at PPM pixels per metre; use M(v) to convert metres."""
import numpy as np
from .common import *

PPM = 32  # part sprite pixels per metre (also PARTS_PX_PER_M in source/gfx/sprites.h)


def M(v):
    return v * PPM


def px(m):
    return int(round(m * PPM))


def angles(n, lo=0.0, hi=1.0):
    """n angles equally spaced on the visible half cylinder (0..pi), trimmed to (lo..hi) of the range."""
    return [np.pi * (lo + (hi - lo) * (i + 0.5) / n) for i in range(n)]


def cyl_x(cx, hw, th):
    return cx - hw * np.cos(th)


def brushed(cv, m, amp=0.035, seed=1, streak=6.0):
    """Fine vertical brushing streaks (anisotropic noise) plus slow tone drift."""
    rng = np.random.RandomState(seed)
    H, W = cv.al.shape
    col = rng.rand(W * Q // S)
    k = np.ones(3) / 3
    col = np.repeat(np.convolve(col, k, mode='same'), S // Q)
    rows = rng.rand(H // int(S * streak) + 2)
    rows = np.interp(np.arange(H) / (S * streak), np.arange(len(rows)), rows)
    n = (col[None, :] - 0.5) * 2 * amp + (rows[:, None] - 0.5) * amp * 0.8
    a = m.a() & cv.al
    cv.rgb[a] *= (1 + n[a])[:, None]


def tone(cv, m, f):
    if f >= 1:
        cv.lighten(m, f - 1)
    else:
        cv.mul(m, f)


def weld(cv, y, clip, f=0.84, light=0.14, x0=None, x1=None):
    """Circumferential weld / panel joint: thin dark line with a faint light line below."""
    x0 = 0 if x0 is None else x0
    x1 = cv.w if x1 is None else x1
    cv.mul(cv.mask().rect(x0, y - 0.5, x1, y + 0.5) & clip, f)
    cv.lighten(cv.mask().rect(x0, y + 0.5, x1, y + 1.1) & clip, light)


def band(cv, y0, y1, clip, base, xr=None, ref=None):
    """Re-shaded horizontal band (ring, skirt) with a dark top edge and light bottom edge."""
    m = cv.mask().rect(0, y0, cv.w, y1) & clip
    cv.fill(m, base, xr=xr, ref=ref, outline=False)
    cv.mul(cv.mask().rect(0, y0, cv.w, y0 + 0.7) & clip, 0.7)
    cv.mul(cv.mask().rect(0, y1 - 0.7, cv.w, y1) & clip, 0.8)
    return m


def gen_lines(cv, clip, cx, hw_top, hw_bot, y_top, y_bot, ths, f=0.86, wd=0.5):
    """Panel lines running along a cylinder / cone surface at the given angles."""
    for th in ths:
        xa, xb = cyl_x(cx, hw_top, th), cyl_x(cx, hw_bot, th)
        cv.mul(cv.mask().line([(xa, y_top), (xb, y_bot)], wd) & clip, f)


def bolt_ring(cv, cx, hw, y, n, r=0.45, clip=None, lo=0.06, hi=0.94):
    """Bolt heads around a ring, foreshortened towards the limbs."""
    for th in angles(n, lo, hi):
        x = cyl_x(cx, hw, th)
        m = cv.mask().circle(x, y, r)
        if clip is not None:
            m = m & clip
        cv.mul(m, 0.6)
        cv.lighten(cv.mask().circle(x - r * 0.3, y - r * 0.35, r * 0.45) & m, 0.45)


def pipe(cv, pts, wd, base=(150, 154, 160), clip=None):
    """Shaded pipe along a polyline: dark body, mid tone, thin highlight offset up-left."""
    m = cv.mask().line(pts, wd)
    if clip is not None:
        m = m & clip
    cv.fill(m, mix(base, (20, 24, 30), 0.35), outline=False, flat=True)
    cv.flat(cv.mask().line([(x - wd * 0.08, y - wd * 0.08) for x, y in pts], wd * 0.62) & m, base)
    hl = cv.mask().line([(x - wd * 0.2, y - wd * 0.2) for x, y in pts], max(wd * 0.2, 0.5)) & m
    cv.lighten(hl, 0.45)
    return m


def flange(cv, x, y, wd, ht, base=(176, 180, 186)):
    m = cv.mask().rect(x - wd / 2, y - ht / 2, x + wd / 2, y + ht / 2)
    cv.fill(m, base, xr=(x, wd / 2), outline=False)
    cv.mul(cv.mask().rect(x - wd / 2, y + ht / 2 - 0.5, x + wd / 2, y + ht / 2), 0.6)


def drum(cv, x0, y0, x1, y1, base=(186, 190, 196), r=0.8, rings=()):
    """Small vertical cylinder (turbopump, valve body, tank) with ring bands."""
    m = cv.mask().rrect(x0, y0, x1, y1, r)
    cv.fill(m, base, xr=((x0 + x1) / 2, (x1 - x0) / 2))
    for ry in rings:
        cv.mul(cv.mask().rect(x0, ry - 0.5, x1, ry + 0.5) & m, 0.62)
        cv.lighten(cv.mask().rect(x0, ry + 0.5, x1, ry + 1.0) & m, 0.2)
    return m


def window(cv, pts, clip=None):
    """Small recessed window: dark frame, deep blue-grey glass, faint diagonal reflection."""
    xs = [p[0] for p in pts]
    ys = [p[1] for p in pts]
    cx, cy = sum(xs) / len(xs), sum(ys) / len(ys)
    outer = cv.mask().poly([(cx + (x - cx) * 1.0, cy + (y - cy) * 1.0) for x, y in pts]).smooth(0.25)
    glass = cv.mask().poly([(cx + (x - cx) * 0.62, cy + (y - cy) * 0.62) for x, y in pts]).smooth(0.2)
    if clip is not None:
        outer, glass = outer & clip, glass & clip
    cv.mul(outer, 0.66)
    cv.flat(glass, (40, 50, 64), outer)
    w = max(xs) - min(xs)
    refl = cv.mask().line([(cx - w * 0.3, cy + w * 0.1), (cx + w * 0.05, cy - w * 0.3)], max(w * 0.14, 0.5)) & glass
    cv.lighten(refl, 0.32)
    cv.lighten(cv.mask().rect(min(xs), max(ys) - 0.6, max(xs), max(ys)) & outer - glass, 0.25)


def rcs_quad(cv, x, y, s=1.0, side=1):
    """RCS thruster cluster seen from the side: dark housing, three nozzle cones (up, down, outward)."""
    hous = cv.mask().rrect(x - 1.6 * s, y - 1.6 * s, x + 1.6 * s, y + 1.6 * s, 0.6 * s)
    cv.fill(hous, (120, 124, 130), xr=(x, 1.6 * s), outline=True)
    for dx, dy in ((0, -1), (0, 1), (side, 0)):
        tip = (x + dx * 2.6 * s, y + dy * 2.6 * s)
        base_c = (x + dx * 1.3 * s, y + dy * 1.3 * s)
        px_, py_ = -dy, dx
        noz = cv.mask().poly([(base_c[0] + px_ * 0.5 * s, base_c[1] + py_ * 0.5 * s),
                              (base_c[0] - px_ * 0.5 * s, base_c[1] - py_ * 0.5 * s),
                              (tip[0] - px_ * 0.9 * s, tip[1] - py_ * 0.9 * s),
                              (tip[0] + px_ * 0.9 * s, tip[1] + py_ * 0.9 * s)])
        cv.fill(noz, (70, 72, 78), outline=False, flat=True)
    cv.lighten(cv.mask().rect(x - 1.2 * s, y - 1.2 * s, x - 0.2 * s, y - 0.6 * s) & hous, 0.3)


def bell_profile(tw, ew, t, curve=0.5):
    """Bell half width, rao-like: ~35-40 deg wall just below the throat easing to ~8 deg at the exit.
    curve = share of the straight-cone term (0.15 = very curved bell, 0.4 = nearly conical)."""
    a = curve
    return (tw + (ew - tw) * (a * t + (1 - a) * (1 - (1 - t) ** 2))) / 2


def regen_bell(cv, cx, y0, y1, tw, ew, hat=(), curve=0.5, base=None, tubes=40, lip=1.6, tube_amp=0.10):
    """Dark regeneratively cooled bell: axial tube striations, raised hat-band stiffeners, lighter lip."""
    base = base or BELLC
    n = 32
    L, R = [], []
    for i in range(n + 1):
        t = i / n
        hw = bell_profile(tw, ew, t, curve)
        y = y0 + (y1 - y0) * t
        L.append((cx - hw, y))
        R.append((cx + hw, y))
    m = cv.mask().poly(L + R[::-1])
    cv.fill(m, base)
    inner = m.erode(0.6)

    def tube_f(u, x, y):
        th = np.arccos(1 - 2 * np.clip(u, 0, 1))
        return 1 - tube_amp + tube_amp * np.abs(np.sin(th * tubes / 2))

    cv.modulate(inner, tube_f, ref=m)
    for t in hat:
        y = y0 + (y1 - y0) * t
        cv.lighten(cv.mask().rect(0, y - 0.8, cv.w, y + 0.4) & inner, 0.22)
        cv.mul(cv.mask().rect(0, y + 0.4, cv.w, y + 1.2) & inner, 0.62)
    lm = cv.mask().rect(0, y1 - lip, cv.w, y1) & inner
    cv.fill(lm, mix(base, (200, 204, 210), 0.45), ref=m, outline=False)
    cv.mul(cv.mask().rect(0, y1 - lip - 0.6, cv.w, y1 - lip) & inner, 0.55)
    return m


def chamber(cv, cx, y0, y1, cw, throat, base=(150, 154, 160)):
    """Combustion chamber cylinder narrowing to the throat at y1."""
    yc = y0 + (y1 - y0) * 0.55
    pts = [(cx - cw / 2, y0), (cx + cw / 2, y0), (cx + cw / 2, yc), (cx + throat / 2, y1), (cx - throat / 2, y1),
           (cx - cw / 2, yc)]
    m = cv.mask().poly(pts).smooth(0.3)
    cv.fill(m, base)
    cv.mul(cv.mask().rect(0, yc - 0.4, cv.w, yc + 0.4) & m.erode(0.5), 0.7)
    return m
