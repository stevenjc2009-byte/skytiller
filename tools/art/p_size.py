"""2026-12-02 size batch: the 0.6 m mini class and the missing 1 / 2 / 3 m sizes, built from the same
drawing code as the parts they match. Appended as its own atlas group so older sprite indices stay put."""
from PIL import Image
from .common import *
from .detail import *
from . import p_tank as T, p_couple as K, p_util as U, p_power as P, p_res as R
from .p_ion import GLOW
from .p_eng import PLATE

T.STYLE.update({
    '0s': dict(race=False, inter=None, decal=None, fit=None),
    '0m': dict(race=False, inter=None, decal=None, fit='vent'),
    '0l': dict(race=True, inter=None, decal=None, fit=None),
    '1s': dict(race=False, inter=None, decal=None, fit=None),
    '3s': dict(race=False, inter=None, decal=None, fit='feed'),
    '3l': dict(race=True, inter=0.42, decal='stencil', fit=None),
})
NEW_TANKS = [('0s', 0.6, 0.6), ('0m', 0.6, 1.2), ('0l', 0.6, 2.4), ('1s', 1.2, 0.6), ('3s', 3, 1), ('3l', 3, 6)]


def flare(top_m, bot_m, hm):
    """Adapter turned over: wide ring on top. Flipped top to bottom, so the light still comes from the side."""
    return K.adapter(bot_m, top_m, hm).transpose(Image.FLIP_TOP_BOTTOM)


def gas_drum():
    """2 m high-pressure gas drum: domed tank in a bolted cradle with a pale blue band and valve bosses."""
    w, h = px(2.0), px(1.0)
    cv = Cv(w, h)
    cx, hw = w / 2, w / 2
    body = cv.mask().rrect(0, 1.6, w, h - 1.6, 8.0)
    ring = cv.mask().rect(0, 0, w, 3.0) | cv.mask().rect(0, h - 3.0, w, h)
    cv.fill(body, (196, 200, 206), xr=(cx, hw))
    brushed(cv, body.erode(0.6), 0.02, 47)
    cv.fill(cv.mask().rect(0, h * 0.40, w, h * 0.58) & body.erode(0.6), GLOW, xr=(cx, hw), outline=False)
    for y in (h * 0.24, h * 0.76):
        cv.mul(cv.mask().rect(0, y - 0.6, w, y + 0.6) & body, 0.62)
        cv.lighten(cv.mask().rect(0, y + 0.6, w, y + 1.2) & body, 0.2)
    cv.fill(ring, PLATE, xr=(cx, hw))
    for y in (1.5, h - 1.5):
        bolt_ring(cv, cx, hw, y, 14, 0.38, ring)
    cv.lighten(cv.mask().circle(cx - hw * 0.45, h * 0.31, 2.6) & body, 0.25)
    return cv.finish()


GROUP = [(f'tank_{k}', (lambda k=k, w=w, h=h: T.tank(k, w, h))) for k, w, h in NEW_TANKS] + [
    ('mono_3', lambda: R._mono_stack(3, 1.4, 3)),
    ('gas_drum', gas_drum),
    ('decoupler_0', lambda: K.decoupler(0.6, 0.2)),
    ('adapter_10', lambda: K.adapter(0.6, 1.2, 0.5)),
    ('adapter_31', lambda: K.adapter(1.2, 3, 1.6)),
    ('flare_01', lambda: flare(1.2, 0.6, 0.5)),
    ('flare_12', lambda: flare(2, 1.2, 0.8)),
    ('flare_23', lambda: flare(3, 2, 1.0)),
    ('flare_13', lambda: flare(3, 1.2, 1.6)),
    ('nose_0', lambda: K.nose(0.6, 0.7)),
    ('heatshield_0', lambda: U.heatshield(0.6, 0.2)),
    ('heatshield_1l', lambda: U.heatshield(1.2, 0.2)),
    ('battery_0', lambda: P._battery_ring(0.6, 0.3, 4)),
    ('battery_3', lambda: P._battery_ring(3, 0.6, 16)),
    ('shroud_0', lambda: K.shroud(0.6)),
]
