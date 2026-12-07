"""Paint masks (2026-12-06: "paint it properly, not donked in paint"). For each part sprite, an
image of its HULL only: rgb = the hull's own shade (grey), alpha = the sprite's alpha x how much the
pixel is hull. Hull = light, unsaturated metal; windows (dark / blue glass), engine bells (dark),
heat shields (brown), lights, flags and solar cells (coloured) are left out, so a painted part keeps
them as drawn. The game draws the mask over the part tinted by the paint colour: hull = colour x shade."""
import numpy as np
from PIL import Image

SAT_FULL, SAT_NONE = 22.0, 46.0    # max - min of r, g, b: hull up to SAT_FULL, none from SAT_NONE
LUM_NONE, LUM_FULL = 118.0, 150.0  # luminance: none up to LUM_NONE, full hull from LUM_FULL
SHADE_GAIN = 255.0 / 236.0         # the hull's lit white (~236) shows the paint at full strength
MIN_HULL_PX = 6                    # fewer hull pixels than this: the sprite gets no mask


# Parts whose hull is DARK metal (so the light-metal rule finds none): name -> (luminance none up to, full
# from, shade gain). The shade is lifted by the gain so the paint colour reads on the dark housing; the
# coloured lenses stay out through the same low-saturation test.
DARK_HULL = {'rover_lightbar': (22.0, 40.0, 2.4)}


def _ramp(v, a, b):
    return np.clip((v - a) / (b - a), 0.0, 1.0)


def hull_weight(rgba):
    """rgba: HxWx4 float array 0..255. Returns HxW 0..1, how much each pixel is paintable hull."""
    r, g, b = rgba[..., 0], rgba[..., 1], rgba[..., 2]
    sat = np.maximum(np.maximum(r, g), b) - np.minimum(np.minimum(r, g), b)
    lum = 0.299 * r + 0.587 * g + 0.114 * b
    return _ramp(lum, LUM_NONE, LUM_FULL) * (1.0 - _ramp(sat, SAT_FULL, SAT_NONE))


NO_MASK = ('astronaut', 'flag', 'wheel_tyre', 'rover_tyre')   # not paint: a suit, cloth, rubber
TOP_ONLY = 'eng_'   # engines: only the mount plate at the top; the plumbing and the bell keep their colour
TOP_SKIP = ('eng_limpet', 'eng_barnacle')   # radial engines in a housing: the housing is hull
TOP_ROW_W = 0.8     # ... the rows from the top that are this wide (of the widest row) or more
TOP_LUM_NONE, TOP_LUM_FULL = 60.0, 100.0   # the mount is mid grey metal: a lower luminance counts


def _top_only(a, alpha):
    """Engines: hull = the unsaturated metal of the full-width mount rows at the top, nothing below."""
    r, g, b = a[..., 0], a[..., 1], a[..., 2]
    sat = np.maximum(np.maximum(r, g), b) - np.minimum(np.minimum(r, g), b)
    lum = 0.299 * r + 0.587 * g + 0.114 * b
    w = _ramp(lum, TOP_LUM_NONE, TOP_LUM_FULL) * (1.0 - _ramp(sat, SAT_FULL, SAT_NONE)) * alpha
    widths = (alpha > 0.5).sum(axis=1)
    widest = int(widths.max()) if widths.size else 0
    keep, started = 0, False
    for y in range(w.shape[0]):
        if widths[y] == 0 and not started:
            continue
        started = True
        if widths[y] < TOP_ROW_W * widest:
            break
        keep = y + 1
    w[keep:] = 0.0
    return w


def _bleed(shade, w, steps=4):
    """Spread the hull shade into the pixels around the hull (alpha 0 there), so linear filtering at
    the mask's edge blends towards the hull's own shade and not towards black."""
    s = shade * (w > 0.0)
    have = w > 0.0
    for _ in range(steps):
        acc = np.zeros_like(s)
        cnt = np.zeros_like(s)
        for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1), (-1, -1), (-1, 1), (1, -1), (1, 1)):
            sh = np.roll(np.roll(s, dy, 0), dx, 1)
            hv = np.roll(np.roll(have, dy, 0), dx, 1)
            acc += sh * hv
            cnt += hv
        grow = (~have) & (cnt > 0)
        s = np.where(grow, acc / np.maximum(cnt, 1), s)
        have = have | grow
    return np.where(have, s, 0.0)


def weights(name, im):
    """Hull weight 0..1 per pixel of sprite `im` (alpha included), or None if it gets no mask."""
    if name in NO_MASK:
        return None
    a = np.asarray(im.convert('RGBA'), dtype=np.float32)
    w = hull_weight(a) * (a[..., 3] / 255.0)
    if name in DARK_HULL:
        lo, hi, _ = DARK_HULL[name]
        r, g, b = a[..., 0], a[..., 1], a[..., 2]
        sat = np.maximum(np.maximum(r, g), b) - np.minimum(np.minimum(r, g), b)
        w = _ramp(0.299 * r + 0.587 * g + 0.114 * b, lo, hi) * (1.0 - _ramp(sat, SAT_FULL, SAT_NONE)) * (a[..., 3] / 255.0)
    if name.startswith(TOP_ONLY) and name not in TOP_SKIP:
        w = _top_only(a, a[..., 3] / 255.0)
    if int((w > 0.5).sum()) < MIN_HULL_PX:
        return None
    return w


def mask(im, name='', w=None):
    """The paint mask of sprite `im` (same size, RGBA), or None if it has (almost) no hull. w: the hull
    weights to use (the sharp sprite's, halved, for the normal sheet), else worked out from `im`."""
    if w is None:
        w = weights(name, im)
        if w is None:
            return None
    a = np.asarray(im.convert('RGBA'), dtype=np.float32)
    lum = 0.299 * a[..., 0] + 0.587 * a[..., 1] + 0.114 * a[..., 2]
    gain = DARK_HULL[name][2] if name in DARK_HULL else SHADE_GAIN
    shade = _bleed(np.clip(lum * gain, 0.0, 255.0), w)
    out = np.zeros(a.shape, np.uint8)
    out[..., 0] = out[..., 1] = out[..., 2] = np.clip(shade + 0.5, 0, 255).astype(np.uint8)
    out[..., 3] = np.clip(w * 255.0 + 0.5, 0.0, 255.0).astype(np.uint8)
    return Image.fromarray(out, 'RGBA')


def half_weights(w):
    """Sharp hull weights -> the normal (half size) sprite's: the mean of each 2 x 2 block."""
    h, ww = w.shape[0] // 2 * 2, w.shape[1] // 2 * 2
    return w[:h, :ww].reshape(h // 2, 2, ww // 2, 2).mean(axis=(1, 3))
