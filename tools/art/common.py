"""Shared drawing toolkit: 4x supersampled masks, cylindrical shading, outlines."""
import numpy as np
from PIL import Image, ImageDraw, ImageChops, ImageFilter

S = 8  # supersample
Q = 4  # widths / erosions round to 1/Q pixel whatever S is (so the drawings keep their look)
OUT = 1  # output pixels per sprite pixel of Cv.finish (gen_art sets 2 for the sharp sheets)


def qz(v):
    """v sprite pixels rounded down to 1/Q pixel, in supersampled pixels."""
    return int(v * Q) * (S // Q)


def hexc(h):
    h = h.lstrip('#')
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


HULL = hexc('F3F4F6')
METAL = hexc('787D84')
ABL = hexc('6A5E57')
GLASS = hexc('46586E')


def mix(a, b, t):
    return tuple(a[i] * (1 - t) + b[i] * t for i in range(3))


def erode_arr(a, k, pad=False):
    """Square erosion by k supersampled pixels. pad=True: image edge counts as inside."""
    k = int(k)
    if k <= 0:
        return a
    p = np.pad(a, k, mode='edge') if pad else np.pad(a, k, mode='constant', constant_values=False)
    h, w = a.shape
    o = np.ones((h + 2 * k, w), bool)
    for dx in range(2 * k + 1):
        o &= p[:, dx:dx + w]
    out = np.ones((h, w), bool)
    for dy in range(2 * k + 1):
        out &= o[dy:dy + h]
    return out


class Mask:
    def __init__(self, w, h, im=None):
        self.w, self.h = w, h
        self.im = im if im is not None else Image.new('L', (w * S, h * S), 0)
        self.d = ImageDraw.Draw(self.im)

    @staticmethod
    def _p(pts):
        return [(x * S, y * S) for x, y in pts]

    def poly(self, pts):
        self.d.polygon(self._p(pts), fill=255)
        return self

    def rect(self, x0, y0, x1, y1):
        self.d.rectangle([x0 * S, y0 * S, max(x1 * S - 1, x0 * S), max(y1 * S - 1, y0 * S)], fill=255)
        return self

    def rrect(self, x0, y0, x1, y1, r):
        self.d.rounded_rectangle([x0 * S, y0 * S, x1 * S - 1, y1 * S - 1], radius=r * S, fill=255)
        return self

    def ellipse(self, x0, y0, x1, y1):
        self.d.ellipse([x0 * S, y0 * S, x1 * S - 1, y1 * S - 1], fill=255)
        return self

    def circle(self, x, y, r):
        return self.ellipse(x - r, y - r, x + r, y + r)

    def line(self, pts, wd):
        pp = self._p(pts)
        self.d.line(pp, fill=255, width=max(S // Q, qz(wd)))
        for p in (pp[0], pp[-1]):
            r = wd * S / 2
            self.d.ellipse([p[0] - r, p[1] - r, p[0] + r, p[1] + r], fill=255)
        return self

    def a(self):
        return np.asarray(self.im) > 127

    def _new(self, im):
        return Mask(self.w, self.h, im)

    def __and__(self, o):
        return self._new(ImageChops.multiply(self.im, o.im))

    def __or__(self, o):
        return self._new(ImageChops.lighter(self.im, o.im))

    def __sub__(self, o):
        return self._new(ImageChops.subtract(self.im, o.im))

    def smooth(self, r):
        im = self.im.filter(ImageFilter.GaussianBlur(r * S)).point(lambda v: 255 if v > 127 else 0)
        return self._new(im)

    def erode(self, k, pad=False):
        a = erode_arr(self.a(), qz(k), pad)
        return self._new(Image.fromarray((a * 255).astype(np.uint8)))


def shade_ramp(base, k):
    base = np.array(base, np.float32)
    k = k[..., None]
    return base * k + (1 - k) * np.array([2, 8, 22], np.float32)


class Cv:
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.rgb = np.zeros((h * S, w * S, 3), np.float32)
        self.al = np.zeros((h * S, w * S), bool)

    def mask(self):
        return Mask(self.w, self.h)

    def u_map(self, m, ref=None, xr=None):
        a = (ref or m).a()
        H, W = a.shape
        xs = (np.arange(W)[None, :] + 0.5)
        if xr is not None:
            cx, hw = xr[0] * S, xr[1] * S
            u = np.broadcast_to((xs - (cx - hw)) / (2 * hw), (H, W))
        else:
            has = a.any(1)
            left = np.where(has, a.argmax(1), 0)[:, None]
            right = np.where(has, W - 1 - a[:, ::-1].argmax(1), 0)[:, None]
            u = (xs - left) / np.maximum(right - left + 1, 1)
        return np.clip(u, 0, 1)

    def shade_map(self, m, ref=None, xr=None):
        return cyl_k(self.u_map(m, ref, xr))

    def modulate(self, m, fn, ref=None, xr=None):
        u = self.u_map(m, ref, xr)
        H, W = u.shape
        yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
        mult = fn(u, (xx + 0.5) / S, (yy + 0.5) / S)
        a = m.a() & self.al
        self.rgb[a] *= mult[a][:, None]

    def fill(self, m, base, ref=None, xr=None, outline=True, ow=1.0, flat=False, pad=False, ocol=None):
        a = m.a()
        if outline:
            inner = erode_arr(a, qz(ow), pad)
            ring = a & ~inner
            rim = ring
        else:
            inner = a
            rim = None
        if flat:
            col = np.broadcast_to(np.array(base, np.float32), self.rgb.shape)
        else:
            col = shade_ramp(base, self.shade_map(m, ref, xr))
        self.rgb[inner] = col[inner]
        if rim is not None:
            self.rgb[rim] = col[rim] * 0.78
        self.al |= a

    def flat(self, m, color, clip=None):
        a = m.a() & (clip.a() if clip else self.al)
        self.rgb[a] = color

    def mul(self, m, f, clip=True):
        a = m.a() & (self.al if clip else True)
        self.rgb[a] *= f

    def lighten(self, m, t):
        a = m.a() & self.al
        self.rgb[a] = self.rgb[a] * (1 - t) + 255 * t

    def seam(self, x0, y0, x1, y1, clip, wd=0.6, f=0.7):
        m = self.mask().line([(x0, y0), (x1, y1)], wd) & clip
        self.mul(m, f)
        dy = 0.7 if abs(y1 - y0) < abs(x1 - x0) else 0
        dx = 0.7 if dy == 0 else 0
        m2 = self.mask().line([(x0 + dx, y0 + dy), (x1 + dx, y1 + dy)], wd * 0.7) & clip
        self.lighten(m2 - m, 0.22)

    def rivet(self, x, y, r=0.8):
        m = self.mask().circle(x, y, r)
        self.mul(m, 0.62)
        self.lighten(self.mask().circle(x - r * 0.3, y - r * 0.3, r * 0.45), 0.55)

    def noise(self, m, amp, seed, scale=2):
        rng = np.random.RandomState(seed)
        h, w = self.al.shape
        n = rng.rand(h // (S // 2 * scale) + 1, w // (S // 2 * scale) + 1)
        n = np.kron(n, np.ones((S // 2 * scale, S // 2 * scale)))[:h, :w]
        a = m.a() & self.al
        self.rgb[a] *= (1 + (n[a] - 0.5) * 2 * amp)[:, None]

    def finish(self):
        h, w = self.al.shape
        out = np.zeros((h, w, 4), np.uint8)
        out[..., :3] = np.clip(self.rgb, 0, 255).astype(np.uint8)
        out[..., 3] = self.al * 255
        im = Image.fromarray(out, 'RGBA')
        return im.resize((self.w * OUT, self.h * OUT), Image.LANCZOS)


def ogive_hw(R, L, y):
    """Tangent ogive half width at distance y from base (0..L)."""
    rho = (R * R + L * L) / (2 * R)
    v = rho * rho - (L - y) ** 2
    return max(np.sqrt(max(v, 0)) + R - rho, 0)


def ogive_poly(cx, y_base, L, R, n=24, tip=0.8):
    """Polygon of a nose cone, base at y_base, tip up (y decreasing)."""
    pts_l, pts_r = [], []
    for i in range(n + 1):
        y = L * i / n
        hw = max(ogive_hw(R, L, L - y), tip if i == n else 0)
        pts_l.append((cx - hw, y_base - y))
        pts_r.append((cx + hw, y_base - y))
    return pts_l + pts_r[::-1]


def save(im, path):
    import os
    os.makedirs(os.path.dirname(path), exist_ok=True)
    im.save(path)


DARK = hexc('555A61')   # dark structural grey (highlight colour)
BELLC = hexc('5C6066')  # engine bell charcoal (highlight colour)
PROF_U = [0, 0.05, 0.2, 0.35, 0.5, 0.75, 0.9, 0.95, 1.0]
PROF_K = [0.58, 0.72, 0.92, 1.0, 0.94, 0.78, 0.64, 0.69, 0.58]


def cyl_k(u):
    """Shared cylinder lighting profile: dark left rim, highlight at 35%, long falloff, faint 2nd reflection."""
    return np.interp(u, PROF_U, PROF_K).astype(np.float32)
