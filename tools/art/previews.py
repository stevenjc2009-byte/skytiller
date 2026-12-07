"""Part previews (docs/art): build-screen style catalogue sheet, assembled rocket, true in-game scale."""
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageOps
from .detail import PPM

BG = (22, 26, 34)
PANEL = (34, 40, 52)
HEAD = (242, 117, 43)


def font(sz):
    for name in ('arialbd.ttf', 'arial.ttf', 'DejaVuSans.ttf'):
        try:
            return ImageFont.truetype(name, sz)
        except OSError:
            pass
    return ImageFont.load_default()


def nearest(im, k):
    return im.resize((im.width * k, im.height * k), Image.NEAREST)


def gpu_sample(im, s):
    """What the 3DS GPU shows for a sprite drawn at s x its native size: bilinear, no mipmaps."""
    a = np.asarray(im, np.float32) / 255.0
    pm = a.copy()
    pm[..., :3] *= pm[..., 3:4]
    H, W = a.shape[:2]
    w2, h2 = max(1, round(W * s)), max(1, round(H * s))
    xs = np.clip((np.arange(w2) + 0.5) * W / w2 - 0.5, 0, W - 1)
    ys = np.clip((np.arange(h2) + 0.5) * H / h2 - 0.5, 0, H - 1)
    x0 = np.floor(xs).astype(int)
    y0 = np.floor(ys).astype(int)
    x1, y1 = np.minimum(x0 + 1, W - 1), np.minimum(y0 + 1, H - 1)
    fx, fy = (xs - x0)[None, :, None], (ys - y0)[:, None, None]
    top = pm[y0][:, x0] * (1 - fx) + pm[y0][:, x1] * fx
    bot = pm[y1][:, x0] * (1 - fx) + pm[y1][:, x1] * fx
    o = top * (1 - fy) + bot * fy
    al = o[..., 3:4]
    o[..., :3] = np.where(al > 1e-4, o[..., :3] / np.maximum(al, 1e-4), 0)
    return Image.fromarray(np.clip(o * 255 + 0.5, 0, 255).astype(np.uint8), 'RGBA')


def catalogue(groups, g, path, k=2):
    """Every part laid out by category like a build-screen part picker, at k x native size, with names."""
    f_head, f_name = font(20), font(13)
    W = 1500
    rows = []
    y = 12
    for title, items in groups:
        y += 30
        x = 16
        row_items = []
        rowh = 0
        for n, _ in items:
            im = nearest(g[n], k)
            cw = max(im.width, 70, int(f_name.getlength(n)) + 6) + 20   # wide enough for the name under it
            if x + cw > W - 16:
                rows.append((row_items, rowh))
                row_items, x, rowh = [], 16, 0
            row_items.append((n, im, x, cw))
            x += cw
            rowh = max(rowh, im.height)
        rows.append((row_items, rowh))
        rows.append(('head', title))
    # layout pass (titles above their rows)
    layout, y = [], 12
    pending = []
    for r in rows:
        if r[0] == 'head':
            layout.append(('head', r[1], y))
            y += 30
            for items, rh in pending:
                layout.append(('row', items, y, rh))
                y += rh + 34
            pending = []
            y += 6
        else:
            pending.append(r)
    sh = Image.new('RGBA', (W, y + 8), BG + (255,))
    d = ImageDraw.Draw(sh)
    for e in layout:
        if e[0] == 'head':
            d.text((16, e[2]), e[1].upper(), fill=HEAD + (255,), font=f_head)
            d.line([(16, e[2] + 26), (W - 16, e[2] + 26)], fill=(70, 78, 96, 255), width=1)
            continue
        _, items, y0, rh = e
        for n, im, x, cw in items:
            d.rounded_rectangle([x, y0 - 4, x + cw - 8, y0 + rh + 26], 6, fill=PANEL + (255,))
            sh.alpha_composite(im, (x + (cw - 8 - im.width) // 2, y0 + rh - im.height))
            d.text((x + 4, y0 + rh + 6), n, fill=(220, 226, 236, 255), font=f_name)
    path.parent.mkdir(parents=True, exist_ok=True)
    sh.convert('RGB').save(path)


def assemble(g, ppm, xf):
    """Two rockets in metre layout drawn at ppm px/m. xf(im, s) scales a native sprite by s.
    Left: crewed 2-stage rocket with two side boosters (Cone 1m + Tank 1x4 + Kestrel on side separators).
    Right: the same booster stage carrying a payload fairing."""
    s = ppm / PPM
    Wm, Hm = 13.0, 21.6
    out = Image.new('RGBA', (round(Wm * ppm), round(Hm * ppm)), (0, 0, 0, 0))

    def put(n, cx, top, flip=False, size=None):
        im = g[n] if size is None else g[n].resize((max(1, round(size[0] * PPM)), max(1, round(size[1] * PPM))),
                                                   Image.LANCZOS)
        im = xf(im, s)
        if flip:
            im = ImageOps.mirror(im)
        out.alpha_composite(im, (round(cx * ppm - im.width / 2), round(top * ppm)))
        return im.height / ppm

    def stack(names, cx, top):
        y = top
        for n in names:
            y += put(n, cx, y)
        return y

    def booster_core(cx, top):
        y = top
        tank_top = y
        y = stack(['tank_2x8', 'eng_heron'], cx, y)
        for side in (-1, 1):
            bx = cx + side * (1.0 + 0.3 + 0.6)
            btop = y - 7.2
            put('sidesep', cx + side * 1.15, tank_top + 4.0, flip=side < 0)
            put('sidesep', cx + side * 1.15, tank_top + 7.1, flip=side < 0)
            stack(['nose_1', 'tank_1x4', 'eng_kestrel'], bx, btop)
        return y

    cx = 3.4
    y = stack(['chute_big', 'pod_duet', 'heatshield_2', 'decoupler_2', 'tank_2x2', 'eng_lumen', 'decoupler_2'], cx, 0.6)
    booster_core(cx, y)
    cx = 9.6
    shell_h, top = 4.6, 0.6
    for left in (True, False):  # closed fairing = 2 halves, cap 2 m + body below (as the renderer does)
        hx = cx - 0.5 if left else cx + 0.5
        put('fshell2_cap', hx, top, flip=not left, size=(1.0, 2.0))
        put('fshell2_body', hx, top + 2.0, flip=not left, size=(1.0, shell_h - 1.95))
    y = stack(['fairing_2', 'tank_2x4', 'eng_heron', 'decoupler_2'], cx, top + shell_h)
    booster_core(cx, y)
    return out


def sky(w, h):
    t = np.linspace(0, 1, h)[:, None, None]
    top, bot = np.array([18, 36, 92], np.float32), np.array([120, 170, 226], np.float32)
    a = np.broadcast_to(top * (1 - t) + bot * t, (h, w, 3))
    return Image.fromarray(a.astype(np.uint8), 'RGB').convert('RGBA')


def rocket(g, path):
    r = assemble(g, 64, lambda im, s: nearest(im, round(s)))
    bg = sky(r.width + 40, r.height + 40)
    bg.alpha_composite(r, (20, 20))
    ImageDraw.Draw(bg).text((24, r.height + 14), 'parts at 32 px/m, shown x2 (pixels kept)', fill=(255, 255, 255, 255),
                            font=font(14))
    path.parent.mkdir(parents=True, exist_ok=True)
    bg.convert('RGB').save(path)


def small(groups, g, path, k=3):
    """True in-game look: GPU bilinear (no mipmaps) at 16 px/m (flight default) and 8 px/m (zoomed out),
    magnified k x nearest. Top: every part at 16 px/m. Bottom: the rockets at 16 and 8 px/m."""
    f_name = font(12)
    W = 1500
    sh = Image.new('RGBA', (W, 3200), BG + (255,))
    d = ImageDraw.Draw(sh)
    x, y, rowh = 12, 12, 0
    for title, items in groups:
        for n, _ in items:
            im = nearest(gpu_sample(g[n], 16 / PPM), k)
            cw = max(im.width, 60) + 12
            if x + cw > W - 12:
                x, y, rowh = 12, y + rowh + 24, 0
            sh.alpha_composite(im, (x, y))
            d.text((x, y + im.height + 4), n, fill=(200, 206, 216, 255), font=f_name)
            x += cw
            rowh = max(rowh, im.height)
    y += rowh + 40
    d.text((12, y), 'in game at 16 px/m and 8 px/m (GPU bilinear, no mipmaps), shown x3', fill=HEAD + (255,),
           font=font(16))
    y += 26
    x, y_end = 12, y
    for ppm in (16, 8):
        r = nearest(assemble(g, ppm, gpu_sample), k)
        bg = sky(r.width, r.height)
        bg.alpha_composite(r)
        sh.alpha_composite(bg, (x, y))
        x += r.width + 20
        y_end = max(y_end, y + r.height)
    sh = sh.crop((0, 0, W, y_end + 12))
    path.parent.mkdir(parents=True, exist_ok=True)
    sh.convert('RGB').save(path)
