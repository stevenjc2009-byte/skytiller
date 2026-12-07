"""Host picture of the paint (stage 3): every pattern on a tank, a fairing shell, a pod and an engine, in a
few colours, composed the way the game draws it - the part's sharp sprite, then its sharp paint mask in
pieces over it (pattern rectangles from source/sim/paint.h via paint_pat_dump.c).
Usage: py -3 -X utf8 tools/art/paint_preview.py [out.png]   (default build/paint_patterns.png)"""
import subprocess
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parent.parent.parent
BG = np.array([22, 26, 38], np.float32)


def dump():
    exe = ROOT / 'build' / 'paint_pat_dump-paint.exe'
    exe.parent.mkdir(exist_ok=True)
    subprocess.run(['gcc', '-std=c99', '-I', str(ROOT / 'source'), '-o', str(exe), str(ROOT / 'tools/art/paint_pat_dump.c')], check=True)
    out = subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout.split('\n')
    colours, patterns = {}, {}
    cur = None
    for ln in out:
        t = ln.split()
        if not t:
            continue
        if t[0] == 'colour':
            colours[int(t[1])] = (t[2], tuple(int(v) for v in t[3:6]))
        elif t[0] == 'pattern':
            cur = patterns.setdefault(int(t[1]), (t[2], []))[1]
        elif t[0] == 'rect':
            cur.append((float(t[1]), float(t[2]), float(t[3]), float(t[4]), int(t[5])))
    return colours, patterns


def load(name):
    base = np.asarray(Image.open(ROOT / 'gfx' / 'partsh' / f'{name}.png').convert('RGBA'), np.float32)
    mk = ROOT / 'gfx' / 'pmaskh' / f'{name}.png'
    mask = np.asarray(Image.open(mk).convert('RGBA'), np.float32) if mk.exists() else None
    return base, mask


def paint(name, flip, colour_rgb, dark_rgb, rects):
    """RGB float image (sprite on the background, then the mask pieces) and its alpha."""
    base, mask = load(name)
    if flip:
        base = base[:, ::-1]
        mask = mask[:, ::-1] if mask is not None else None
    h, w = base.shape[:2]
    a = base[..., 3:4] / 255.0
    img = base[..., :3] * a + BG * (1 - a)
    if mask is None or colour_rgb is None:
        return img
    shade = mask[..., 0:1] / 255.0
    wa = mask[..., 3:4] / 255.0
    for (u0, v0, u1, v1, slot) in rects:
        if flip:   # pieces are in texture space; the art is mirrored on screen
            u0, u1 = 1 - u1, 1 - u0
        x0, x1, y0, y1 = int(round(u0 * w)), int(round(u1 * w)), int(round(v0 * h)), int(round(v1 * h))
        col = np.array({0: (255, 255, 255), 1: colour_rgb, 2: dark_rgb}[slot], np.float32) / 255.0
        sl = (slice(y0, y1), slice(x0, x1))
        img[sl] = (col * shade[sl] * 255.0) * wa[sl] + img[sl] * (1 - wa[sl])
    return img


PARTS = [('pod1', 0), ('tank_1x2', 0), ('tank_2x4', 0), ('fshell2_body', 0), ('eng_lumen', 0), ('fin', 0)]
CASES = [(1, 0), (5, 1), (3, 2), (4, 3), (1, 4), (6, 5)]   # (colour, pattern) per column of the sheet


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'build' / 'paint_patterns.png'
    colours, patterns = dump()
    dark = colours[7][1]
    pad, cell = 10, 280
    sheet = Image.new('RGB', (pad + (cell + pad) * len(CASES), pad + (cell + pad) * 2 + 30), tuple(int(v) for v in BG))
    d = ImageDraw.Draw(sheet)
    # row 1: tank 2x4 (tall), shell, pod and engine in the first pattern columns; row 2: the tank_1x2 and shells
    rows = [['tank_2x4', 'tank_1x2'], ['fshell2_body', 'pod1', 'eng_lumen']]
    for ci, (col, pat) in enumerate(CASES):
        pname, rects = patterns[pat]
        rgb = colours[col][1]
        for ri, names in enumerate(rows):
            x = pad + ci * (cell + pad)
            y = pad + ri * (cell + pad) + 30
            xx = x
            for n in names:
                im = paint(n, 0, rgb, dark, rects)
                scale = min((cell / len(names) - 6) / im.shape[1], (cell - 6) / im.shape[0], 1.0)
                pil = Image.fromarray(np.clip(im, 0, 255).astype(np.uint8), 'RGB')
                pil = pil.resize((max(1, int(im.shape[1] * scale)), max(1, int(im.shape[0] * scale))), Image.LANCZOS)
                sheet.paste(pil, (xx + 3, y + cell - pil.height - 3))
                xx += int(cell / len(names))
        d.text((pad + ci * (cell + pad), 8), f'{pname} / {colours[col][0]}', fill=(230, 232, 236))
    # a flipped (mirrored) fairing shell with every pattern and the pure colours as swatches
    sheet.save(out)
    # a second picture: every colour on a tank (solid), the pure palette
    pal = Image.new('RGB', (pad + 110 * 8, 300), tuple(int(v) for v in BG))
    for k in range(0, 8):
        rgb = colours[k][1] if k else None
        im = paint('tank_1x2', 0, rgb, dark, patterns[0][1])
        pil = Image.fromarray(np.clip(im, 0, 255).astype(np.uint8), 'RGB')
        pal.paste(pil.resize((int(pil.width * 0.9), int(pil.height * 0.9)), Image.LANCZOS), (pad + 110 * k, 40))
        ImageDraw.Draw(pal).text((pad + 110 * k, 10), colours[k][0], fill=(230, 232, 236))
    pal.save(out.with_name(out.stem + '_colours.png'))
    print('wrote', out)


if __name__ == '__main__':
    main()
