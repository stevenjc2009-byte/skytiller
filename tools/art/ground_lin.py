"""ground_lin.py - the ground tiles for smooth (linear) sampling: gfx/ground/lin_<kind>.png

The pixel tiles made by ground_tex.py (soil, regolith, strata, ice, blotch) carry grey 0 or 255 on a
per-pixel alpha, and clear pixels are grey 0. Sampled linearly, a light pixel next to a clear one
would blend towards black and ring dark. Here every clear pixel takes the grey of the translucent
pixels around it (alpha bleeding, wrapping round the edges: the tiles stay seamless), so a blend
only ever moves between greys that mean something. Sizes and alpha are untouched.

Written for the ground layers of source/render/groundtex.c (gfx/gt_<kind>.t3s, la8, 128 x 128).
Run from the repo root, after ground_tex.py:
  py -3 -I tools/art/ground_lin.py
"""
import site
from pathlib import Path

site.addsitedir(site.getusersitepackages())

import numpy as np                     # noqa: E402
from PIL import Image                  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
DIR = ROOT / "gfx/ground"
KINDS = ("soil", "regolith", "strata", "ice", "blotch")


def blur3(a):
    """3 x 3 box blur, wrapping at the edges."""
    s = np.zeros_like(a)
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            s += np.roll(np.roll(a, dy, 0), dx, 1)
    return s / 9.0


def bleed(grey, alpha):
    """Grey of every clear pixel := the alpha-weighted grey of the pixels around it."""
    grey = grey.astype(float)
    known = alpha > 0
    for _ in range(64):
        if known.all():
            break
        num = blur3(np.where(known, grey, 0.0) * np.where(known, alpha, 0.0))
        den = blur3(np.where(known, alpha, 0.0))
        fill = (~known) & (den > 1e-6)
        grey[fill] = num[fill] / den[fill]
        known = known | fill
    return grey


def main():
    for k in KINDS:
        im = np.asarray(Image.open(DIR / f"{k}.png").convert("RGBA"), dtype=np.uint8)
        a = im[..., 3].astype(float)
        g = bleed(im[..., 0], a)
        out = np.zeros_like(im)
        out[..., :3] = np.clip(np.rint(g), 0, 255).astype(np.uint8)[..., None]
        out[..., 3] = im[..., 3]
        Image.fromarray(out, "RGBA").save(DIR / f"lin_{k}.png")
        print("wrote lin_%s.png  clear pixels %d  grey of the bled ones %.0f..%.0f"
              % (k, int((a == 0).sum()), g[a == 0].min() if (a == 0).any() else 0, g[a == 0].max() if (a == 0).any() else 0))


if __name__ == "__main__":
    main()
