"""Lobby Tapes sound effects, synthesised from scratch (no samples, nothing to license).

  python3 sounds.py <output folder>      writes single effects plus one mixed track per animation
"""
import os, sys, wave
import numpy as np

SR = 48000
rng = np.random.default_rng(7)
T = lambda d: np.arange(int(d * SR)) / SR


def band(x, lo, hi):
    s = np.fft.rfft(x); f = np.fft.rfftfreq(len(x), 1 / SR)
    s *= 1 / (1 + (lo / np.maximum(f, 1)) ** 4) / (1 + (f / hi) ** 4)
    return np.fft.irfft(s, len(x))


def noise(d, lo, hi):
    n = band(rng.standard_normal(int(d * SR)), lo, hi); return n / np.abs(n).max()


def click(pitch=1.0, d=.05):
    t = T(d); return (noise(d, 1500 * pitch, 7000) * np.exp(-t * 260) + .5 * np.sin(2 * np.pi * 1900 * pitch * t) * np.exp(-t * 180)) * .6


def clunk(weight=1.0):
    """Plastic shell landing: low knock, hollow body, then a small rattle."""
    d = .32; t = T(d)
    x = .9 * np.sin(2 * np.pi * (95 * t + 5 * (1 - np.exp(-t * 40)))) * np.exp(-t * 26)
    for f, a, k in ((410, .35, 48), (760, .25, 60), (1330, .16, 75)): x += a * np.sin(2 * np.pi * f * t) * np.exp(-t * k)
    x += .5 * noise(d, 400, 5000) * np.exp(-t * 85)
    for at, a in ((.055, .16), (.083, .1), (.105, .06)):
        c = click(1.3) * a; i = int(at * SR); x[i:i + len(c)] += c
    return x * weight * .8


def whoosh(d=.45, lo=300, hi=2600):
    t = T(d); u = t / d; env = np.sin(np.pi * u ** .8) ** 2
    return (noise(d, lo, hi * .45) * (1 - u) + noise(d, lo * 2, hi) * u) * env * .45


def whir(d):
    """Reels turning: motor hum, tape hiss and a soft tick for each hub tooth."""
    t = T(d); x = .05 * np.sin(2 * np.pi * 120 * t) + .025 * np.sin(2 * np.pi * 240 * t) + .035 * noise(d, 2500, 9000)
    for at in np.arange(0, d - .06, .2):
        c = click(.8) * .12; i = int(at * SR); x[i:i + len(c)] += c
    return x


def button(i):
    x = click([1.0, 1.15, .9, 1.3][i], .12); t = T(.12)
    return x + .22 * np.sign(np.sin(2 * np.pi * [659, 784, 523, 988][i] * t)) * np.exp(-t * 32)


def kick():
    t = T(.22); return .8 * np.sin(2 * np.pi * (52 * t + 6 * (1 - np.exp(-t * 32)))) * np.exp(-t * 15)


def pluck(f, d=.2):
    t = T(d); return .2 * (np.sin(2 * np.pi * f * t) + .4 * np.sin(4 * np.pi * f * t)) * np.exp(-t * 14)


def mix(d, parts):
    """parts: (start in seconds, sound). Tails wrap round so looping tracks stay seamless."""
    n = round(d * SR); x = np.zeros(n)
    for at, s in parts: np.add.at(x, (int(at * SR) + np.arange(len(s))) % n, s)
    return x


def save(path, x):
    x = np.tanh(x * 1.1); x = x / max(np.abs(x).max(), 1e-6) * min(.8, np.abs(x).max())
    with wave.open(path, "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR); w.writeframes((x * 32767).astype("<i2").tobytes())


if __name__ == "__main__":
    out = sys.argv[1]; os.makedirs(out, exist_ok=True)
    F = lambda f, fps=24: f / fps
    save(f"{out}/clunk.wav", clunk()); save(f"{out}/whoosh.wav", whoosh()); save(f"{out}/button.wav", button(0))
    save(f"{out}/reel-whir.wav", mix(2, [(0, whir(2) * 3)]))
    save(f"{out}/render-done.wav", mix(1.1, [(0, clunk(.7)), (.14, pluck(523, .5) * 2), (.26, pluck(659, .5) * 2), (.38, pluck(988, .7) * 2.4)]))
    # Times below are the hit frames in tape3d.py
    save(f"{out}/anim-drop.wav", mix(F(42), [(0, whoosh(.4)), (F(9), clunk(1)), (F(17), clunk(.5)), (F(22), clunk(.2)), (F(33), whoosh(.36, 500, 4000))]))
    beat = []
    for bar, root in enumerate((131, 156, 175, 117)):
        o = bar * 1.0
        beat += [(o, kick()), (o + .5, kick()), (o + .25, click(.9) * .7), (o + .75, click(.9) * .7)]
        beat += [(o + s * .125, pluck(root * m)) for s, m in ((0, 1), (1, 2), (3, 3), (4, 2), (6, 3), (7, 4))]
    save(f"{out}/anim-bop.wav", mix(4, beat))
    save(f"{out}/anim-flip.wav", mix(F(44), [(F(2), whoosh(.55)), (F(16), clunk(.8)), (F(24), whoosh(.55)), (F(38), clunk(.8))]))
    hits = {0: [2, 14], 1: [5, 17, 26], 2: [8, 20, 26], 3: [11, 23]}
    save(f"{out}/anim-mash.wav", mix(F(32, 16), [(F(f, 16), button(i) * .8) for i, fs in hits.items() for f in fs] + [(F(k * 4, 16), click(.5) * .35) for k in range(8)]))
