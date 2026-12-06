"""planet_bodies.py - disc textures for every body except Earth (gfx/planets.t3s).

Same recipe as planet_earth.py (whose helpers it uses): SIZE x SIZE RGBA, the disc fills
the square, one sample per texel (chunky pixel art, sampled nearest by the game), unlit
(the game adds the soft rim shadow), transparent outside. Each body gets its own
seeded noise and features:

  sun       granulation, darker limb, a few spots      mercury   grey-brown, crater-packed
  venus     cream cloud deck in sideways V bands         moon      grey, dark maria, rayed craters
  mars      rust dust, dark plains, canyon, polar cap    phobos    dark, lumpy, one huge crater
  deimos    smooth tan dust, a few soft craters          jupiter   belts and zones, red oval
  io        sulphur yellow, red / black volcano spots    europa    white ice, red-brown cracks
  ganymede  dark old ground + pale grooved bands         callisto  dark, bright pits, ringed basin
  saturn    soft cream bands, tipped with its rings  titan     orange haze, dark dune belt
  ceres     dark grey, craters, two bright salt spots    vesta     pale grey-brown, one giant basin
  eros      tan, lumpy, a few soft craters

The average colour of each face is pulled onto the body's map colour (source/sim/bodies.c)
so the texture fades into the flat disc colour without a jump when zooming in.

Run (from the repo root):
  py -3 -I tools/art/planet_bodies.py
"""
import site
import sys
from pathlib import Path

site.addsitedir(site.getusersitepackages())
sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np                     # noqa: E402
from PIL import Image                  # noqa: E402
import planet_earth as pe              # noqa: E402

SIZE = pe.SIZE
OUT = pe.OUT
PREVIEW = pe.PREVIEW

# body -> map colour (bodies.c mapColor): the face's mean colour is pulled onto it
MAP = {
    "sun": (255, 244, 200), "mercury": (160, 150, 140), "venus": (230, 200, 130),
    "moon": (190, 190, 186), "mars": (200, 100, 60), "phobos": (130, 116, 104),
    "deimos": (160, 146, 130), "jupiter": (210, 176, 134), "io": (232, 214, 96),
    "europa": (222, 228, 238), "ganymede": (156, 144, 128), "callisto": (100, 92, 84),
    "saturn": (222, 200, 150), "titan": (212, 158, 78),
    "ceres": (112, 108, 104), "vesta": (166, 158, 146), "eros": (178, 148, 108),
}
ORDER = ["sun", "mercury", "venus", "moon", "mars", "phobos", "deimos", "jupiter", "io", "europa",
         "ganymede", "callisto", "saturn", "titan", "ceres", "vesta", "eros"]   # atlas index = 1 + position (earth.png is 0)


def face():
    u, v = pe.disc_coords(SIZE, 1)
    lat, lon, inside = pe.ortho_latlon(u, v)
    la, lo = np.radians(lat), np.radians(lon)
    xyz = np.stack([np.cos(la) * np.cos(lo), np.cos(la) * np.sin(lo), np.sin(la)], -1)
    return u, v, lat, lon, inside, xyz


def rand_dirs(rng, n):
    d = rng.normal(size=(n, 3))
    return d / np.linalg.norm(d, axis=1, keepdims=True)


def ang_dist(xyz, c):
    """Angle (rad) between every texel's unit vector and direction c."""
    return np.arccos(np.clip(xyz @ c, -1.0, 1.0))


def craters(xyz, rng, n, rmin, rmax, out, floor_k, rim_k, rays=0.0):
    """Paint n craters (angular radii rmin..rmax rad, small ones commoner) into out (RGB)."""
    cs = rand_dirs(rng, n)
    rs = rmin * (rmax / rmin) ** (rng.random(n) ** 2.2)
    for c, r in sorted(zip(cs, rs), key=lambda t: -t[1]):
        d = ang_dist(xyz, c) / r
        bowl = d < 0.78
        rim = (d >= 0.78) & (d < 1.08)
        out[bowl] *= floor_k
        out[rim] = np.minimum(out[rim] * rim_k, 255.0)
        if rays > 0.0 and r > rmax * 0.45:     # bright ray streaks around big young craters
            a = np.arctan2(xyz @ np.cross(c, [0.0, 0.0, 1.0]), xyz[..., 2])
            ray = (d > 1.08) & (d < 3.2) & (np.cos(a * 7.0 + r * 40.0) > 0.86)
            out[ray] = np.minimum(out[ray] * rays, 255.0)


def pal(mask_list, base, out=None):
    """Layer flat palette colours: base, then (mask, colour) in order."""
    o = np.empty(mask_list[0][0].shape + (3,), np.float32) if out is None else out
    o[:] = base
    for m, col in mask_list:
        o[m] = col
    return o


def match_mean(col, inside, target, strength=1.0):
    mean = col[inside].mean(axis=0)
    gain = 1.0 + (np.array(target, np.float32) / np.maximum(mean, 1.0) - 1.0) * strength
    return np.clip(col * gain, 0.0, 255.0)


# ---------------------------------------------------------------------------------------
def sun():
    u, v, lat, lon, inside, xyz = face()
    gran = pe.fbm(lat, lon, 9.0, 501, 2)
    rng = np.random.default_rng(5)
    col = pal([(pe.clean(gran > 0.55), (255, 226, 120)), (pe.clean(gran < 0.42), (250, 180, 64))],
              (255, 206, 96))
    r = np.sqrt(u * u + v * v)
    limb = r > 0.80
    col[limb] = col[limb] * 0.86 + np.array([60, 0, 0]) * 0.14
    col[r > 0.93] = (226, 134, 40)
    for c in rand_dirs(rng, 3):            # a few dark spots, warm penumbra
        if c[0] < 0.2:
            c = -c
        d = ang_dist(xyz, c)
        col[d < 0.13] = (214, 128, 44)
        col[d < 0.07] = (130, 62, 24)
    return col, inside, 0.55   # stays bright: only half way onto the pale map colour


def mercury():
    u, v, lat, lon, inside, xyz = face()
    n = pe.fbm(lat, lon, 2.2, 611, 4)
    col = pal([(pe.clean(n > 0.56), (160, 150, 140)), (pe.clean(n < 0.44), (112, 104, 98))], (140, 130, 122))
    craters(xyz, np.random.default_rng(61), 70, 0.04, 0.30, col, 0.78, 1.22, 1.18)
    return col, inside, 1.0


def venus():
    u, v, lat, lon, inside, xyz = face()
    w = pe.fbm(lat, lon, 2.0, 721, 3)
    # sideways V bands: latitude bent by |lat| and longitude, plus swirl noise
    band = np.sin(np.radians(lat * 1.0) * 6.0 + np.abs(np.radians(lat)) * 5.0 + np.radians(lon) * 1.3
                  + (w - 0.5) * 6.0)
    col = pal([(pe.clean(band > 0.45), (240, 220, 160)), (pe.clean(band < -0.55), (200, 160, 96))],
              (226, 196, 128))
    col[pe.clean((w > 0.62) & (band > 0.0))] = (248, 236, 196)
    return col, inside, 1.0


def moon():
    u, v, lat, lon, inside, xyz = face()
    maria = pe.fbm(lat, lon, 1.6, 801, 4)
    det = pe.fbm(lat, lon, 6.0, 803, 2)
    sea = maria > float(np.quantile(maria[inside], 0.72))
    col = pal([(pe.clean(sea), (122, 122, 124)), (pe.clean(sea & (det > 0.55)), (108, 108, 112)),
               (pe.clean(~sea & (det > 0.6)), (210, 208, 204))], (184, 182, 178))
    craters(xyz, np.random.default_rng(81), 40, 0.035, 0.22, col, 0.82, 1.18, 1.22)
    return col, inside, 1.0


def mars():
    u, v, lat, lon, inside, xyz = face()
    n = pe.fbm(lat, lon, 1.5, 901, 4)
    det = pe.fbm(lat, lon, 5.0, 903, 2)
    dark = n < float(np.quantile(n[inside], 0.28))
    col = pal([(pe.clean(dark), (132, 62, 40)), (pe.clean(~dark & (det > 0.6)), (222, 128, 78)),
               (pe.clean(~dark & (det < 0.38)), (176, 84, 50))], (200, 100, 60))
    # a long canyon just south of the equator
    canyon = (np.abs(lat + 8.0 + (det - 0.5) * 6.0) < 2.6) & (lon > -40.0) & (lon < 40.0)
    col[canyon] = (110, 50, 34)
    alat = np.abs(lat)
    col[pe.clean(lat + (det - 0.5) * 14.0 > 72.0)] = (246, 240, 236)   # north cap
    col[pe.clean(lat - (det - 0.5) * 10.0 < -80.0)] = (236, 226, 220)
    craters(xyz, np.random.default_rng(91), 14, 0.03, 0.10, col, 0.85, 1.12)
    del alat
    return col, inside, 1.0


def phobos():
    u, v, lat, lon, inside, xyz = face()
    n = pe.fbm(lat, lon, 3.0, 1001, 3)
    col = pal([(pe.clean(n > 0.56), (140, 126, 112)), (pe.clean(n < 0.43), (96, 86, 78))], (122, 110, 100))
    # grooves across the face
    g = np.sin(np.radians(lat) * 26.0 + np.radians(lon) * 8.0)
    col[(g > 0.93) & (n > 0.4)] *= 0.82
    rng = np.random.default_rng(101)
    craters(xyz, rng, 18, 0.06, 0.24, col, 0.80, 1.16)
    c = np.array([0.55, 0.35, 0.2]); c /= np.linalg.norm(c)
    d = ang_dist(xyz, c) / 0.55             # the one huge crater
    col[d < 0.8] *= 0.72
    col[(d >= 0.8) & (d < 1.05)] = np.minimum(col[(d >= 0.8) & (d < 1.05)] * 1.25, 255.0)
    return col, inside, 1.0


def deimos():
    u, v, lat, lon, inside, xyz = face()
    n = pe.fbm(lat, lon, 1.8, 1101, 3)
    col = pal([(pe.clean(n > 0.58), (176, 162, 146)), (pe.clean(n < 0.42), (138, 126, 112))], (160, 146, 130))
    craters(xyz, np.random.default_rng(112), 22, 0.07, 0.22, col, 0.78, 1.18)
    return col, inside, 1.0


def jupiter():
    u, v, lat, lon, inside, xyz = face()
    turb = pe.fbm(lat * 3.0, lon, 3.0, 1201, 3)
    y = lat + (turb - 0.5) * 7.0
    bands = [(-90, -48, (176, 150, 120)), (-48, -30, (214, 186, 146)), (-30, -18, (168, 112, 74)),
             (-18, -6, (236, 220, 188)), (-6, 6, (222, 200, 160)), (6, 18, (236, 222, 192)),
             (18, 30, (160, 104, 70)), (30, 44, (220, 194, 152)), (44, 58, (186, 150, 112)),
             (58, 90, (160, 140, 118))]
    col = np.zeros(lat.shape + (3,), np.float32)
    for lo_, hi_, c in bands:
        col[(y >= lo_) & (y < hi_)] = c
    # the great red oval in the southern belt
    du, dv = (lon - 18.0) / 15.0, (lat + 22.0) / 6.0
    oval = du * du + dv * dv
    col[oval < 1.0] = (214, 118, 82)
    col[oval < 0.45] = (196, 92, 62)
    col[(oval >= 1.0) & (oval < 1.5)] = (238, 222, 196)
    return col, inside, 1.0


def io():
    u, v, lat, lon, inside, xyz = face()
    n = pe.fbm(lat, lon, 2.0, 1301, 4)
    col = pal([(pe.clean(n > 0.58), (244, 228, 120)), (pe.clean(n < 0.42), (214, 176, 64)),
               (pe.clean(n > 0.66), (246, 244, 222))], (232, 212, 92))
    rng = np.random.default_rng(131)
    for c in rand_dirs(rng, 16):           # volcanoes: red halo, black vent
        d = ang_dist(xyz, c)
        r = 0.06 + 0.14 * rng.random()
        col[d < r] = (206, 112, 54) if rng.random() < 0.6 else (190, 74, 40)
        col[d < r * 0.35] = (40, 30, 24)
    col[np.abs(lat) > 64.0] = col[np.abs(lat) > 64.0] * 0.82 + np.array([30, 20, 10]) * 0.18
    return col, inside, 1.0


def europa():
    u, v, lat, lon, inside, xyz = face()
    n = pe.fbm(lat, lon, 1.6, 1401, 3)
    col = pal([(pe.clean(n > 0.6), (232, 238, 246)), (pe.clean(n < 0.4), (204, 200, 196))], (220, 226, 236))
    rng = np.random.default_rng(141)
    for k in range(9):                     # cracks: great circles, wobbling a little
        p = rand_dirs(rng, 1)[0]
        wob = pe.fbm(lat, lon, 4.0, 1500 + k, 2) - 0.5
        crack = np.abs(xyz @ p + wob * 0.05) < 0.017
        col[crack] = (186, 126, 96) if k % 3 else (204, 156, 124)
    return col, inside, 1.0


def ganymede():
    u, v, lat, lon, inside, xyz = face()
    n = pe.fbm(lat, lon, 1.4, 1601, 4)
    dark = n < float(np.quantile(n[inside], 0.45))
    g = np.sin((np.radians(lat) * 18.0 + np.radians(lon) * 10.0) + n * 10.0)
    col = pal([(pe.clean(dark), (108, 98, 88)), (pe.clean(~dark & (g > 0.4)), (190, 180, 166))], (160, 150, 136))
    col[np.abs(lat) > 62.0] = col[np.abs(lat) > 62.0] * 0.6 + np.array([236, 238, 242]) * 0.4   # frost caps
    craters(xyz, np.random.default_rng(161), 26, 0.03, 0.10, col, 1.3, 1.25)   # bright young pits
    return col, inside, 1.0


def callisto():
    u, v, lat, lon, inside, xyz = face()
    n = pe.fbm(lat, lon, 2.5, 1701, 3)
    col = pal([(pe.clean(n > 0.58), (112, 104, 94)), (pe.clean(n < 0.42), (76, 70, 62))], (94, 86, 78))
    c = np.array([0.6, 0.45, 0.3]); c /= np.linalg.norm(c)
    d = ang_dist(xyz, c)
    for ring in (0.22, 0.34, 0.48, 0.62):  # the ringed basin
        col[np.abs(d - ring) < 0.018] = (138, 128, 116)
    col[d < 0.12] = (150, 140, 126)
    rng = np.random.default_rng(171)
    for cc in rand_dirs(rng, 90):          # bright pits all over
        col[ang_dist(xyz, cc) < 0.03 + 0.02 * rng.random()] = (196, 188, 176)
    return col, inside, 1.0


def saturn():
    u, v, lat, lon, inside, xyz = face()
    # The view is tipped by pe.LAT0, the same as the rings (source/render/rings.h RING_TILT is
    # its sine), so the bands bow the same way as the near side of the rings.
    y = lat + (pe.fbm(lat * 3.0, lon, 3.0, 1801, 3) - 0.5) * 3.0
    bands = [(-90, -52, (176, 152, 112)), (-52, -38, (206, 180, 130)), (-38, -26, (222, 200, 150)),
             (-26, -14, (204, 172, 118)), (-14, -6, (236, 218, 174)), (-6, 7, (246, 232, 192)),
             (7, 16, (234, 212, 164)), (16, 25, (208, 176, 122)), (25, 37, (226, 204, 154)),
             (37, 48, (206, 182, 132)), (48, 60, (216, 198, 154)), (60, 74, (190, 170, 128)),
             (74, 90, (164, 150, 122))]
    col = np.zeros(lat.shape + (3,), np.float32)
    for lo_, hi_, c in bands:
        col[(y >= lo_) & (y < hi_)] = c
    return col, inside, 1.0


def titan():
    u, v, lat, lon, inside, xyz = face()
    n = pe.fbm(lat, lon, 1.5, 1901, 4)
    det = pe.fbm(lat * 2.0, lon, 5.0, 1903, 2)
    dune = (np.abs(lat + (det - 0.5) * 18.0) < 24.0) & (n > float(np.quantile(n[inside], 0.45)))
    col = pal([(pe.clean(det > 0.60), (226, 172, 90)), (pe.clean(det < 0.40), (198, 144, 68)),
               (pe.clean(dune), (156, 104, 50)), (pe.clean(dune & (det > 0.55)), (136, 90, 44)),
               (pe.clean((n < float(np.quantile(n[inside], 0.14))) & ~dune), (238, 192, 116))], (212, 158, 78))
    col[pe.clean(lat + (det - 0.5) * 16.0 > 66.0)] = (170, 114, 54)      # north polar hood
    r = np.sqrt(u * u + v * v)
    col[r > 0.92] = col[r > 0.92] * 0.55 + np.array([236, 182, 96]) * 0.45   # bright haze rim
    return col, inside, 1.0


def ceres():
    u, v, lat, lon, inside, xyz = face()
    n = pe.fbm(lat, lon, 2.2, 2001, 3)
    col = pal([(pe.clean(n > 0.58), (122, 118, 112)), (pe.clean(n < 0.42), (90, 86, 82))], (106, 102, 98))
    craters(xyz, np.random.default_rng(201), 30, 0.04, 0.18, col, 0.80, 1.16)
    for cc, r in (((0.5, 0.2, 0.25), 0.05), ((0.45, 0.32, 0.2), 0.03)):   # the bright salt spots
        c = np.array(cc); c /= np.linalg.norm(c)
        col[ang_dist(xyz, c) < r] = (236, 234, 226)
    return col, inside, 1.0


def vesta():
    u, v, lat, lon, inside, xyz = face()
    n = pe.fbm(lat, lon, 2.0, 2101, 3)
    col = pal([(pe.clean(n > 0.58), (178, 170, 156)), (pe.clean(n < 0.42), (140, 132, 120))], (160, 152, 140))
    c = np.array([0.3, -0.2, -0.9]); c /= np.linalg.norm(c)
    d = ang_dist(xyz, c) / 0.9               # the giant south basin
    col[d < 0.85] *= 0.80
    col[(d >= 0.85) & (d < 1.0)] = np.minimum(col[(d >= 0.85) & (d < 1.0)] * 1.2, 255.0)
    craters(xyz, np.random.default_rng(211), 24, 0.04, 0.16, col, 0.82, 1.15)
    return col, inside, 1.0


def eros():
    u, v, lat, lon, inside, xyz = face()
    n = pe.fbm(lat, lon, 1.6, 2201, 3)
    col = pal([(pe.clean(n > 0.58), (190, 160, 118)), (pe.clean(n < 0.42), (150, 122, 88))], (172, 142, 102))
    craters(xyz, np.random.default_rng(221), 16, 0.06, 0.22, col, 0.80, 1.15)
    return col, inside, 1.0


MAKERS = {"sun": sun, "mercury": mercury, "venus": venus, "moon": moon, "mars": mars, "phobos": phobos,
          "deimos": deimos, "jupiter": jupiter, "io": io, "europa": europa, "ganymede": ganymede,
          "callisto": callisto, "saturn": saturn, "titan": titan, "ceres": ceres, "vesta": vesta, "eros": eros}


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    PREVIEW.mkdir(parents=True, exist_ok=True)
    tiles = []
    for name in ORDER:
        col, inside, strength = MAKERS[name]()
        col = match_mean(col, inside, MAP[name], strength)
        img = pe.finish(col)
        img.save(OUT / f"{name}.png")
        tiles.append(img.resize((SIZE * 3, SIZE * 3), Image.NEAREST))
        print(f"wrote {OUT / (name + '.png')} ({SIZE}x{SIZE}), mean {np.round(col[inside].mean(axis=0))}")
    sheet = Image.new("RGBA", (SIZE * 3 * 6, SIZE * 3 * ((len(tiles) + 5) // 6)), (16, 18, 26, 255))
    for i, t in enumerate(tiles):
        sheet.alpha_composite(t, ((i % 6) * SIZE * 3, (i // 6) * SIZE * 3))
    sheet.save(PREVIEW / "bodies_x3.png")


if __name__ == "__main__":
    main()
