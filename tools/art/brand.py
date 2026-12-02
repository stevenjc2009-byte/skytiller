"""App icon, banner (own vector lettering) and banner jingle."""
import wave
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
from .common import *
from . import fx


def rocket_img():
    """Big upright grey-metal rocket (nose up) 70x200, transparent."""
    from .mech import bell, ribbed, isogrid, plate
    w, h = 70, 200
    cv = Cv(w, h)
    cx = w / 2
    for s_ in (-1, 1):  # fins
        f = cv.mask().poly([(cx + s_ * 14, 134), (cx + s_ * 33, 170), (cx + s_ * 33, 190), (cx + s_ * 14, 178)])
        cv.fill(f, (200, 204, 210), flat=True)
        cv.modulate(f.erode(1), lambda u, x, y: 1.1 - 0.006 * (x + y * 0.5) * 0 - 0.004 * y + 0.0)
        cv.mul(cv.mask().line([(cx + s_ * 14, 134), (cx + s_ * 33, 170)], 2.6) & f, 0.62)
    bell(cv, cx, 172, 195, 14, 30, lip=3.0, bands=3.0)
    plate(cv, cx, 168, 173, 34)
    body = cv.mask().rect(cx - 16, 56, cx + 16, 170) | cv.mask().poly(ogive_poly(cx, 57, 54, 16, tip=2.5))
    body = body.smooth(0.8)
    cv.fill(body, HULL, xr=(cx, 16))
    inner = body.erode(1.2)
    cv.fill(cv.mask().rect(0, 0, w, 26) & inner, DARK, ref=body, outline=False)
    cv.seam(0, 26, w, 26, inner, 0.8, 0.62)
    sk = cv.mask().rect(0, 142, w, 168) & inner
    cv.fill(sk, (205, 209, 214), xr=(cx, 16), outline=False)
    ribbed(cv, sk, 12, 0.36, xr=(cx, 16))
    gm = cv.mask().rect(0, 108, w, 124) & inner
    cv.fill(gm, (170, 174, 180), xr=(cx, 16), outline=False)
    isogrid(cv, gm, 16, 3.4, 0.26, xr=(cx, 16))
    for y in (108, 124, 142, 90):
        cv.seam(0, y, w, y, inner, 0.7, 0.62)
    cv.fill(cv.mask().circle(cx, 72, 8.0), DARK, outline=False)
    cv.fill(cv.mask().circle(cx, 72, 6.4), GLASS, outline=False)
    cv.lighten(cv.mask().ellipse(cx - 4, 67, cx - 0.5, 72), 0.5)
    return cv.finish()


def place_rocket(base, cx, cy, height, angle, flame=True):
    r = rocket_img()
    canvas = Image.new('RGBA', (160, 340), (0, 0, 0, 0))
    if flame:
        fo = fx.flame_outer().resize((72, 190), Image.LANCZOS)
        fc = fx.flame_core().resize((40, 120), Image.LANCZOS)
        canvas.alpha_composite(fo, (44 - 0, 190))
        canvas.alpha_composite(fc, (60, 192))
    canvas.alpha_composite(r, (45, 0))
    canvas = canvas.rotate(-angle, Image.BICUBIC, center=(80, 100), expand=True)
    s = height / 200.0
    canvas = canvas.resize((max(1, int(canvas.width * s)), max(1, int(canvas.height * s))), Image.LANCZOS)
    base.alpha_composite(canvas, (int(cx - canvas.width / 2), int(cy - canvas.height * 0.3)))


def space_bg(w, h, seed, planet):
    rng = np.random.RandomState(seed)
    y = np.linspace(0, 1, h)[:, None, None]
    top, bot = np.array([8, 12, 34.0]), np.array([30, 52, 98.0])
    img = (top + (bot - top) * y ** 1.4) * np.ones((1, w, 1))
    im = Image.fromarray(img.astype(np.uint8), 'RGB').convert('RGBA')
    d = ImageDraw.Draw(im)
    for _ in range(int(w * h / 260)):
        x, yy = rng.randint(0, w), rng.randint(0, int(h * 0.8))
        v = int(rng.uniform(120, 255))
        d.point((x, yy), fill=(v, v, min(255, v + 20), 255))
    S4 = 4
    big = Image.new('RGBA', (w * S4, h * S4), (0, 0, 0, 0))
    bd = ImageDraw.Draw(big)
    cx, cy, r = planet
    for k in range(10):  # atmosphere glow
        rr = r + (10 - k) * 1.6
        bd.ellipse([(cx - rr) * S4, (cy - rr) * S4, (cx + rr) * S4, (cy + rr) * S4], fill=(90, 190, 230, 14))
    bd.ellipse([(cx - r) * S4, (cy - r) * S4, (cx + r) * S4, (cy + r) * S4], fill=(40, 120, 170, 255))
    bd.ellipse([(cx - r + 3) * S4, (cy - r + 3) * S4, (cx + r) * S4, (cy + r) * S4], fill=(32, 96, 150, 255))
    bd.ellipse([(cx - r * 0.85) * S4, (cy - r * 0.86) * S4, (cx + r * 0.7) * S4, (cy + r * 0.8) * S4], fill=(46, 130, 120, 255))
    bd.arc([(cx - r) * S4, (cy - r) * S4, (cx + r) * S4, (cy + r) * S4], 200, 340, fill=(190, 235, 255, 255), width=3 * S4)
    im.alpha_composite(big.resize((w, h), Image.LANCZOS))
    return im


def icon():
    im = space_bg(48, 48, 1, (14, 78, 50))
    place_rocket(im, 26, 6, 30, 28)
    out = Image.new('RGBA', (48, 48))
    mask = Image.new('L', (48 * 4, 48 * 4), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, 191, 191], radius=36, fill=255)
    out.paste(im, (0, 0), mask.resize((48, 48), Image.LANCZOS))
    return out


GLYPHS = {
    'S': (0.8, [[(0.92, 0.2), (0.8, 0.06), (0.5, 0.0), (0.2, 0.06), (0.08, 0.22), (0.2, 0.4), (0.5, 0.5),
                 (0.8, 0.6), (0.92, 0.78), (0.8, 0.94), (0.5, 1.0), (0.2, 0.94), (0.08, 0.8)]]),
    'K': (0.85, [[(0.1, 0), (0.1, 1)], [(0.9, 0), (0.1, 0.58)], [(0.35, 0.42), (0.92, 1)]]),
    'Y': (0.9, [[(0.05, 0), (0.5, 0.55), (0.95, 0)], [(0.5, 0.55), (0.5, 1)]]),
    'T': (0.85, [[(0.05, 0), (0.95, 0)], [(0.5, 0), (0.5, 1)]]),
    'I': (0.22, [[(0.11, 0), (0.11, 1)]]),
    'L': (0.75, [[(0.12, 0), (0.12, 1), (0.92, 1)]]),
    'E': (0.75, [[(0.9, 0), (0.12, 0), (0.12, 1), (0.9, 1)], [(0.12, 0.5), (0.75, 0.5)]]),
    'R': (0.85, [[(0.1, 1), (0.1, 0), (0.65, 0), (0.9, 0.12), (0.9, 0.38), (0.65, 0.5), (0.1, 0.5)],
                 [(0.55, 0.5), (0.92, 1)]]),
}


def lettering(text, x0, y0, sx, sy, stroke, gap):
    """Return (mask_L at 4x for a 256x128 canvas)."""
    m = Image.new('L', (256 * 4, 128 * 4), 0)
    d = ImageDraw.Draw(m)
    x = x0
    for ch in text:
        wd, strokes = GLYPHS[ch]
        for st in strokes:
            pts = [((x + px_ * sx) * 4, (y0 + py * sy) * 4) for px_, py in st]
            d.line(pts, fill=255, width=int(stroke * 4), joint='curve')
            r = stroke * 2
            for p in (pts[0], pts[-1]):
                d.ellipse([p[0] - r, p[1] - r, p[0] + r, p[1] + r], fill=255)
        x += (wd + gap) * sx
    return m


def banner():
    im = space_bg(256, 128, 2, (205, 215, 120))
    place_rocket(im, 70, 56, 60, 30)
    text = 'SKYTILLER'
    m = lettering(text, 16, 12, 22.5, 30, 5.2, 0.4)
    mm = np.asarray(m) > 127
    big = np.asarray(im.resize((1024, 512), Image.BICUBIC)).astype(np.float32)
    ys = np.arange(512)[:, None] / 4.0
    t = np.clip((ys - 10) / 38, 0, 1)
    fill = np.array([246, 248, 250.0]) * (1 - t)[..., None] + np.array([118, 124, 134.0]) * t[..., None]
    shadow = np.roll(np.roll(np.asarray(m.filter(ImageFilter.MaxFilter(7))) > 127, 10, 0), 6, 1)
    outl = np.asarray(m.filter(ImageFilter.MaxFilter(7))) > 127
    big[shadow] = big[shadow] * 0.35
    big[outl] = (14, 18, 30, 255)
    big[mm] = np.concatenate([np.broadcast_to(fill, (512, 1024, 3))[mm], np.full((mm.sum(), 1), 255.0)], 1)
    # orange underline
    ul = Image.new('L', (1024, 512), 0)
    ImageDraw.Draw(ul).rounded_rectangle([16 * 4, 52 * 4, 240 * 4, 56 * 4], radius=8, fill=255)
    u = np.asarray(ul) > 127
    big[u] = (190, 196, 204, 255)
    out = Image.fromarray(big.astype(np.uint8), 'RGBA').resize((256, 128), Image.LANCZOS)
    d = ImageDraw.Draw(out)
    return out


def banner_wav(path):
    sr = 22050
    n = int(sr * 2.5)
    t = np.arange(n) / sr
    rng = np.random.RandomState(9)
    noise = rng.randn(n)
    # time-varying one-pole lowpass: cutoff rises 200 -> 3500 Hz
    fc = 200 + 3300 * (t / 2.0).clip(0, 1) ** 2
    alpha = 1 - np.exp(-2 * np.pi * fc / sr)
    y = np.zeros(n)
    z = 0.0
    for i in range(n):
        z += alpha[i] * (noise[i] - z)
        y[i] = z
    env = np.clip(t / 1.7, 0, 1) ** 2 * np.clip((2.1 - t) / 0.4, 0, 1)
    whoosh = y * env
    whoosh /= np.abs(whoosh).max() + 1e-9
    tone = np.sin(2 * np.pi * np.cumsum(90 + 300 * (t / 2.0).clip(0, 1) ** 2) / sr) * env * 0.3
    sig = whoosh * 0.55 + tone
    tc = np.clip(t - 1.55, 0, None)
    chime = np.zeros(n)
    for f, a in ((880, 1.0), (1318.5, 0.5), (1760, 0.3)):
        chime += a * np.sin(2 * np.pi * f * tc)
    chime *= np.exp(-tc * 3.2) * (t >= 1.55) * np.clip(tc / 0.005, 0, 1)
    sig = sig + chime * 0.35
    sig = sig / np.abs(sig).max() * 0.35
    sig *= np.clip((2.5 - t) / 0.15, 0, 1)
    data = (sig * 32767).astype('<i2')
    with wave.open(str(path), 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(sr)
        w.writeframes(data.tobytes())
