"""Mechanical detail helpers shared by the part sprites (ribbing, iso-grid, pipes, bells)."""
import numpy as np
from .common import *


def ribbed(cv, m, n, depth=0.34, ref=None, xr=None):
    """Vertical corrugation: ribs equally spaced in angle, so they bunch up towards the edges."""
    def f(u, x, y):
        th = np.arccos(1 - 2 * np.clip(u, 0, 1))
        ph = (th * n / np.pi) % 1
        return 1 - depth + depth * np.sin(np.pi * ph) ** 0.6
    cv.modulate(m, f, ref, xr)


def isogrid(cv, m, hw, cell=3.0, depth=0.26, ref=None, xr=None):
    """Waffle / iso-grid skin."""
    def f(u, x, y):
        th = np.arccos(1 - 2 * np.clip(u, 0, 1))
        col = (th * hw / cell) % 1
        row = (y / cell) % 1
        line = (col < 0.2) | (row < 0.2)
        return np.where(line, 1 - depth, 1 + 0.04)
    cv.modulate(m, f, ref, xr)


def joint(cv, body_inner, y0, y1, dark=0.8, xr=None):
    m = cv.mask().rect(0, y0, cv.w, y1) & body_inner
    cv.mul(m, dark)
    cv.seam(0, y0, cv.w, y0, body_inner, 0.5, 0.62)
    cv.seam(0, y1, cv.w, y1, body_inner, 0.5, 0.62)


def tube(cv, pts, wd, base=METAL, ref_hw=None):
    """A shaded pipe following a polyline (row-wise cylinder shading)."""
    m = cv.mask().line(pts, wd)
    cv.fill(m, base, outline=False)
    return m


def cylinder(cv, x0, y0, x1, y1, base=METAL, r=0.7, rings=()):
    m = cv.mask().rrect(x0, y0, x1, y1, r)
    cv.fill(m, base, xr=((x0 + x1) / 2, (x1 - x0) / 2))
    for ry in rings:
        cv.mul(cv.mask().rect(x0, ry, x1, ry + 1.0) & m, 0.68)
        cv.lighten(cv.mask().rect(x0, ry + 1.0, x1, ry + 1.5) & m, 0.25)
    return m


def bolts(cv, xs, y, r=0.5, clip=None):
    for x in xs:
        cv.rivet(x, y, r)


def bell(cv, cx, y0, y1, tw, ew, lip=2.0, bands=2.2, base=BELLC, curve=0.55):
    pts_l, pts_r = [], []
    n = 24
    for i in range(n + 1):
        t = i / n
        hw = (tw + (ew - tw) * t ** curve) / 2
        y = y0 + (y1 - y0) * t
        pts_l.append((cx - hw, y))
        pts_r.append((cx + hw, y))
    m = cv.mask().poly(pts_l + pts_r[::-1])
    cv.fill(m, base)
    inner = m.erode(0.7)

    def f(u, x, y):
        ph = ((y - y0) / bands) % 1
        return 0.74 + 0.4 * np.sin(np.pi * ph) ** 0.8

    cv.modulate(inner, f, ref=m)
    cv.fill(cv.mask().rect(0, y1 - lip, cv.w, y1) & inner, (138, 142, 148), ref=m, outline=False)
    cv.mul(cv.mask().rect(0, y1 - lip - 0.7, cv.w, y1 - lip) & inner, 0.6)
    return m


def plate(cv, cx, y0, y1, w, base=DARK):
    m = cv.mask().rrect(cx - w / 2, y0, cx + w / 2, y1, 0.6)
    cv.fill(m, base, xr=(cx, w / 2))
    return m
