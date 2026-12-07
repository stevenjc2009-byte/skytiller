"""The Light Bar (part 130) gets a paint mask although its hull is DARK metal (tools/art/pmask.py DARK_HULL).
Checks the SHIPPED masks (gfx/pmask, gfx/pmaskh) against the sprites (gfx/parts, gfx/partsh): both exist and have
the sprite's size; the housing and mount pixels are painted (alpha ~ 1 on a clearly grey, unsaturated pixel);
the four lamp lenses (warm, saturated, bright) have alpha 0, so painting keeps them; every pixel outside the
sprite has alpha 0. Also re-derives both masks with pmask.py and compares them with the files.
Usage: py -3 -X utf8 tools/art/test_pmask_dark.py [--sabotage]   exit 1 on failure.
--sabotage: empties pmask.DARK_HULL (the light-metal rule alone finds no hull: must FAIL)."""
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT / 'tools' / 'art'))
import pmask  # noqa: E402

NAME = 'rover_lightbar'
fails, checks = [], 0


def check(ok, msg):
    global checks
    checks += 1
    if not ok:
        fails.append(msg)


def load(group, name):
    p = ROOT / 'gfx' / group / f'{name}.png'
    return np.asarray(Image.open(p).convert('RGBA'), np.float32) if p.exists() else None


def main():
    if '--sabotage' in sys.argv:
        pmask.DARK_HULL.clear()
    for sprites, masks, lens_max, house_min in (('parts', 'pmask', 80, 190), ('partsh', 'pmaskh', 0, 250)):   # normal sheet: edge pixels blend
        sp, mk = load(sprites, NAME), load(masks, NAME)
        check(mk is not None, f'gfx/{masks}/{NAME}.png missing')
        if mk is None:
            continue
        check(sp.shape == mk.shape, f'{masks}: mask {mk.shape} vs sprite {sp.shape}')
        r, g, b, a = sp[..., 0], sp[..., 1], sp[..., 2], sp[..., 3]
        sat = np.maximum(np.maximum(r, g), b) - np.minimum(np.minimum(r, g), b)
        lum = 0.299 * r + 0.587 * g + 0.114 * b
        lens = (a > 250) & (lum > 150) & (sat > 60)       # warm bright lamp glass
        housing = (a > 250) & (sat < 20) & (lum > 50) & (lum < 125)
        check(lens.sum() > 20, f'{masks}: found only {int(lens.sum())} lens pixels')
        check(housing.sum() > 80, f'{masks}: found only {int(housing.sum())} housing pixels')
        check(mk[..., 3][lens].max() <= lens_max, f'{masks}: a lens pixel is paintable (alpha {mk[..., 3][lens].max()})')
        check(np.percentile(mk[..., 3][housing], 5) >= house_min,
              f'{masks}: housing not painted (5th percentile alpha {np.percentile(mk[..., 3][housing], 5)})')
        check(mk[..., 3][a == 0].max() == 0, f'{masks}: paint outside the sprite')
        check((mk[..., 3] > 128).sum() > 0.3 * (a > 128).sum(), f'{masks}: under a third of the sprite is paintable')
    # the shipped files are what pmask.py makes (so a regenerated sheet cannot drift from the rule)
    hi = Image.open(ROOT / 'gfx' / 'partsh' / f'{NAME}.png')
    w = pmask.weights(NAME, hi)
    check(w is not None, 'pmask.weights gives no mask for the light bar')
    if w is not None:
        want = np.asarray(pmask.mask(hi, NAME, w))
        got = load('pmaskh', NAME)
        check(got is not None and (want == got.astype(np.uint8)).all(), 'gfx/pmaskh differs from pmask.py output')
    for m in fails:
        print('FAIL', m)
    print(f'{checks} checks, {len(fails)} failed')
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
