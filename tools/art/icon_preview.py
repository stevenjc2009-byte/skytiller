"""Picture of the builder's tab bar (source/game/builder_icons.c) through tools/art/icon_preview.c.
Usage: py -3 -X utf8 tools/art/icon_preview.py [out.png [scale]]
Writes two bars stacked (FLAME tab selected / ROVER selected, LEGACY tab shown) and the 10-tab bar, each
scaled up with nearest-neighbour so single pixels stay visible."""
import subprocess
import sys
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent.parent
CAT = {'COMMAND': 0, 'FUEL': 1, 'ENGINE': 2, 'COUPLING': 3, 'AERO': 4, 'UTILITY': 5, 'POWER': 6, 'MINING': 7,
       'FLAME': 8, 'ROVER': 9, 'LEGACY': 10}


def ppm(path):
    d = path.read_bytes()
    parts = d.split(b'\n', 3)
    w, h = (int(v) for v in parts[1].split())
    return Image.frombytes('RGB', (w, h), parts[3])


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'build' / 'tab_icons.png'
    scale = int(sys.argv[2]) if len(sys.argv) > 2 else 6
    exe = ROOT / 'build' / 'icon_preview.exe'
    exe.parent.mkdir(exist_ok=True)
    subprocess.run(['gcc', '-std=c99', '-I', str(ROOT / 'tools/art/icon_stub'), '-I', str(ROOT / 'source'), '-o', str(exe), str(ROOT / 'tools/art/icon_preview.c'),
                    str(ROOT / 'source/game/builder_icons.c'), '-lm'], check=True)
    shots = []
    for sel, legacy in ((CAT['FLAME'], 0), (CAT['ROVER'], 0), (CAT['FLAME'], 1)):
        tmp = ROOT / 'build' / 'icon_preview.ppm'
        subprocess.run([str(exe), str(tmp), str(sel), str(legacy)], check=True)
        shots.append(ppm(tmp))
    sheet = Image.new('RGB', (shots[0].width * scale, (shots[0].height * len(shots)) * scale + 8 * len(shots)), (0, 0, 0))
    for i, s in enumerate(shots):
        sheet.paste(s.resize((s.width * scale, s.height * scale), Image.NEAREST), (0, i * (s.height * scale + 8)))
    sheet.save(out)
    print('wrote', out)


if __name__ == '__main__':
    main()
