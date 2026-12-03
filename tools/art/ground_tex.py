"""ground_tex.py - pixel textures laid over the ground seen close up (gfx/ground.t3s).

  gfx/ground/<kind>.png  128 x 128 RGBA, seamless both ways. Dark or light translucent pixels
                         on clear ones, so the body's own ground colour shows through.

Kinds (source/render/groundtex.c picks one per body): soil, regolith, strata, ice, blotch.
All made by this script's own seeded noise. Run from the repo root:
  py -3 -I tools/art/ground_tex.py
"""
import site
from pathlib import Path

site.addsitedir(site.getusersitepackages())

import numpy as np                     # noqa: E402
from PIL import Image                  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "gfx/ground"
N = 128
# level -> (grey, alpha): deep shadow, shadow, clear, light, bright
LEVELS = {-2: (0, 92), -1: (0, 46), 0: (0, 0), 1: (255, 34), 2: (255, 70)}


def noise(rng, fx, fy):
    """Seamless smooth value noise: fx x fy lattice cells over the tile, 0..1."""
    t = rng.random((fy, fx))
    y, x = np.meshgrid((np.arange(N) + 0.5) / N * fy, (np.arange(N) + 0.5) / N * fx, indexing="ij")
    iy, ix = np.floor(y).astype(int), np.floor(x).astype(int)
    u, v = x - ix, y - iy
    u, v = u * u * (3 - 2 * u), v * v * (3 - 2 * v)
    a, b = t[iy % fy, ix % fx], t[iy % fy, (ix + 1) % fx]
    c, d = t[(iy + 1) % fy, ix % fx], t[(iy + 1) % fy, (ix + 1) % fx]
    return (a * (1 - u) + b * u) * (1 - v) + (c * (1 - u) + d * u) * v


def fbm(rng, fx, fy, oct=3):
    s, w = 0.0, 0.0
    for o in range(oct):
        s = s + noise(rng, fx << o, fy << o) * 0.55 ** o
        w += 0.55 ** o
    return s / w


def bands(n, lo2, lo1, hi1, hi2):
    """Noise -> levels by share of the tile (quantiles)."""
    q = np.quantile(n, [lo2, lo1, hi1, hi2])
    L = np.zeros((N, N), int)
    L[n < q[1]] = -1
    L[n < q[0]] = -2
    L[n > q[2]] = 1
    L[n > q[3]] = 2
    return L


def put(L, x, y, v):
    L[y % N, x % N] = v


def pebbles(L, rng, count, rmax):
    """Small round stones: light on top, dark underneath."""
    for _ in range(count):
        x, y, r = rng.integers(N), rng.integers(N), rng.integers(1, rmax + 1)
        for dy in range(-r, r + 1):
            for dx in range(-r - 1, r + 2):
                if dx * dx / ((r + 0.6) ** 2) + dy * dy / ((r + 0.2) ** 2) <= 1.0:
                    put(L, x + dx, y + dy, 2 if dy < -r * 0.3 else (1 if dy <= r * 0.3 else -2))


def soil(rng):
    L = bands(fbm(rng, 10, 12), 0.10, 0.34, 0.74, 0.94)
    pebbles(L, rng, 34, 2)
    return L


def regolith(rng):
    L = bands(fbm(rng, 9, 11), 0.08, 0.32, 0.72, 0.95)
    pebbles(L, rng, 46, 2)
    pebbles(L, rng, 9, 4)
    for _ in range(90):                # fine grit
        put(L, rng.integers(N), rng.integers(N), rng.choice([-2, 2]))
    return L


def strata(rng):
    wob = (fbm(rng, 4, 4) - 0.5) * 26.0
    y = np.arange(N)[:, None] + wob
    row = noise(rng, 2, 16)
    n = 0.5 + 0.5 * np.sin(2 * np.pi * y / 16.0 + row * 3.0) + 0.8 * fbm(rng, 14, 18, 2)
    L = bands(n, 0.10, 0.36, 0.72, 0.94)
    pebbles(L, rng, 14, 2)
    return L


def ice(rng):
    L = bands(fbm(rng, 6, 7), 0.0, 0.26, 0.66, 0.90)
    L[L == -2] = -1
    for _ in range(26):                # cracks: short jagged dark lines with a lit edge
        x, y = float(rng.integers(N)), float(rng.integers(N))
        a = rng.random() * np.pi
        for _ in range(rng.integers(14, 44)):
            put(L, int(x), int(y), -2)
            put(L, int(x) + 1, int(y), 2)
            a += rng.normal() * 0.35
            x += np.cos(a)
            y += np.sin(a)
    return L


def blotch(rng):
    L = bands(fbm(rng, 5, 6, 4), 0.12, 0.36, 0.68, 0.90)
    pebbles(L, rng, 12, 3)
    return L


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    for k, f in enumerate((soil, regolith, strata, ice, blotch)):
        L = f(np.random.default_rng(900 + k))
        im = np.zeros((N, N, 4), np.uint8)
        for lv, (g, a) in LEVELS.items():
            im[L == lv] = (g, g, g, a)
        Image.fromarray(im, "RGBA").save(OUT / f"{f.__name__}.png")
        print("wrote", f.__name__, {lv: int((L == lv).sum()) for lv in LEVELS})


if __name__ == "__main__":
    main()
