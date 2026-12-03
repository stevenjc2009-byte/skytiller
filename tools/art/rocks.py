"""rocks.py - loose rocks lying on rocky bodies (gfx/ground/rocks.png, in gfx/ground.t3s).

128 x 128 RGBA grey sheet, tinted with the body's own rock colour when drawn:
  row y 0..63     two big rocks, 64 x 64 each
  rows 64, 96     eight small rocks, 32 x 32 each
Every rock stands on the bottom edge of its cell. Flat facets, lit from the upper left.
Run from the repo root:  py -3 -I tools/art/rocks.py
"""
import site
from pathlib import Path

site.addsitedir(site.getusersitepackages())

import numpy as np                     # noqa: E402
from PIL import Image                  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "gfx/ground/rocks.png"
TONES = np.array([96, 134, 172, 208, 240])


def rock(rng, n, wfrac, hfrac):
    """One rock in an n x n cell: (grey, mask)."""
    # Outline: a rough dome as radii from the middle of the base.
    k = 9
    ang = np.linspace(np.pi, 0.0, k)
    rx = wfrac * n * 0.5 * (0.82 + 0.18 * rng.random(k))
    ry = hfrac * n * (0.72 + 0.28 * rng.random(k))
    px, py = np.cos(ang) * rx, np.sin(ang) * ry
    px = np.concatenate([px, [px[-1] * 0.9, px[0] * 0.9]])
    py = np.concatenate([py, [-2.0, -2.0]])
    yy, xx = np.mgrid[0:n, 0:n]
    X = xx + 0.5 - n * 0.5
    Y = n - (yy + 0.5)
    inside = np.zeros((n, n), bool)
    m = len(px)
    for i in range(m):
        j = (i + 1) % m
        hit = (py[i] > Y) != (py[j] > Y)
        with np.errstate(divide="ignore", invalid="ignore"):
            cut = (px[j] - px[i]) * (Y - py[i]) / (py[j] - py[i]) + px[i]
        inside ^= hit & (X < cut)
    # Facets: nearest of a few seed points, each with its own slope -> its own tone.
    s = 6 if n == 64 else 4
    sx = (rng.random(s) - 0.5) * wfrac * n
    sy = rng.random(s) * hfrac * n
    d = [(X - sx[i]) ** 2 + ((Y - sy[i]) * 1.2) ** 2 for i in range(s)]
    f = np.argmin(np.stack(d), axis=0)
    light = np.array([-sx[i] / (wfrac * n) + 0.9 * sy[i] / (hfrac * n) for i in range(s)])
    light = light + rng.normal(0, 0.08, s)
    lv = light[f] + 0.25 * (Y / (hfrac * n)) - 0.2 * (X / (wfrac * n))
    lo, hi = np.quantile(lv[inside], [0.04, 0.96])
    t = np.clip((lv - lo) / (hi - lo + 1e-6), 0, 1) * 3.2 + 0.7
    t = t + (rng.random((n, n)) - 0.5) * 0.35           # a little grain
    # Lit upper-left rim, dark foot.
    up = np.zeros_like(inside); up[1:, :] = inside[:-1, :]
    lf = np.zeros_like(inside); lf[:, 1:] = inside[:, :-1]
    t = np.where(inside & ~up, t + 0.8, t)
    t = np.where(inside & ~lf, t + 0.4, t)
    t = np.where(Y < 2, t - 1.2, t)
    return TONES[np.clip(np.round(t), 0, 4).astype(int)], inside


def main():
    rng = np.random.default_rng(4107)
    sheet = np.zeros((128, 128, 4), np.uint8)

    def put(x, y, g, m):
        n = g.shape[0]
        cell = sheet[y:y + n, x:x + n]
        cell[..., :3][m] = g[m][:, None]
        cell[..., 3] = np.where(m, 255, 0)

    big = [(0.92, 0.62), (0.70, 0.86)]
    for i, (w, h) in enumerate(big):
        put(64 * i, 0, *rock(rng, 64, w, h))
    small = [(0.9, 0.5), (0.6, 0.45), (0.8, 0.75), (0.5, 0.4), (0.95, 0.38), (0.45, 0.6), (0.7, 0.55), (0.38, 0.3)]
    for i, (w, h) in enumerate(small):
        put(32 * (i % 4), 64 + 32 * (i // 4), *rock(rng, 32, w, h))
    Image.fromarray(sheet).save(OUT)
    print("rocks ok")


if __name__ == "__main__":
    main()
