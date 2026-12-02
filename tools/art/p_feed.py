"""Fuel line (2026-12-02): a short crossfeed pipe, drawn for the RIGHT side - the donor tank is on the
left (x = 0), the open end with its coupling flange is on the right. 10 x 8 px (0.3 x 0.25 m)."""
from .common import *
from .detail import *


def fuel_line():
    w, h = px(0.3), px(0.25)
    cv = Cv(w, h)
    saddle = cv.mask().rrect(0, 0.4, 2.2, h - 0.4, 0.5)          # clamp on the donor tank's skin
    cv.fill(saddle, (112, 116, 122), xr=(1.1, 1.1))
    body = cv.mask().rect(1.6, 1.9, w - 1.6, h - 1.9)             # the pipe itself
    cv.fill(body, (176, 180, 186), xr=(w / 2, h / 2 - 1.9), outline=False)
    cv.modulate(body, lambda u, x, y: 0.7 + 0.5 * np.sin(np.pi * np.clip((y - 1.9) / (h - 3.8), 0, 1)))
    flange = cv.mask().rrect(w - 2.4, 0.5, w, h - 0.5, 0.4)       # coupling flange at the tip
    cv.fill(flange, (150, 154, 160), xr=(w - 1.2, 1.2))
    cv.mul(cv.mask().rect(w - 2.6, 0.5, w - 2.3, h - 0.5), 0.55)   # seam in front of the flange
    cv.rivet(1.1, 1.4, 0.3)
    cv.rivet(1.1, h - 1.4, 0.3)
    return cv.finish()
