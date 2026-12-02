"""Docking ports (GAME-3, 2026-12-02). Drawn with the docking face at the TOP of the image:
a wide machined mounting collar at the bottom, a narrower docking ring above it, three guide
petals standing up from the ring and a dark soft-capture seal across the face."""
import numpy as np
from .common import *
from .detail import *

COLLAR = (186, 190, 196)
RING = (206, 209, 214)
PETAL = (170, 174, 180)
SEAL = (64, 67, 72)


def dock_port(wm, hm):
    w, h = px(wm), px(hm)
    cv = Cv(w, h)
    cx, hw = w / 2, w / 2
    ring_hw = hw * 0.74
    petal_h = h * 0.26             # guide petals: top 26 % of the image
    ring_top = petal_h
    ring_bot = h * 0.58
    # mounting collar (bottom, full width) with a bolted flange
    collar = cv.mask().rrect(0, ring_bot, w, h, 0.6)
    cv.fill(collar, COLLAR, xr=(cx, hw), outline=False)
    weld(cv, ring_bot + (h - ring_bot) * 0.45, collar)
    bolt_ring(cv, cx, hw, ring_bot + (h - ring_bot) * 0.72, max(6, int(wm * 8)), 0.4, collar)
    cv.mul(cv.mask().rect(0, h - 0.8, w, h) & collar, 0.78)
    # docking ring (narrower) with a latch band
    ring = cv.mask().rrect(cx - ring_hw, ring_top, cx + ring_hw, ring_bot + 0.6, 0.6)
    cv.fill(ring, RING, xr=(cx, ring_hw), outline=False)
    brushed(cv, ring, 0.03, seed=7)
    a = ring_top + (ring_bot - ring_top) * 0.45
    band(cv, a, a + max(1.6, M(0.05)), ring, (120, 124, 130), xr=(cx, ring_hw))
    for th in (0.22 * np.pi, 0.5 * np.pi, 0.78 * np.pi):   # latch housings on the visible side
        x = cyl_x(cx, ring_hw, th)
        cv.mul(cv.mask().rect(x - 1.0, a + 2.2, x + 1.0, ring_bot - 1.0) & ring, 0.7)
    # dark soft-capture seal along the docking face
    seal = cv.mask().rect(cx - ring_hw + 0.6, ring_top, cx + ring_hw - 0.6, ring_top + max(1.2, M(0.04)))
    cv.fill(seal, SEAL, xr=(cx, ring_hw), outline=False)
    # three guide petals (two edge-on near the rims, one face-on in the middle)
    pw = ring_hw * 0.34
    for th in (0.16 * np.pi, 0.5 * np.pi, 0.84 * np.pi):
        x = cyl_x(cx, ring_hw * 0.86, th)
        k = 1.0 if abs(th - 0.5 * np.pi) < 0.1 else 0.5
        pm = cv.mask().poly([(x - pw * k, ring_top + 0.4), (x + pw * k, ring_top + 0.4),
                             (x + pw * k * 0.35, 0.4), (x - pw * k * 0.35, 0.4)])
        cv.fill(pm, PETAL, xr=(x, pw * k), outline=False)
        cv.mul(cv.mask().rect(x - pw * k, ring_top - 0.6, x + pw * k, ring_top + 0.4) & pm, 0.8)
    # small yellow alignment mark on the collar
    cv.flat(cv.mask().rect(cx - 0.8, ring_bot + 1.2, cx + 0.8, ring_bot + 3.2) & collar, (222, 186, 40))
    return cv.finish()


GROUP = [('dock_1', lambda: dock_port(1.2, 0.5)), ('dock_2', lambda: dock_port(2.0, 0.6))]
