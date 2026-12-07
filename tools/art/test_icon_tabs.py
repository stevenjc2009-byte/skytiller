"""Builder category tab icons (source/game/builder_icons.c) drawn through tools/art/icon_preview.c and checked
by pixels: every tab shows an icon of a sensible size inside its panel (>= 30 ink pixels, bounding box at least
6 x 11 px and inside the 26 x 22 tab with a 2 px margin), no icon touches the tab edge, no two tabs look alike (>= 24 differing pixels
between any two icons) - the FLAME tab is no copy of the MINING drill that the default case would draw - and
the FLAME icon carries both orange (fire) and the tint colour (white when not selected).
Usage: py -3 -X utf8 tools/art/test_icon_tabs.py [--sabotage]   exit 1 on failure.
--sabotage: builds a copy of builder_icons.c without the FLAME case (it falls to the MINING drill): must FAIL."""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent.parent
NAMES = ['COMMAND', 'FUEL', 'ENGINE', 'COUPLING', 'AERO', 'UTILITY', 'POWER', 'MINING', 'FLAME', 'ROVER']
BG = np.array([28, 32, 38])   # an unselected tab's fill (the cut-out colour, 40 44 50, is within 36 of it: not ink)
fails = []


def check(ok, msg):
    if not ok:
        fails.append(msg)


def render(exe, sel):
    with tempfile.TemporaryDirectory() as td:
        out = Path(td) / 'o.ppm'
        subprocess.run([str(exe), str(out), str(sel), '0'], check=True)
        d = out.read_bytes().split(b'\n', 3)
        w, h = (int(v) for v in d[1].split())
        return np.frombuffer(d[3], np.uint8).reshape(h, w, 3).astype(int)


def main():
    sab = '--sabotage' in sys.argv
    src = ROOT / 'source' / 'game' / 'builder_icons.c'
    with tempfile.TemporaryDirectory(prefix='icon_tabs_') as td:
        icons = src
        if sab:   # drop the FLAME case: CAT_FLAME now reaches `default` (the drill)
            text = src.read_text(encoding='utf8')
            text = re.sub(r'    case CAT_FLAME:.*?(?=    case CAT_ROVER:)', '', text, flags=re.S)
            icons = Path(td) / 'builder_icons_sab.c'
            icons.write_text(text.replace('"builder.h"', f'"{(ROOT / "source/game/builder.h").as_posix()}"')
                             .replace('"../gfx/draw.h"', f'"{(ROOT / "source/gfx/draw.h").as_posix()}"'), encoding='utf8')
        exe = Path(td) / 'icon_preview.exe'
        subprocess.run(['gcc', '-std=c99', '-I', str(ROOT / 'tools/art/icon_stub'), '-I', str(ROOT / 'source'), '-o', str(exe),
                        str(ROOT / 'tools/art/icon_preview.c'), str(icons), '-lm'], check=True)
        bar = render(exe, 99)      # nothing selected: every tab as an unselected one (white icon, orange fire)
        sel = render(exe, 8)       # FLAME selected (accent on brown)
    ink = []
    for c, n in enumerate(NAMES):
        x0, y0 = (c % 5) * 26, (c // 5) * 22
        inner = bar[y0 + 3:y0 + 19, x0 + 3:x0 + 23]
        m = np.abs(inner - BG).sum(axis=2) > 60
        ink.append(m)
        ys, xs = np.where(m)
        check(m.sum() >= 30, f'{n}: only {int(m.sum())} ink pixels')
        if not m.sum():
            continue
        check(xs.max() - xs.min() >= 5 and ys.max() - ys.min() >= 10, f"{n}: icon box {xs.max() - xs.min() + 1}x{ys.max() - ys.min() + 1} is under 6 x 11 px")
        ring = np.abs(bar[y0 + 2:y0 + 20, x0 + 2:x0 + 24] - BG).sum(axis=2) > 60   # inside the panel's 1 px edge
        check(not (ring[0].any() or ring[-1].any() or ring[:, 0].any() or ring[:, -1].any()), f'{n}: icon touches the tab edge')
    for i in range(len(NAMES)):
        for j in range(i):
            d = int((ink[i] != ink[j]).sum())
            check(d >= 24, f'{NAMES[i]} and {NAMES[j]} icons differ by only {d} pixels')
    x0, y0 = 8 % 5 * 26, 8 // 5 * 22
    fl = bar[y0 + 3:y0 + 19, x0 + 3:x0 + 23]
    orange = ((fl[..., 0] > 230) & (fl[..., 1] > 110) & (fl[..., 1] < 190) & (fl[..., 2] < 110)).sum()
    light = ((fl[..., 0] > 200) & (fl[..., 1] > 200) & (fl[..., 2] > 200)).sum()
    check(orange >= 6, f'FLAME: only {int(orange)} orange pixels')
    check(light >= 30, f'FLAME: only {int(light)} tint-colour pixels when unselected')
    s = sel[y0 + 3:y0 + 19, x0 + 3:x0 + 23]
    check(((s[..., 0] > 230) & (s[..., 1] > 140) & (s[..., 2] < 110)).sum() >= 30, 'FLAME selected: not drawn in the accent colour')
    for m in fails:
        print('FAIL', m)
    print(f'{len(NAMES)} tabs checked, {len(fails)} failed')
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
