"""32x32 white-on-transparent UI icons, knob, panel."""
import math
import numpy as np
from PIL import Image, ImageDraw
from .common import S
from .fx import to_img, grid, sstep


class Ic:
    def __init__(self, n=32):
        self.n = n
        self.im = Image.new('L', (n * S, n * S), 0)
        self.d = ImageDraw.Draw(self.im)

    def _s(self, pts):
        return [(x * S, y * S) for x, y in pts]

    def poly(self, pts, v=255):
        self.d.polygon(self._s(pts), fill=v)

    def line(self, pts, w=3, v=255):
        pp = self._s(pts)
        self.d.line(pp, fill=v, width=int(w * S), joint='curve')
        r = w * S / 2
        for p in (pp[0], pp[-1]):
            self.d.ellipse([p[0] - r, p[1] - r, p[0] + r, p[1] + r], fill=v)

    def circle(self, x, y, r, v=255):
        self.d.ellipse([(x - r) * S, (y - r) * S, (x + r) * S, (y + r) * S], fill=v)

    def ring(self, x, y, r, w=2.5, v=255):
        self.circle(x, y, r, v)
        self.circle(x, y, r - w, 0 if v else 255)

    def rect(self, x0, y0, x1, y1, r=0, v=255):
        self.d.rounded_rectangle([x0 * S, y0 * S, x1 * S - 1, y1 * S - 1], radius=r * S, fill=v)

    def arc(self, box, a0, a1, w=3):
        self.d.arc([c * S for c in box], a0, a1, fill=255, width=int(w * S))

    def done(self):
        from PIL import ImageFilter, ImageChops
        core = self.im.filter(ImageFilter.MinFilter(4 * S + 1))
        line = ImageChops.subtract(self.im, core)
        im = line.resize((self.n, self.n), Image.LANCZOS)
        a = np.asarray(im).astype(np.float32) / 255
        return to_img(np.full((self.n, self.n, 3), 255.0), a)


def i_stage(c):
    c.rect(8, 5, 27, 11, 1.5); c.rect(8, 13, 27, 19, 1.5); c.rect(8, 21, 27, 27, 1.5)
    c.poly([(3, 6), (7, 8), (3, 10)])


def i_map(c):
    c.d.ellipse([3 * S, 9 * S, 29 * S, 23 * S], outline=255, width=2 * S)
    c.circle(16, 16, 6)
    c.circle(27, 13, 2.2)


def i_eva(c):
    c.circle(16, 8, 5.5); c.circle(17.5, 8, 3, 0)
    c.rect(10, 14, 22, 25, 3); c.rect(5, 15, 10, 23, 2)
    c.line([(13, 24), (13, 29)], 3.5); c.line([(19, 24), (19, 29)], 3.5)


def i_board(c):
    c.rect(17, 4, 28, 28, 1.5); c.rect(19.5, 6.5, 25.5, 25.5, 1, 0)
    c.line([(3, 16), (16, 16)], 3.2); c.poly([(13, 9), (22, 16), (13, 23)])


def i_flag(c):
    c.line([(8, 4), (8, 29)], 2.6)
    c.poly([(9, 5), (26, 8), (26, 17), (9, 14)])
    c.line([(12, 9), (23, 11)], 1.5, 0)


def i_warp_up(c):
    c.poly([(5, 7), (15, 16), (5, 25)]); c.poly([(16, 7), (26, 16), (16, 25)])


def i_warp_down(c):
    c.poly([(27, 7), (17, 16), (27, 25)]); c.poly([(16, 7), (6, 16), (16, 25)])


def i_sas(c):
    c.ring(16, 16, 12, 2.6)
    c.line([(16, 8), (16, 24)], 2); c.line([(8, 16), (24, 16)], 2)
    c.circle(16, 16, 3.2); c.circle(16, 16, 1.4, 0)
    c.line([(16, 1), (16, 5)], 2.4); c.line([(16, 27), (16, 31)], 2.4)


def i_chute(c):
    c.d.pieslice([3 * S, 3 * S, 29 * S, 29 * S], 180, 360, fill=255)
    for x in (10, 16, 22):
        c.line([(x, 5), (x, 15)], 1.4, 0)
    for x in (5.5, 12, 20, 26.5):
        c.line([(x, 16), (16, 26)], 1.4)
    c.rect(13.5, 25, 18.5, 30, 1)


def i_legs(c):
    c.line([(16, 3), (16, 16)], 3.4)
    c.line([(16, 16), (7, 26)], 2.8); c.line([(16, 16), (25, 26)], 2.8)
    c.rect(3, 26, 11, 29.5, 1); c.rect(21, 26, 29, 29.5, 1)


def i_launch(c):
    c.poly([(12, 9), (16, 2), (20, 9)]); c.rect(12, 8, 20, 22)
    c.poly([(12, 16), (7, 24), (12, 22)]); c.poly([(20, 16), (25, 24), (20, 22)])
    c.circle(16, 13, 2.2, 0)
    c.poly([(13, 23.5), (19, 23.5), (16, 30.5)])


def i_trash(c):
    c.line([(6, 8), (26, 8)], 2.6); c.rect(12.5, 3.5, 19.5, 8, 1)
    c.poly([(8.5, 11), (23.5, 11), (21.5, 29), (10.5, 29)])
    for x in (13, 16, 19):
        c.line([(x, 14), (x, 25)], 1.5, 0)


def i_symmetry(c):
    c.poly([(4, 7), (13, 16), (4, 25)]); c.poly([(28, 7), (19, 16), (28, 25)])
    for y0 in (3, 10, 17, 24):
        c.line([(16, y0), (16, y0 + 4)], 2)


def i_save(c):
    c.rect(4, 4, 28, 28, 3)
    c.rect(9, 4, 22, 12, 0, 0); c.rect(17.5, 5.5, 20, 10.5, 0)
    c.rect(8, 17, 24, 29, 0, 0); c.rect(10, 19, 22, 28, 0)


def i_load(c):
    c.poly([(3, 8), (12, 8), (15, 12), (29, 12), (29, 27), (3, 27)])
    c.line([(16, 24), (16, 15)], 2.6, 0); c.poly([(11, 17.5), (16, 12.5), (21, 17.5)], 0)


def i_back(c):
    c.arc((8, 8, 28, 28), 270, 90, 3.2)
    c.line([(18, 9.5), (9, 9.5)], 3.2); c.line([(18, 26.5), (9, 26.5)], 3.2)
    c.poly([(11, 2), (3, 9.5), (11, 17)])


def i_settings(c):
    for k in range(8):
        a = k * math.pi / 4
        ca, sa = math.cos(a), math.sin(a)
        pts = []
        for r, o in ((7, -2.6), (7, 2.6), (14, 2.0), (14, -2.0)):
            pts.append((16 + ca * r - sa * o, 16 + sa * r + ca * o))
        c.poly(pts)
    c.circle(16, 16, 10); c.circle(16, 16, 4.3, 0)


def i_check(c):
    c.line([(5, 17), (12, 24), (27, 8)], 4.4)


def i_cross(c):
    c.line([(7, 7), (25, 25)], 4.2); c.line([(25, 7), (7, 25)], 4.2)


def i_arrow_up(c):
    c.line([(16, 28), (16, 12)], 4.2); c.poly([(5, 14), (16, 3), (27, 14)])


def i_play(c):
    c.poly([(9, 4), (28, 16), (9, 28)])


def i_pause(c):
    c.rect(7, 5, 14, 27, 1.2); c.rect(18, 5, 25, 27, 1.2)


def i_zoom_in(c):
    c.ring(13, 13, 9.5, 3); c.line([(20, 20), (28, 28)], 4.2)
    c.line([(13, 8.5), (13, 17.5)], 2.4); c.line([(8.5, 13), (17.5, 13)], 2.4)


def i_zoom_out(c):
    c.ring(13, 13, 9.5, 3); c.line([(20, 20), (28, 28)], 4.2)
    c.line([(8.5, 13), (17.5, 13)], 2.4)


def i_cat_command(c):
    c.poly([(12, 4), (20, 4), (25, 25), (7, 25)]); c.rect(7, 25, 25, 29, 1)
    c.circle(16, 13, 3.2, 0)


def i_cat_fuel(c):
    c.rect(8, 4, 24, 29, 4)
    c.line([(8, 11), (24, 11)], 1.8, 0); c.line([(8, 22), (24, 22)], 1.8, 0)


def i_cat_engine(c):
    c.rect(12, 3, 20, 11, 1.5)
    pts = [(13, 10)] + [(16 + (3 + 10 * (i / 8) ** 0.55) * s, 10 + 18 * i / 8) for s in (1,) for i in range(9)]
    left = [(16 - (3 + 10 * (i / 8) ** 0.55), 10 + 18 * i / 8) for i in range(9)]
    c.poly([(16 - x + 16, y) for x, y in left] + left[::-1])
    c.line([(8, 23), (24, 23)], 1.6, 0)


def i_cat_coupling(c):
    c.rect(6, 3, 26, 11, 2); c.rect(6, 21, 26, 29, 2)
    c.poly([(11, 15), (16, 12), (21, 15)]); c.poly([(11, 17), (16, 20), (21, 17)])


def i_cat_aero(c):
    from .common import ogive_hw
    left = [(16 - ogive_hw(11, 24, 24 - i), 27 - i) for i in range(25)]
    right = [(16 + (16 - x), y) for x, y in left]
    c.poly(left + right[::-1]); c.rect(5, 26, 27, 29, 1)
    c.line([(11, 17), (21, 17)], 1.6, 0)


def i_cat_utility(c):
    c.line([(17, 15), (6, 26)], 5.4)
    c.circle(21.5, 10.5, 7.2); c.circle(21.5, 10.5, 3.4, 0)
    c.poly([(21.5, 10.5), (31, 4), (31, 12)], 0)


ICONS = [
    ('stage', i_stage), ('map', i_map), ('eva', i_eva), ('board', i_board), ('flag', i_flag),
    ('warp_up', i_warp_up), ('warp_down', i_warp_down), ('sas', i_sas), ('chute', i_chute),
    ('legs', i_legs), ('launch', i_launch), ('trash', i_trash), ('symmetry', i_symmetry),
    ('save', i_save), ('load', i_load), ('back', i_back), ('settings', i_settings),
    ('check', i_check), ('cross', i_cross), ('arrow_up', i_arrow_up), ('arrow_down', None),
    ('arrow_left', None), ('arrow_right', None), ('play', i_play), ('pause', i_pause),
    ('zoom_in', i_zoom_in), ('zoom_out', i_zoom_out), ('cat_command', i_cat_command),
    ('cat_fuel', i_cat_fuel), ('cat_engine', i_cat_engine), ('cat_coupling', i_cat_coupling),
    ('cat_aero', i_cat_aero), ('cat_utility', i_cat_utility),
]


def knob():
    n = 24
    x, y = grid(n, n)
    dx, dy = (x - 12) / 11.5, (y - 12) / 11.5
    r = np.hypot(dx, dy)
    a = 1 - sstep(0.93, 1.0, r)
    lit = np.clip(0.5 - 0.35 * dx - 0.35 * dy, 0, 1)
    g = 150 + 105 * lit * (1 - 0.3 * sstep(0.2, 0.9, r))
    g = np.where(r > 0.88, 120, g)
    g = np.where((np.abs(dx) < 0.09) & (dy < -0.2) & (dy > -0.85), 70, g)
    return to_img(np.stack([g, g, g], -1), a)


def panel():
    n = 16
    big = Image.new('RGBA', (n * S, n * S), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    d.rounded_rectangle([0, 0, n * S - 1, n * S - 1], radius=5 * S, fill=(0x1C, 0x20, 0x26, 204))
    d.arc([0, 0, 10 * S, 10 * S], 180, 270, fill=(110, 118, 130, 230), width=S)
    d.arc([(n - 10) * S, 0, n * S - 1, 10 * S], 270, 360, fill=(110, 118, 130, 230), width=S)
    d.line([(5 * S, 0), ((n - 5) * S, 0)], fill=(110, 118, 130, 230), width=S)
    return big.resize((n, n), Image.LANCZOS)


def build():
    out = {}
    for name, fn in ICONS:
        if fn is None:
            continue
        c = Ic()
        fn(c)
        out[name] = c.done()
    up = out['arrow_up']
    out['arrow_down'] = up.rotate(180)
    out['arrow_left'] = up.rotate(90)
    out['arrow_right'] = up.rotate(-90)
    out['knob'] = knob()
    out['panel'] = panel()
    return out
