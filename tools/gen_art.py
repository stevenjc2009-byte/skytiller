"""Regenerate every Skytiller sprite, atlas list, header, icon, banner and previews.
Usage: py -3 tools/gen_art.py   (deterministic; run from anywhere)."""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))

from PIL import Image  # noqa: E402
from art import pack, brand, ui, previews, common, pmask  # noqa: E402


def main():
    gfx = ROOT / 'gfx'
    # Sharp sheets: the same drawings with twice the pixels (used close up); the normal sheets are
    # those images halved, so both show exactly the same artwork.
    common.OUT = 2
    phi = [(n, f()) for n, f in pack.parts_list()]
    fhi = [(n, f()) for n, f in pack.fx_list() if n in pack.FX_SHARP]
    common.OUT = 1
    half = lambda im: im.resize((im.width // 2, im.height // 2), Image.LANCZOS)
    plist = [(n, half(im)) for n, im in phi]
    fh = {n: half(im) for n, im in fhi}
    flist = [(n, fh[n] if n in fh else f()) for n, f in pack.fx_list()]
    # Paint masks: which pixels are hull is decided on the sharp art; the normal mask is that halved.
    mhi, mlo = [], []
    for (n, im), (_, lo) in zip(phi, plist):
        w = pmask.weights(n, im)
        if w is None:
            continue
        wl = pmask.half_weights(w)
        if wl.shape != (lo.height, lo.width):
            raise ValueError(f'{n}: sharp art is not twice the normal size')
        mhi.append((n, pmask.mask(im, n, w)))
        mlo.append((n, pmask.mask(lo, n, wl)))
    uis = ui.build()
    ulist = [(n, uis[n]) for n in pack.UI_ORDER]
    for group, lst in (('parts', plist), ('fx', flist), ('ui', ulist), ('partsh', phi), ('fxh', fhi),
                       ('pmask', mlo), ('pmaskh', mhi)):
        (gfx / group).mkdir(parents=True, exist_ok=True)
        for n, im in lst:
            im.save(gfx / group / f'{n}.png')
    pack.write_t3s(ROOT, 'parts', 'parts', [n for n, _ in plist])
    pack.write_t3s(ROOT, 'fx', 'fx', [n for n, _ in flist])
    pack.write_t3s(ROOT, 'ui', 'ui', [n for n, _ in ulist])
    split = pack.write_sharp(ROOT, phi, fhi)
    msplit = pack.write_masks(ROOT, mlo, mhi)
    pack.write_headers(ROOT, [n for n, _ in plist], [n for n, _ in flist], [n for n, _ in ulist], split,
                       [n for n, _ in mlo], msplit)
    pack.write_profiles(ROOT, plist)
    (ROOT / 'assets').mkdir(exist_ok=True)
    brand.icon().save(ROOT / 'assets' / 'icon.png')
    brand.banner().save(ROOT / 'assets' / 'banner.png')
    brand.banner_wav(ROOT / 'assets' / 'banner.wav')
    art = ROOT / 'docs' / 'art'
    pg = dict(plist)
    previews.catalogue(pack.PART_GROUPS, pg, art / 'preview_parts.png')
    pack.sheet(flist, art / 'preview_fx.png', 2)
    pack.sheet(ulist, art / 'preview_ui.png', 2)
    previews.small(pack.PART_GROUPS, pg, art / 'preview_small.png')
    previews.rocket(pg, art / 'preview_rocket.png')
    print('ok', len(plist), len(flist), len(ulist))


if __name__ == '__main__':
    main()
