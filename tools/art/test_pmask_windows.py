"""Paint must not touch windows, bells, lights or dark details (stage 3 paint rework).
Checks the SHIPPED sharp masks (gfx/pmaskh) against the sharp part sprites (gfx/partsh): on every pixel that is
clearly not hull (dark, lum < 100, or coloured, max-min >= 70) the mask weight is ~0 and painting it with any
colour leaves the pixel unchanged; on real hull pixels the paint does show (so the check can go green and
red). Also re-derives the masks with tools/art/pmask.py and compares.
Usage: py -3 -X utf8 tools/art/test_pmask_windows.py [--sabotage]   exit 1 on failure.
--sabotage: makes pmask.py call every pixel hull (must FAIL, proves the check can go red)."""
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT / 'tools' / 'art'))
import pmask  # noqa: E402

SPRITES = ['pod1', 'tank_1x2', 'tank_2x4', 'fshell2_body', 'eng_lumen']
COLOURS = [(255, 0, 0), (0, 70, 255), (24, 24, 28), (255, 255, 0)]
fails = []
checks = 0


def check(ok, msg):
    global checks
    checks += 1
    if not ok:
        fails.append(msg)


def main():
    sab = '--sabotage' in sys.argv
    if sab:   # every pixel counts as hull
        pmask.LUM_NONE, pmask.LUM_FULL, pmask.SAT_FULL, pmask.SAT_NONE = -2.0, -1.0, 1e6, 2e6
    detail_total = hull_total = 0
    for name in SPRITES:
        base = np.asarray(Image.open(ROOT / 'gfx' / 'partsh' / f'{name}.png').convert('RGBA'), np.float32)
        if sab:
            m = pmask.mask(Image.fromarray(base.astype(np.uint8), 'RGBA'), name)
        else:
            m = Image.open(ROOT / 'gfx' / 'pmaskh' / f'{name}.png').convert('RGBA')
            re = pmask.mask(Image.fromarray(base.astype(np.uint8), 'RGBA'), name)
            check(re is not None and np.abs(np.asarray(re, np.int16) - np.asarray(m, np.int16)).max() <= 1,
                  f'{name}: shipped mask differs from pmask.py output')
        check(m is not None, f'{name}: no mask')
        if m is None:
            continue
        m = np.asarray(m, np.float32)
        w = m[..., 3:4] / 255.0
        shade = m[..., 0:1] / 255.0
        r, g, b, a = base[..., 0], base[..., 1], base[..., 2], base[..., 3]
        lum = 0.299 * r + 0.587 * g + 0.114 * b
        sat = base[..., :3].max(axis=2) - base[..., :3].min(axis=2)
        solid = a > 230
        detail = solid & ((lum < 100) | (sat >= 70))
        hull = solid & (lum > 175) & (sat < 12)
        if name.startswith('eng_'):   # engines paint only the mid grey mount plate (pmask.TOP_ONLY): bell stays as built
            detail = solid & ((lum < 60) | (sat >= 70))
            hull = solid & (lum > 60) & (lum < 100) & (sat < 12) & (np.arange(base.shape[0])[:, None] < 30)
        detail_total += int(detail.sum())
        hull_total += int(hull.sum())
        for col in COLOURS:
            c = np.array(col, np.float32)
            painted = base[..., :3] * (1 - w) + c * shade * w
            diff = np.abs(painted - base[..., :3]).max(axis=2)
            bad = int((detail & (diff > 2.0)).sum())
            check(bad == 0, f'{name}: {bad} window/bell/light pixels changed by paint {col}')
            show = int((hull & (diff > 8.0)).sum())
            check(show > 0.5 * max(1, int(hull.sum())) or col == (255, 255, 255), f'{name}: hull barely shows paint {col}')
    check(detail_total > 200, f'only {detail_total} detail pixels examined - check is vacuous')
    check(hull_total > 2000, f'only {hull_total} hull pixels examined - check is vacuous')
    print(f'{checks} checks, {len(fails)} failed (detail px {detail_total}, hull px {hull_total})')
    for f in fails[:12]:
        print('FAIL', f)
    sys.exit(1 if fails else 0)


main()
