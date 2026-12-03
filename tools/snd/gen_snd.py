"""gen_snd.py - makes every sound of the game from nothing (numpy, no samples from anywhere).

Usage: py -3 tools/snd/gen_snd.py      writes romfs/snd/*.wav (mono, 16 bit, 16 kHz, 44-byte header)

Same output every time (fixed seeds). tests/test_snd.c checks the files: no clipping, no click at
a loop seam or at either end, all effects about equally loud. The names are those of g_snd_defs
(source/core/snd_logic.c). The two loops are built round a circle, so their ends meet exactly.
"""
import wave
from pathlib import Path

import numpy as np

RATE = 16000
OUT = Path(__file__).resolve().parents[2] / "romfs" / "snd"
TAU = 2.0 * np.pi


def rng(seed):
    return np.random.default_rng(seed)


def t_of(sec):
    return np.arange(int(sec * RATE)) / RATE


def noise(n, seed, lo, hi, tilt=0.0):
    """Noise between lo and hi Hz that repeats exactly every n samples; tilt = dB per octave."""
    f = np.fft.rfftfreq(n, 1.0 / RATE)
    mag = np.where((f >= lo) & (f <= hi), 1.0, 0.0)
    mag *= np.power(np.maximum(f, 1.0) / max(lo, 1.0), tilt / 6.02)
    r = rng(seed)
    spec = mag * np.exp(1j * r.uniform(0, TAU, len(f))) * r.rayleigh(1.0, len(f))
    x = np.fft.irfft(spec, n)
    return x / np.max(np.abs(x))


def modes(t, parts):
    """Struck metal: (Hz, level, seconds to fade) sine parts."""
    return sum(a * np.sin(TAU * f * t) * np.exp(-t / d) for f, a, d in parts)


def ends(x, a=0.002, b=0.02):
    """Short fade at both ends: starts and stops at zero."""
    n, m = max(1, int(a * RATE)), max(1, int(b * RATE))
    x = x.copy()
    x[:n] *= np.linspace(0, 1, n)
    x[-m:] *= np.linspace(1, 0, m)
    return x


def loud(x):
    """RMS of the loudest 100 ms (the whole sound if it is shorter)."""
    n = min(len(x), RATE // 10)
    c = np.cumsum(np.concatenate([[0.0], x * x]))
    return float(np.sqrt(np.max(c[n:] - c[:-n]) / n))


def level(x, db):
    """Brings the loudest 100 ms to db (0 = full scale), soft-limited under 0.9."""
    want = 10 ** (db / 20)
    g = want / loud(x)
    for _ in range(12):
        y = 0.9 * np.tanh(x * g / 0.9)
        g *= want / loud(y)
    return 0.9 * np.tanh(x * g / 0.9)


def save(name, x):
    OUT.mkdir(parents=True, exist_ok=True)
    pcm = np.round(x * 32767).astype("<i2")
    with wave.open(str(OUT / f"{name}.wav"), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(pcm.tobytes())
    return 44 + len(pcm) * 2


# ---- short effects ---------------------------------------------------------
def tap():
    t = t_of(0.07)
    return modes(t, [(1250, 1.0, 0.012), (1880, 0.5, 0.008), (620, 0.4, 0.015)])


def stage():
    t = t_of(0.40)
    x = modes(t, [(172, 1.0, 0.09), (410, 0.7, 0.06), (735, 0.5, 0.05), (1190, 0.35, 0.035), (1930, 0.2, 0.02)])
    return x + 0.8 * noise(len(t), 11, 300, 5000, -3) * np.exp(-t / 0.018)


def decouple():
    t = t_of(0.45)
    x = 1.2 * noise(len(t), 21, 200, 7000, -2) * np.exp(-t / 0.03)
    x += 0.9 * np.sin(TAU * (90 * t + 60 * 0.04 * (1 - np.exp(-t / 0.04)))) * np.exp(-t / 0.08)
    return x + 0.22 * noise(len(t), 22, 1500, 6500) * np.exp(-t / 0.14)


def boom(sec, fade, seed, low):
    t = t_of(sec)
    x = 1.0 * noise(len(t), seed, low, 900, -4) * np.exp(-t / fade)
    x += 0.8 * noise(len(t), seed + 1, 300, 6000, -3) * np.exp(-t / (fade * 0.28))
    x += 0.9 * np.sin(TAU * (low * t + 90 * 0.06 * (1 - np.exp(-t / 0.06)))) * np.exp(-t / (fade * 0.6))
    return x * (1 - np.exp(-t / 0.003))


def chute():
    t = t_of(0.9)
    sw = np.exp(-((t - 0.16) / 0.09) ** 2) + 0.35 * np.exp(-np.maximum(t - 0.2, 0) / 0.18) * (t > 0.2)
    flap = 0.65 + 0.35 * np.sin(TAU * 17 * t)
    x = noise(len(t), 31, 350, 3200, -3) * sw * flap
    return x + 0.7 * np.sin(TAU * 130 * t) * np.exp(-np.abs(t - 0.24) / 0.035)


def splash():
    t = t_of(1.1)
    x = noise(len(t), 41, 500, 6500, -2) * np.exp(-t / 0.16) * (1 - np.exp(-t / 0.008))
    x += 0.6 * noise(len(t), 42, 140, 700, -3) * np.exp(-t / 0.22)
    r = rng(43)
    for _ in range(26):   # drops falling back
        s, f = r.uniform(0.18, 0.85), r.uniform(700, 2200)
        u = np.maximum(t - s, 0)
        x += 0.16 * (1 - s) * (t > s) * np.sin(TAU * (f * u + 1500 * u * u)) * np.exp(-u / 0.018)
    return x


def thud():
    t = t_of(0.40)
    x = np.sin(TAU * (105 * t + 70 * 0.03 * (1 - np.exp(-t / 0.03)))) * np.exp(-t / 0.09)
    x += 0.5 * np.sin(TAU * 235 * t) * np.exp(-t / 0.05)
    return x + 0.8 * noise(len(t), 51, 150, 1800, -4) * np.exp(-t / 0.035)


def dock():
    t = t_of(0.55)
    x = np.zeros(len(t))
    for s, k, f in ((0.0, 0.7, 1.0), (0.16, 1.0, 0.82)):
        u = np.maximum(t - s, 0)
        hit = modes(u, [(260 * f, 1.0, 0.07), (520 * f, 0.6, 0.05), (910 * f, 0.45, 0.04), (1480 * f, 0.3, 0.03)])
        x += k * (t >= s) * (hit + 0.5 * noise(len(t), 61, 600, 4500, -3) * np.exp(-u / 0.012))
    return x


def beep():
    t = t_of(0.34)
    env = np.zeros(len(t))
    for s in (0.0, 0.18):
        u = t - s
        env += np.clip(u / 0.008, 0, 1) * np.clip((0.13 - u) / 0.02, 0, 1) * (u >= 0)
    return env * (np.sin(TAU * 1040 * t) + 0.25 * np.sin(TAU * 2080 * t))


# ---- loops -----------------------------------------------------------------
def engine():
    n = 3 * RATE
    t = np.arange(n) / RATE
    x = noise(n, 71, 70, 420, -4) * 1.0 + noise(n, 72, 250, 2400, -5) * 0.8
    wob = 1 + 0.10 * np.sin(TAU * 11 * t) + 0.07 * np.sin(TAU * 19 * t + 1.0) + 0.05 * np.sin(TAU * 2 * t)
    return x * wob   # whole numbers of turns in 3 s: the ends meet


def hz(midi):
    return 440.0 * 2 ** ((midi - 69) / 12)


def put(buf, at, x):
    """Adds x at sample `at`, round the circle."""
    idx = (at + np.arange(len(x))) % len(buf)
    np.add.at(buf, idx, x)


def pad(freq, sec, seed):
    t = t_of(sec + 1.6)
    up = np.clip(t / 1.4, 0, 1)
    dn = np.clip((sec + 1.6 - t) / 1.6, 0, 1)
    env = np.sin(up * np.pi / 2) ** 2 * np.sin(dn * np.pi / 2) ** 2
    r = rng(seed)
    x = np.zeros(len(t))
    for det in (-0.0017, 0.0, 0.0021):
        f, p = freq * (1 + det), r.uniform(0, TAU)
        for k, a in ((1, 1.0), (2, 0.35), (3, 0.16), (4, 0.06)):
            x += a * np.sin(TAU * f * k * t + p * k)
    return x * env


def pluck(freq):
    t = t_of(2.2)
    x = np.sin(TAU * freq * t + 1.1 * np.exp(-t / 0.10) * np.sin(TAU * 2 * freq * t))
    return ends(x * np.exp(-t / 0.55), 0.004, 0.2)


BAR = 3.2   # s; 16 bars = 51.2 s
CHORDS = [   # bass, pad notes, plucked notes (MIDI)
    (45, (57, 64, 67, 71), (76, 71, 79, 74)),
    (41, (57, 60, 64, 67), (72, 76, 67, 79)),
    (48, (55, 60, 64, 71), (76, 79, 74, 71)),
    (43, (55, 59, 62, 69), (74, 71, 69, 78)),
    (45, (57, 60, 64, 71), (76, 83, 79, 74)),
    (50, (57, 62, 65, 69), (77, 74, 81, 76)),
    (41, (53, 60, 64, 67), (72, 79, 76, 71)),
    (43, (55, 59, 62, 67), (74, 79, 71, 69)),
]


def music():
    n = int(16 * BAR * RATE)
    buf = np.zeros(n)
    r = rng(81)
    for bar in range(16):
        bass, pads, tune = CHORDS[bar % 8]
        at = int(bar * BAR * RATE)
        for k, m in enumerate(pads):
            put(buf, at, 0.055 * pad(hz(m), BAR, 100 + bar * 8 + k))
        put(buf, at, 0.09 * pad(hz(bass), BAR, 900 + bar))
        beats = (0.0, 0.75, 1.5, 2.25) if bar < 8 else (0.5, 1.0, 2.0, 2.75)   # second half: later notes
        for k, (b, m) in enumerate(zip(beats, tune)):
            if bar % 4 == 3 and k == 3:
                continue   # a rest at the end of every fourth bar
            put(buf, at + int(b / 3.2 * BAR * RATE), r.uniform(0.07, 0.11) * pluck(hz(m)))
    # soft room: three echoes and a fading tail, round the circle
    tail = t_of(1.8)
    ir = rng(82).normal(0, 1, len(tail)) * np.exp(-tail / 0.45)
    ir = np.convolve(ir, np.ones(6) / 6, "same")
    ir /= np.sqrt(np.sum(ir * ir))
    wet = np.fft.irfft(np.fft.rfft(buf) * np.fft.rfft(ir, n), n)
    for d, a in ((0.4, 0.22), (0.8, 0.12), (1.2, 0.06)):
        buf = buf + a * np.roll(buf, int(d * RATE))
    return buf + 0.35 * wet


def main():
    total = 0
    fx = {"tap": tap(), "stage": stage(), "decouple": decouple(), "boom_small": boom(1.0, 0.26, 91, 85),
          "boom_big": boom(2.2, 0.62, 95, 58), "chute": chute(), "splash": splash(), "thud": thud(),
          "dock": dock(), "beep": beep()}
    for name, x in fx.items():
        total += save(name, ends(level(x, -18.0 if name == "tap" else -13.0)))
    for name, x, db in (("engine", engine(), -14.0), ("music", music(), -17.0)):
        total += save(name, level(x, db))   # no fades: a loop must not dip where it joins
    for p in sorted(OUT.glob("*.wav")):
        with wave.open(str(p)) as w:
            x = np.frombuffer(w.readframes(w.getnframes()), "<i2") / 32768
        print(f"{p.name:16s} {len(x) / RATE:6.2f} s  peak {np.max(np.abs(x)):.3f}  loudest {20 * np.log10(loud(x)):6.1f} dB"
              f"  all {10 * np.log10(np.mean(x * x)):6.1f} dB  seam {abs(x[0] - x[-1]):.4f} (worst step {np.max(np.abs(np.diff(x))):.4f})")
    print(f"total {total} bytes")


if __name__ == "__main__":
    main()
