"""planet_sheet.py - put Earth screenshots side by side for docs/screens/planets/.

Run from the repo root:  py -3 -I tools/art/planet_sheet.py OUT.png LABEL=IMG [LABEL=IMG ...]
Each IMG is a screenshot; they are laid out in a row with a label strip above each.
"""
import site
import sys

site.addsitedir(site.getusersitepackages())
from PIL import Image, ImageDraw  # noqa: E402


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    out = argv[1]
    pairs = [a.split("=", 1) for a in argv[2:]]
    imgs = [(lab, Image.open(p).convert("RGB")) for lab, p in pairs]
    gap, strip = 8, 16
    w = sum(im.width for _, im in imgs) + gap * (len(imgs) + 1)
    h = max(im.height for _, im in imgs) + strip + gap * 2
    sheet = Image.new("RGB", (w, h), (24, 24, 28))
    d = ImageDraw.Draw(sheet)
    x = gap
    for lab, im in imgs:
        d.text((x + 2, gap), lab, fill=(230, 230, 230))
        sheet.paste(im, (x, gap + strip))
        x += im.width + gap
    sheet.save(out)
    print("wrote", out, sheet.size)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
