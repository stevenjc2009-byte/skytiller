"""Parts v2 - landing gear wheel (PLANE-1, 2026-12-03), drawn for the RIGHT side: a mount plate on the
hull side (x = 0), a shock strut with its torque links, and the tyre at the outer end. The tyre is also a
sprite of its own, which the game turns as it rolls. Keep TYRE in step with source/sim/wheel.c.
The rover wheel (NEW-7) is the motor version: a bigger lugged tyre with the motor in its hub."""
import numpy as np
from .common import *
from .detail import *

W, H, TYRE = 1.2, 0.75, 0.45      # metres; tyre radius as a share of the height


def _tyre(cv, cx, cy, r):
    tyre = cv.mask().circle(cx, cy, r)
    cv.fill(tyre, (58, 61, 66), xr=(cx, r))
    for i in range(16):                                                   # tread blocks
        t = 2 * np.pi * (i + 0.5) / 16
        a, b = r * 0.86, r - 0.3
        cv.mul(cv.mask().line([(cx + np.cos(t) * a, cy + np.sin(t) * a),
                               (cx + np.cos(t) * b, cy + np.sin(t) * b)], 0.6) & tyre, 0.62)
    cv.mul(cv.mask().circle(cx, cy, r * 0.70) - cv.mask().circle(cx, cy, r * 0.62), 0.7)   # side wall
    rim = cv.mask().circle(cx, cy, r * 0.60)
    cv.fill(rim, (198, 202, 208), xr=(cx, r * 0.6))
    for i in range(5):                                                    # holes between the spokes
        t = 2 * np.pi * i / 5 - np.pi / 2
        cv.flat(cv.mask().circle(cx + np.cos(t) * r * 0.37, cy + np.sin(t) * r * 0.37, r * 0.125), (70, 74, 80))
    cv.fill(cv.mask().circle(cx, cy, r * 0.17), (232, 112, 40), xr=(cx, r * 0.17), outline=False)   # hub cap


def wheel():
    w, h = px(W), px(H)
    cv = Cv(w, h)
    cy, r = h / 2.0, TYRE * h
    cx = w - r
    plate = cv.mask().rrect(0, h * 0.10, 2.6, h * 0.90, 0.6)
    cv.fill(plate, (150, 154, 160), xr=(1.3, 1.3))
    for t in (0.20, 0.50, 0.80):
        cv.rivet(1.2, h * t, 0.4)
    for s in (-1, 1):                                                     # side braces
        cv.fill(cv.mask().line([(2.0, cy + s * h * 0.32), (cx - r * 0.55, cy + s * 1.2)], 1.5), (138, 142, 148), outline=True)
    cyl = cv.mask().rect(1.6, cy - 2.6, cx - r * 0.35, cy + 2.6)          # shock strut, along x
    cv.fill(cyl, (206, 210, 215), flat=True)
    cv.modulate(cyl.erode(0.5), lambda u, x, y: 1.08 - 0.07 * np.abs(y - cy + 0.8) ** 1.2)
    cv.fill(cv.mask().rect(1.6, cy - 2.6, 4.2, cy + 2.6), (232, 112, 40), flat=True)
    _tyre(cv, cx, cy, r)
    return cv.finish()


def wheel_tyre():
    d = px(H)
    cv = Cv(d, d)
    _tyre(cv, d / 2.0, d / 2.0, TYRE * d)
    return cv.finish()


RW, RH = 1.3, 1.0                 # rover wheel (NEW-7), metres


def _rover_tyre(cv, cx, cy, r):
    """A wide, soft rover tyre: deep chevron lugs, a spoked rim and the drive motor in the hub."""
    tyre = cv.mask().circle(cx, cy, r)
    cv.fill(tyre, (66, 64, 60), xr=(cx, r))
    for i in range(12):                                                   # chunky lugs round the edge
        t = 2 * np.pi * (i + 0.5) / 12
        a, b = r * 0.78, r - 0.2
        for s in (-0.09, 0.09):
            cv.mul(cv.mask().line([(cx + np.cos(t) * a, cy + np.sin(t) * a),
                                   (cx + np.cos(t + s) * b, cy + np.sin(t + s) * b)], 0.9) & tyre, 0.58)
    cv.mul(cv.mask().circle(cx, cy, r * 0.74) - cv.mask().circle(cx, cy, r * 0.67), 0.72)   # side wall
    rim = cv.mask().circle(cx, cy, r * 0.64)
    cv.fill(rim, (176, 182, 188), xr=(cx, r * 0.64))
    for i in range(6):                                                    # six open spokes
        t = 2 * np.pi * i / 6
        cv.flat(cv.mask().circle(cx + np.cos(t) * r * 0.43, cy + np.sin(t) * r * 0.43, r * 0.12), (62, 66, 72))
    motor = cv.mask().circle(cx, cy, r * 0.27)
    cv.fill(motor, (52, 150, 120), xr=(cx, r * 0.27))                     # green hub motor
    cv.flat(cv.mask().circle(cx, cy, r * 0.10), (232, 112, 40))           # orange axle cap


def rover_wheel():
    w, h = px(RW), px(RH)
    cv = Cv(w, h)
    cy, r = h / 2.0, TYRE * h
    cx = w - r
    plate = cv.mask().rrect(0, h * 0.18, 3.0, h * 0.82, 0.7)
    cv.fill(plate, (150, 154, 160), xr=(1.5, 1.5))
    for t in (0.26, 0.50, 0.74):
        cv.rivet(1.4, h * t, 0.45)
    arm = cv.mask().rect(2.4, cy - 3.2, cx - r * 0.5, cy + 3.2)          # swing arm to the hub
    cv.fill(arm, (120, 126, 134), flat=True)
    cv.modulate(arm.erode(0.5), lambda u, x, y: 1.1 - 0.05 * np.abs(y - cy + 1.0) ** 1.1)
    for s in (-1, 1):                                                     # spring struts
        cv.fill(cv.mask().line([(2.6, cy + s * h * 0.28), (cx - r * 0.6, cy + s * 2.0)], 1.4), (206, 210, 215), outline=True)
    box = cv.mask().rrect(3.2, cy - 2.4, 7.4, cy + 2.4, 0.6)              # motor control box, charge in
    cv.fill(box, (52, 150, 120), xr=(5.3, 2.1))
    cv.flat(cv.mask().rect(4.4, cy - 0.5, 6.2, cy + 0.5), (250, 214, 70))
    _rover_tyre(cv, cx, cy, r)
    return cv.finish()


def rover_tyre():
    d = px(RH)
    cv = Cv(d, d)
    _rover_tyre(cv, d / 2.0, d / 2.0, TYRE * d)
    return cv.finish()


GROUP = [('wheel', wheel), ('wheel_tyre', wheel_tyre), ('rover_wheel', rover_wheel), ('rover_tyre', rover_tyre)]
