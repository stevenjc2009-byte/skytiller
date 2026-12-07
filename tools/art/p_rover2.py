"""Parts v2 - radiator and rover bodies (2026-12-07): a side-mounted heat radiator, the rover chassis
(frame with a battery in its belly), an open rover cab with a seat, and a wide light bar.
Radial parts (radiator, light bar) are drawn for the RIGHT side: the mount edge is on the left (x = 0).
Keep the sizes in step with source/sim/parts_rows_b.inc (P_RADIATOR .. P_ROVER_LIGHTBAR)."""
import numpy as np
from .common import *
from .detail import *
from .p_power import mount, _batt_marks, YEL, SKIN
from .p_misc import _lens

COPPER = (196, 118, 66)
COAT = (232, 234, 238)       # white radiator coating
ORG = (232, 112, 40)


def radiator():
    """Flat radiator panel on a saddle: copper coolant header down the hull side, white fins across it,
    dark gaps between the fins and a hot orange tip."""
    w, h = px(0.4), px(2.4)
    cv = Cv(w, h)
    mount(cv, h, 2.4, 3.0)
    pipe(cv, [(2.6, 5.0), (2.6, h - 5.0)], 1.8, COPPER)                    # coolant header on the hull side
    plate = cv.mask().rrect(2.6, 1.2, w - 0.2, h - 1.2, 0.5)
    cv.fill(plate, COAT, xr=((2.6 + w) / 2, (w - 2.8) / 2))
    inner = plate.erode(0.6)
    n = 14
    for k in range(n):                                                    # fins: a dark gap between each
        y = 2.2 + (h - 4.4) * (k + 1) / (n + 1)
        cv.mul(cv.mask().rect(0, y - 0.35, w, y + 0.35) & inner, 0.58)
        cv.lighten(cv.mask().rect(0, y + 0.35, w, y + 0.8) & inner, 0.2)
    for y in (h * 0.22, h * 0.50, h * 0.78):                              # feed pipes from the header
        pipe(cv, [(2.6, y), (w - 1.6, y)], 0.9, COPPER, clip=plate)
    cv.flat(cv.mask().rect(w - 1.4, 1.2, w - 0.2, h - 1.2) & plate, ORG)   # outer edge runs hot
    return cv.finish()


def rover_chassis():
    """Stack frame: bolted end rings, two dark battery bays with charge strips, orange stripe, side lugs."""
    w, h = px(1.2), px(2.4)
    cv = Cv(w, h)
    cx, hw = w / 2, w / 2
    xr = (cx, hw)
    body = cv.mask().rrect(0, 0, w, h, 0.8)
    cv.fill(body, (176, 182, 190), xr=xr)
    inner = body.erode(0.6)
    brushed(cv, inner, 0.03, 71)
    rh = 3.0
    band(cv, 0, rh, body, (206, 209, 214), xr=xr)
    band(cv, h - rh, h, body, (206, 209, 214), xr=xr)
    bolt_ring(cv, cx, hw, rh / 2, 7, 0.34, body)
    bolt_ring(cv, cx, hw, h - rh / 2, 7, 0.34, body)
    weld(cv, rh, inner, 0.8)
    weld(cv, h - rh, inner, 0.8)
    for k in range(2):                                                    # two battery bays
        y0 = rh + 3.0 + k * (h - 2 * rh - 6.0) / 2
        y1 = y0 + (h - 2 * rh - 6.0) / 2 - 3.0
        bay = cv.mask().rrect(4.0, y0, w - 4.0, y1, 1.0) & inner
        cv.fill(bay, (74, 78, 86), xr=xr)
        strip = cv.mask().rect(4.0, (y0 + y1) / 2 - 1.6, w - 4.0, (y0 + y1) / 2 + 1.6) & bay
        cv.fill(strip, YEL, xr=xr, outline=False)
        _batt_marks(cv, cx, (y0 + y1) / 2, 0.9, strip)
        for t in (0.2, 0.8):                                              # cooling slots
            yy = y0 + (y1 - y0) * t
            cv.mul(cv.mask().rect(5.0, yy - 0.3, w - 5.0, yy + 0.3) & bay, 0.55)
    cv.flat(cv.mask().rect(0, h * 0.5 - 0.7, w, h * 0.5 + 0.7) & inner, ORG)   # chassis stripe
    return cv.finish()


def rover_cab():
    """Open cab: rounded hull, wide window with the seat back and a helmet in it, roll bar, side hatch line."""
    w, h = px(1.2), px(1.0)
    cv = Cv(w, h)
    cx, hw = w / 2, w / 2
    xr = (cx, hw)
    body = cv.mask().rrect(0, 0, w, h, 2.4)
    cv.fill(body, (230, 232, 236), xr=xr)
    inner = body.erode(0.6)
    brushed(cv, inner, 0.03, 73)
    base = cv.mask().rect(0, h - 3.2, w, h) & body
    cv.fill(base, (150, 154, 160), xr=xr, outline=False)
    cv.mul(cv.mask().rect(0, h - 3.6, w, h - 3.0) & inner, 0.66)
    bolt_ring(cv, cx, hw - 2.5, h - 1.6, 7, 0.4, inner)
    area = cv.mask().rect(0, 2.0, w, h - 3.2) & inner
    gl = cv.mask().rrect(4.0, 5.0, w - 4.0, 19.0, 3.0) & area                 # wide window
    cv.mul(gl, 0.6)
    gi = cv.mask().rrect(5.4, 6.4, w - 5.4, 17.6, 2.4) & area
    cv.flat(gi, (40, 50, 64))
    cv.flat(cv.mask().rrect(10.0, 11.0, 17.0, 17.6, 1.2) & gi, (92, 98, 108))   # seat back
    cv.flat(cv.mask().circle(cx - 3.0, 10.4, 2.6) & gi, (226, 228, 232))        # helmet
    cv.flat(cv.mask().rrect(cx - 4.6, 9.4, cx - 1.2, 11.4, 0.8) & gi, (52, 64, 84))   # visor
    cv.lighten(cv.mask().line([(cx + 4.0, 16.4), (cx + 9.0, 8.4)], 1.2) & gi, 0.28)
    for x in (2.4, w - 2.4):                                                  # roll bar posts
        cv.fill(cv.mask().rect(x - 0.8, 1.0, x + 0.8, 5.0) & body, (120, 126, 134), flat=True)
    weld(cv, 21.0, area, 0.82)
    cv.flat(cv.mask().rect(2.0, 23.0, 8.0, 24.0) & area, ORG)                # accent
    return cv.finish()


def rover_lightbar():
    """Wide light bar on a saddle: dark housing with four lenses in a row down the outer face."""
    w, h = px(0.35), px(1.2)
    cv = Cv(w, h)
    mount(cv, h, 2.2, 2.0)
    hs = cv.mask().rrect(2.0, 1.0, w - 0.3, h - 1.0, 1.4)
    cv.fill(hs, (70, 74, 82), xr=((2.0 + w) / 2, (w - 2.3) / 2))
    for k in range(4):
        y0 = 2.6 + k * (h - 5.2) / 4
        _lens(cv, cv.mask().rrect(w - 4.6, y0, w - 0.9, y0 + (h - 5.2) / 4 - 1.0, 0.8))
    for y in (h * 0.25, h * 0.5, h * 0.75):                               # cooling ribs behind the lenses
        cv.mul(cv.mask().rect(2.6, y - 0.3, w - 5.0, y + 0.3) & hs.erode(0.5), 0.6)
    return cv.finish()


GROUP = [('radiator', radiator), ('rover_chassis', rover_chassis), ('rover_cab', rover_cab),
         ('rover_lightbar', rover_lightbar)]
