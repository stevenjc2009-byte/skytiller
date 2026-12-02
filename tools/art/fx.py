"""Effect sprites: flames, smoke, explosions, re-entry plasma, canopies, glows (realistic, additive-looking)."""
import numpy as np
from PIL import Image
from .common import *


def to_img(rgb, a):
    out = np.zeros(a.shape + (4,), np.uint8)
    out[..., :3] = np.clip(rgb, 0, 255).astype(np.uint8)
    out[..., 3] = np.clip(a * 255, 0, 255).astype(np.uint8)
    return Image.fromarray(out, 'RGBA')


def sstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def grid(w, h):
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    return x + 0.5, y + 0.5


def lerp3(c0, c1, t):
    c0, c1 = np.array(c0, np.float32), np.array(c1, np.float32)
    return c0 + (c1 - c0) * t[..., None]


def noise(w, h, cell, seed):
    """Smooth value noise 0..1."""
    rng = np.random.RandomState(seed)
    gw, gh = max(2, int(w / cell) + 2), max(2, int(h / cell) + 2)
    g = (rng.rand(gh, gw) * 255).astype(np.uint8)
    im = Image.fromarray(g).resize((gw * 8, gh * 8), Image.BICUBIC)
    im = im.resize((int(gw * cell), int(gh * cell)), Image.BICUBIC).crop((0, 0, w, h))
    return np.asarray(im, np.float32) / 255


def fbm(w, h, seed, base=24):
    f = np.zeros((h, w), np.float32)
    amp, tot, cell = 1.0, 0.0, base
    for o in range(4):
        f += amp * noise(w, h, max(cell, 2), seed + o * 13)
        tot += amp
        amp *= 0.5
        cell /= 2
    return f / tot


def flame_core():
    w, h = 32, 96
    x, y = grid(w, h)
    t = y / h
    d = np.abs(x - w / 2)
    hw = 12.5 * (1 - t ** 0.9) ** 0.9 * (0.9 + 0.1 * np.cos(t * 16))
    n = fbm(w, h, 3, 10)
    hw = hw * (0.9 + 0.2 * n)
    edge = sstep(0, 1, (hw - d) / np.maximum(hw * 0.7, 1))
    a = edge * (1 - sstep(0.35, 1.0, t))
    heat = np.clip(1 - d / np.maximum(hw, 1) * 0.8 - t * 0.9, 0, 1)
    rgb = lerp3((255, 185, 70), (255, 250, 232), heat ** 0.8)
    return to_img(rgb, a)


def flame_outer():
    w, h = 48, 128
    x, y = grid(w, h)
    t = y / h
    d = np.abs(x - w / 2)
    n = fbm(w, h, 8, 12)
    hw = 21 * (1 - t ** 1.05) * (0.85 + 0.3 * n) * (0.92 + 0.08 * np.cos(t * 12))
    hw = hw * (0.62 + 0.38 * sstep(0.0, 0.16, t))          # leaves the bell no wider than the bell
    edge = sstep(0, 1, (hw - d) / np.maximum(hw * 0.9, 1))
    a = edge * (0.8 - 0.75 * sstep(0.05, 1.0, t)) * (0.8 + 0.4 * n)
    rgb = lerp3((255, 170, 60), (200, 70, 28), np.clip(t * 1.4 + d / 40, 0, 1))
    return to_img(rgb, a)


def flame_vac():
    w, h = 96, 128
    x, y = grid(w, h)
    t = y / h
    hw = 11 + 36 * t ** 0.62
    d = np.abs(x - w / 2)
    inside = sstep(0, 3, hw - d)
    limb = np.exp(-((hw - d) / 5) ** 2) * 0.35
    fade = (1 - sstep(0.15, 1.0, t))
    n = fbm(w, h, 21, 16)
    a = (0.12 * inside * (0.8 + 0.4 * n) + limb * inside) * fade
    rgb = lerp3((150, 185, 255), (235, 244, 255), np.clip((1 - t) * 0.8 + limb, 0, 1))
    return to_img(rgb, a)


def smoke():
    w = h = 64
    x, y = grid(w, h)
    r = np.hypot(x - 32, y - 32) / 30
    n = fbm(w, h, 5, 14)
    dens = np.clip(1 - r + (n - 0.5) * 0.9, 0, 1)
    a = sstep(0.0, 0.6, dens) * 0.6
    lit = 0.7 + 0.3 * (1 - y / h) * (1 - 0.4 * x / w)
    rgb = lerp3((105, 96, 90), (170, 162, 156), np.clip(lit * dens + 0.2, 0, 1))
    return to_img(rgb, a)


def spark():
    x, y = grid(8, 8)
    r = np.hypot(x - 4, y - 4) / 4
    a = np.clip(1 - r, 0, 1) ** 0.9
    rgb = lerp3((255, 170, 60), (255, 250, 225), np.clip(1 - r * 1.4, 0, 1))
    return to_img(rgb, a)


def explosion(i):
    w = h = 64
    x, y = grid(w, h)
    r0 = np.hypot(x - 32, y - 32) / 30
    n = fbm(w, h, 40 + i * 7, 18)
    R = [0.45, 0.62, 0.82, 0.92, 1.0, 1.0][i]
    r = r0 / R
    if i == 0:  # flash
        core = np.clip(1 - r * 1.1, 0, 1) ** 1.3
        halo = np.clip(1 - r0 / 0.9, 0, 1) ** 2 * 0.5
        a = np.clip(core + halo, 0, 1)
        rgb = lerp3((255, 210, 110), (255, 255, 245), np.clip(core * 1.3, 0, 1))
        return to_img(rgb, a)
    dens = np.clip(1.05 - r + (n - 0.5) * 0.85 * np.clip(r + 0.4, 0, 1), 0, 1)
    if i in (1, 2):  # fireball: white-yellow core, orange body, turbulent edge
        a = sstep(0.0, 0.3, dens) * 0.98
        heat = dens ** (1.4 if i == 1 else 1.9)
        rgb = lerp3((190, 60, 20), (255, 225, 140), np.clip(heat * 1.2, 0, 1))
        rgb = np.where((heat > 0.75)[..., None], lerp3((255, 225, 140), (255, 252, 235), np.clip((heat - 0.75) * 4, 0, 1)), rgb)
        return to_img(rgb, a)
    if i == 3:  # fireball cooling, dark smoke billowing out
        a = sstep(0.0, 0.25, dens) * 0.95
        hot = np.clip(dens * 1.5 - 0.65, 0, 1)
        smoke_c = lerp3((46, 42, 40), (96, 88, 82), n)
        rgb = lerp3((255, 120, 40), (255, 190, 90), hot * 0 + 0.3)
        rgb = smoke_c * (1 - hot[..., None]) + rgb * hot[..., None]
        return to_img(rgb, a)
    # frames 4,5: smoke billow with a few fading embers
    fade = 0.9 if i == 4 else 0.4
    a = sstep(0.05, 0.5, dens) * fade
    ember = np.clip(dens * 1.5 - 0.9, 0, 1) * (0.7 if i == 4 else 0)
    rgb = lerp3((42, 38, 36), (100, 92, 86), n)
    rgb = rgb + ember[..., None] * np.array([200, 80, 10], np.float32)
    return to_img(rgb, a)


def plasma_glow():
    """Re-entry bow shock. Leading face is the bottom edge (y max): hot white-yellow rim there,
    orange-red shock shell wrapping upwards, translucent haze inside."""
    w, h = 128, 64
    x, y = grid(w, h)
    dx = (x - w / 2) / 50.0                                # every side has faded out before the border
    dy = (y - 6) / 44.0
    e = np.sqrt(dx * dx + dy * dy)
    shell = np.exp(-((e - 0.9) / 0.13) ** 2)
    haze = (1 - sstep(0.6, 0.97, e)) * 0.75 * sstep(-0.1, 0.5, dy)
    lead = np.exp(-((e - 0.95) / 0.06) ** 2) * sstep(0.0, 0.8, dy)
    outer = np.exp(-((e - 1.0) / 0.14) ** 2) * 0.45 * sstep(0.0, 0.7, dy)
    a = np.clip(shell * 0.85 + haze + outer + lead * 0.5, 0, 1) * sstep(-0.12, 0.45, dy) * (1 - sstep(1.0, 1.26, np.abs(dx))) * (1 - sstep(52.0, 63.0, y))
    n = fbm(w, h, 77, 10)
    a = a * (0.85 + 0.3 * n)
    heat = np.clip(lead * 1.4 + shell * 0.5 + haze * 0.8, 0, 1)
    rgb = lerp3((210, 55, 22), (255, 175, 65), heat)
    rgb = np.where((lead > 0.35)[..., None], lerp3((255, 190, 80), (255, 250, 225), np.clip(lead * 1.3 - 0.3, 0, 1)), rgb)
    return to_img(rgb, np.clip(a, 0, 1))


def plasma_streak():
    w, h = 32, 128
    x, y = grid(w, h)
    t = y / h
    d = np.abs(x - w / 2)
    hw = 13 * (1 - t) ** 1.3 + 0.8
    edge = sstep(0, 1, (hw - d) / np.maximum(hw * 0.9, 1))
    fib = 0.75 + 0.25 * np.sin(x * 1.7 + noise(w, h, 6, 9) * 2.0)
    a = edge * (1 - sstep(0.0, 1.0, t)) ** 1.3 * fib * sstep(0.0, 0.16, t)
    rgb = lerp3((255, 235, 170), (215, 65, 26), np.clip(t * 1.7, 0, 1))
    return to_img(rgb, a)


def gas_jet():
    """RCS cold-gas jet: narrow cone from the nozzle (top) fading to nothing."""
    w, h = 16, 64
    x, y = grid(w, h)
    t = y / h
    d = np.abs(x - w / 2)
    hw = 2.2 + 4.6 * t
    a = (1 - sstep(0.15, 1.0, d / hw)) * (1 - sstep(0.1, 1.0, t)) ** 1.2
    return to_img(np.full((h, w, 3), 255.0), a)


def _ribbons(cv, hw_at, y0, y1, cx, pitch, gap):
    """Conical ribbon canopy: rings of cloth with open gaps between them, dark ribbons every third ring."""
    k, y = 0, y1
    while y - pitch + gap > y0 - 0.1:
        ya, yb = y - pitch + gap, y
        poly = [(cx - hw_at(ya), ya), (cx + hw_at(ya), ya), (cx + hw_at(yb), yb), (cx - hw_at(yb), yb)]
        m = cv.mask().poly(poly)
        cv.fill(m, (70, 78, 94) if k % 3 == 1 else (226, 219, 198), xr=(cx, hw_at(yb)), outline=False)
        k += 1
        y -= pitch
    for f in (-0.94, -0.6, -0.22, 0.22, 0.6, 0.94):        # radial tapes holding the rings together
        pts = [(cx + f * hw_at(yy), yy) for yy in np.linspace(y0, y1, 9)]
        cv.fill(cv.mask().line(pts, 0.7), (150, 144, 128), outline=False, flat=True)


def drogue_full():
    w, h = 64, 48
    cv = Cv(w, h)
    cx = w / 2

    def hw_at(y):
        u = min(max((y - 1.0) / 41.0, 0.0), 1.0)
        return 5.0 + 26.5 * u ** 0.72                      # cone with a flat open vent at the top
    _ribbons(cv, hw_at, 1.0, 42.0, cx, 5.2, 1.3)
    return cv.finish()


def drogue_semi():
    w, h = 26, 48
    cv = Cv(w, h)
    cx = w / 2

    def hw_at(y):
        u = min(max((y - 1.0) / 27.0, 0.0), 1.0)
        return 2.5 + 8.5 * np.sin(np.pi * (0.12 + 0.72 * u)) ** 0.9
    _ribbons(cv, hw_at, 1.0, 28.0, cx, 4.6, 1.1)
    for k in range(5):
        x = cx - 6 + 3 * k
        cv.fill(cv.mask().line([(x, 27.5), (cx, 47.2)], 0.4), (215, 220, 226), outline=False, flat=True)
    return cv.finish()


def soft_circle():
    x, y = grid(64, 64)
    r = np.hypot(x - 32, y - 32) / 32
    a = (1 - sstep(0.0, 1.0, r)) ** 1.1
    return to_img(np.full((64, 64, 3), 255.0), a)


def star():
    a = np.array([[0, .45, .45, 0], [.45, 1, 1, .45], [.45, 1, 1, .45], [0, .45, .45, 0]], np.float32)
    return to_img(np.full((4, 4, 3), 255.0), a)


def sun_glow():
    w = h = 128
    x, y = grid(w, h)
    r = np.hypot(x - 64, y - 64) / 64
    core = np.exp(-(r / 0.16) ** 2)
    halo = (1 - sstep(0, 1, r)) ** 2.2
    a = np.clip(core + halo * 0.75, 0, 1)
    rgb = lerp3((255, 190, 90), (255, 250, 225), np.clip(core * 1.2, 0, 1))
    return to_img(rgb, a)


ORANGE_C = (236, 116, 40)


def gore_dome(cv, x0, x1, ytop, ybot, n):
    """Dome canopy with n alternating orange/white gores that bulge slightly."""
    w = x1 - x0
    cx = (x0 + x1) / 2
    pts = []
    for i in range(41):
        a = np.pi * i / 40
        pts.append((cx - np.cos(a) * w / 2, ybot - np.sin(a) * (ybot - ytop)))
    dome = cv.mask().poly(pts)
    for k in range(n):
        xa = x0 + w * k / n
        xb = x0 + w * (k + 1) / n
        dome = dome | (cv.mask().ellipse(xa + 0.3, ybot - 2.2, xb - 0.3, ybot + 2.0) & cv.mask().rect(x0, ybot - 2.2, x1, ybot + 3))
    cv.fill(dome, HULL, xr=(cx, w / 2))
    inner = dome.erode(0.8)
    for k in range(0, n, 2):
        strip = cv.mask().rect(x0 + w * k / n, ytop - 1, x0 + w * (k + 1) / n, ybot + 3)
        cv.fill(strip & inner, ORANGE_C, xr=(cx, w / 2), outline=False)
    gw = w / n
    cv.modulate(inner, lambda u, x, y: 0.84 + 0.16 * np.sin(np.pi * (((x - x0) / gw) % 1)) ** 0.7, xr=(cx, w / 2))
    cv.modulate(inner, lambda u, x, y: 1.0 - 0.18 * np.clip((y - ytop) / (ybot - ytop), 0, 1) ** 2)
    for k in range(1, n):
        xx = x0 + w * k / n
        cv.seam(xx, ytop + 1, xx, ybot, inner, 0.4, 0.8)
    return dome


def canopy_full():
    cv = Cv(80, 48)
    gore_dome(cv, 0.5, 79.5, 2, 33, 8)
    return cv.finish()


def canopy_lines():
    cv = Cv(80, 48)
    for k in range(9):
        x = 0.5 + 79 * k / 8
        cv.fill(cv.mask().line([(x, 33), (40, 47.4)], 0.4), (215, 220, 226), outline=False, flat=True)
    return cv.finish()


def canopy_semi():
    w, h = 26, 48
    cv = Cv(w, h)
    cx = w / 2
    pl, pr = [], []
    for i in range(31):
        t = i / 30
        hw = 12.5 * np.sin(np.pi * min(t, 1) ** 0.75) ** 0.8
        pl.append((cx - hw, 1 + 30 * t))
        pr.append((cx + hw, 1 + 30 * t))
    sh = cv.mask().poly(pl + pr[::-1])
    cv.fill(sh, HULL, xr=(cx, 12.5))
    inner = sh.erode(0.8)
    cv.fill(cv.mask().rect(cx - 4.5, 0, cx + 4.5, 40) & inner, ORANGE_C, xr=(cx, 12.5), outline=False)
    cv.modulate(inner, lambda u, x, y: 0.86 + 0.14 * np.sin(np.pi * ((x - 0.5) / 4.33 % 1)) ** 0.7)
    for xx in (cx - 4.5, cx + 4.5):
        cv.seam(xx, 3, cx + (xx - cx) * 0.3, 30, inner, 0.4, 0.8)
    for k in range(5):
        x = cx - 8 + 4 * k
        cv.fill(cv.mask().line([(x, 28), (cx, 47.2)], 0.4), (215, 220, 226), outline=False, flat=True)
    return cv.finish()
