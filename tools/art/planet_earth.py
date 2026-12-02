"""planet_earth.py - the Earth disc texture for the map / far views (gfx/planets.t3s).

  gfx/planets/earth.png  game-made pixel art: oceans, continents, deserts, forests,
                         ice caps and clouds from this script's own seeded noise.

SIZE x SIZE RGBA, the disc fills the square (texels whose centre lies inside it),
transparent outside. Unlit: the game draws the soft rim shadow on top at run time.
The game samples it nearest-neighbour, so each texel shows as a chunky pixel.

Run (from the repo root):
  py -3 -I tools/art/planet_earth.py
-I keeps the current/script directory off sys.path; Pillow + numpy come from the user site.
"""
import site
from pathlib import Path

site.addsitedir(site.getusersitepackages())   # -I drops the user site; Pillow/numpy live there

import numpy as np                     # noqa: E402
from PIL import Image                  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "gfx/planets"
PREVIEW = ROOT / "build/pl_art"
SIZE = 64          # texels across the disc
LON0 = 12.0        # view centre (deg): Africa + Europe face the viewer
LAT0 = 18.0        # tilted a little so the north cap shows


def disc_coords(n, ss):
    """Sample positions (u, v in -1..1, v up) of an n x n grid with ss x ss supersamples."""
    k = (np.arange(n * ss) + 0.5) / (n * ss) * 2.0 - 1.0
    u, v = np.meshgrid(k, -k)
    return u, v


def ortho_latlon(u, v):
    """Orthographic view centred on (LAT0, LON0): lat/lon in degrees, mask = on the globe."""
    r2 = u * u + v * v
    inside = r2 <= 1.0
    z = np.sqrt(np.clip(1.0 - r2, 0.0, 1.0))
    p0 = np.radians(LAT0)
    lat = np.degrees(np.arcsin(np.clip(v * np.cos(p0) + z * np.sin(p0), -1.0, 1.0)))
    lon = LON0 + np.degrees(np.arctan2(u, z * np.cos(p0) - v * np.sin(p0)))
    lon = (lon + 180.0) % 360.0 - 180.0
    return lat, lon, inside


def texel_mask(n):
    """Texels whose centre lies inside the disc (crisp pixel edge, no partial alpha)."""
    u, v = disc_coords(n, 1)
    return (u * u + v * v) <= 1.0


def value_noise(lat, lon, freq, seed):
    """Smooth lattice noise on the sphere (3D value noise of the unit vector), 0..1."""
    rng = np.random.default_rng(seed)
    g = 64
    table = rng.random((g, g, g)).astype(np.float32)
    la, lo = np.radians(lat), np.radians(lon)
    p = np.stack([np.cos(la) * np.cos(lo), np.cos(la) * np.sin(lo), np.sin(la)], -1) * freq + 17.3
    i = np.floor(p).astype(int)
    f = p - i
    f = f * f * (3.0 - 2.0 * f)
    out = 0.0
    for dx in (0, 1):
        for dy in (0, 1):
            for dz in (0, 1):
                wgt = ((f[..., 0] if dx else 1 - f[..., 0]) * (f[..., 1] if dy else 1 - f[..., 1])
                       * (f[..., 2] if dz else 1 - f[..., 2]))
                out = out + wgt * table[(i[..., 0] + dx) % g, (i[..., 1] + dy) % g, (i[..., 2] + dz) % g]
    return out


def fbm(lat, lon, freq, seed, octaves=4):
    tot, amp, norm = 0.0, 1.0, 0.0
    for o in range(octaves):
        tot = tot + amp * value_noise(lat, lon, freq * (2 ** o), seed + o)
        norm += amp
        amp *= 0.5
    return tot / norm


PAL_B = {
    "deep": (22, 52, 120), "ocean": (34, 78, 158), "shallow": (58, 120, 190),
    "grass": (70, 140, 60), "forest": (40, 100, 48), "desert": (204, 176, 104),
    "hills": (120, 112, 76), "ice": (236, 242, 248), "cloud": (250, 252, 255),
}


def clean(mask, passes=2):
    """Pixel-art cleanup: drop lone texels and fill lone holes (3x3 majority)."""
    m = mask.copy()
    for _ in range(passes):
        p = np.pad(m, 1, mode="edge").astype(np.int32)
        nb = sum(p[1 + dy:1 + dy + m.shape[0], 1 + dx:1 + dx + m.shape[1]]
                 for dy in (-1, 0, 1) for dx in (-1, 0, 1)) - m
        m = np.where(m, nb >= 3, nb >= 6)
    return m


def version_b():
    u, v = disc_coords(SIZE, 1)            # one sample per texel: crisp pixel art
    lat, lon, inside = ortho_latlon(u, v)
    land = fbm(lat, lon, 1.15, 101, 4)
    detail = fbm(lat, lon, 4.0, 303, 3)
    cloud = fbm(lat * 2.2, lon, 2.4, 707, 3)
    alat = np.abs(lat)
    sea = float(np.quantile(land[inside], 0.64))   # ~36 % of the face is land
    cl = float(np.quantile(cloud[inside], 0.88))     # ~12 % cloud
    out = np.zeros(lat.shape + (3,), np.float32)

    def put(mask, name):
        out[mask] = PAL_B[name]

    is_land = clean(land > sea)
    shallow = clean(land > sea - 0.025) & ~is_land
    put(np.ones_like(land, bool), "deep")
    put(clean(land > sea - 0.06), "ocean")
    put(shallow, "shallow")
    put(is_land, "grass")
    put(is_land & clean(detail > 0.53), "forest")
    # Deserts in the dry belts (~12-36 deg), hills where the land is highest.
    put(is_land & clean((alat > 12) & (alat < 36) & (detail < 0.54)), "desert")
    put(is_land & clean(land > sea + 0.07), "hills")
    # Ice caps: ragged edge from the detail noise.
    put(clean(alat + (detail - 0.5) * 16.0 > 70.0), "ice")
    # Cloud streaks: squashed in latitude so they run east-west, sparse.
    put(clean((cloud > cl) & (alat < 78)), "cloud")
    return finish(out)


def finish(col):
    a = texel_mask(SIZE)
    rgba = np.zeros((SIZE, SIZE, 4), np.uint8)
    rgba[..., :3] = np.clip(np.rint(col), 0, 255).astype(np.uint8)
    rgba[..., 3] = np.where(a, 255, 0)
    rgba[~a, :3] = 0
    return Image.fromarray(rgba, "RGBA")


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    PREVIEW.mkdir(parents=True, exist_ok=True)
    img = version_b()
    img.save(OUT / "earth.png")
    img.resize((SIZE * 4, SIZE * 4), Image.NEAREST).save(PREVIEW / "earth_x4.png")
    print(f"wrote {OUT / 'earth.png'} ({SIZE}x{SIZE})")


if __name__ == "__main__":
    main()
