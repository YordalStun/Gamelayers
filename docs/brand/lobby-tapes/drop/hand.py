"""The person holding the camera.

While the tape is in the picture it's a hand: it notices the tape late, goes a touch too far and comes back, breathes, trembles a
little, and moves in once, slowly. Before the pan up starts the hand has come to rest, and from there everything is steady and smooth.
path(k) gives x y z yaw pitch roll in picture k; shake(k) is only the unintended part.
"""
import math
import numpy as np
from timing import *
R8 = 240; TT = np.arange(0, (LEVEL + 90) / 30, 1 / R8); N = len(TT)
jerk = lambda x: (lambda q: q ** 3 * (q * (6 * q - 15) + 10))(np.clip(x, 0, 1))      # how a hand gets from one place to another
move = lambda t0, d, lean=1.: jerk(np.clip((TT - t0) / d, 0, 1) ** lean)              # lean < 1: quick to start, slow to finish


def body(x, hz, z):                               # something with weight on a spring, following x
    w = 2 * math.pi * hz; o = np.empty(N); p, v = x[0], 0.
    for i in range(N): v += (w * w * (x[i] - p) - 2 * z * w * v) / R8; p += v / R8; o[i] = p
    return o


def wander(seed, lo, hi):                         # aimless movement between two speeds (in Hz), size 1
    g = np.random.default_rng(seed); n = 60 * R8; f = np.fft.rfftfreq(n, 1 / R8); s = np.where((f > lo) & (f < hi), np.maximum(f, .05) ** -.9, 0) * np.exp(2j * np.pi * g.random(len(f))); x = np.fft.irfft(s, n)[:N]; return x / x.std()


def after(t0, hz, dec): u = np.clip(TT - t0, 0, None); return np.where(TT > t0, np.sin(2 * np.pi * hz * u) * np.exp(-u / dec), 0)
def smooth(x, sec): n = int(sec * R8 * 3); w = np.exp(-.5 * (np.arange(-n, n + 1) / (sec * R8)) ** 2); return np.convolve(np.pad(x, n, mode="edge"), w / w.sum(), "valid")


def build(land, floor, down, walk):
    """walk: the walk's own camera for each picture from WALK on (x y z yaw pitch)."""
    s = 1 / 30; tn, th = REACT * s, HOLD * s
    # ---- on the tape: notice it (a touch too far, and back), then one slow move in. It ends with the tape in the upper part, where the logo
    # used to be: the title and the two cards go below it ----
    seen = move(tn, .34, .85); lean = move(PUSH[0] * s, (PUSH[1] - PUSH[0]) * s)
    dist = FAR + (NEAR - FAR) * lean; pit = down + 2.5 + 9. * (1 - seen) - 18.4 * lean; yaw = -2. + 2.4 * (1 - seen) - .9 * lean; rol = -.6 + .3 * lean
    a = math.radians(-down) + math.radians(4) * lean; low = np.stack([land[0] + .012 * lean - .006, land[1] - dist * np.cos(a), floor + .008 + dist * np.sin(a) - .015 * (1 - seen)], 1)
    H = np.stack([body(low[:, i], 2.4, .9) for i in range(3)] + [body(yaw, 2.5, .64), body(pit, 2.7, .62), body(rol, 1.7, .8)], 1)
    # ---- the pan up: smooth, one movement. The look leads by a breath, and it runs straight into the walk ----
    k = np.clip(TT * 30, 0, None); W = np.stack([np.interp(np.maximum(k - WALK, 0), np.arange(len(walk)), walk[:, i]) for i in range(5)] + [np.zeros(N)], 1); W[:, :5] = np.stack([smooth(W[:, i], .035) for i in range(5)], 1)
    span = LEVEL * s - th; look = move(th, span * .94); rise = move(th + .06 * span, span * .94); out = H.copy()
    for i in range(6): out[:, i] += (W[:, i] - H[:, i]) * (rise if i < 3 else look)
    # ---- what they don't mean to do ----
    calm = 1 - move(th - 1.0, 1.0); size = calm; S = np.zeros((N, 6))      # the hand comes to rest before the pan: that part is steady, like the walk
    for i, (dr, ha, tr) in enumerate(((.0026, .00085, .00010), (.0022, .00070, .00008), (.0024, .00095, .00012), (.30, .125, .022), (.27, .135, .026), (.22, .10, .015))): S[:, i] = (dr * wander(10 + i, .12, .7) + ha * wander(30 + i, .9, 3.2) + tr * wander(50 + i, 6, 10.5)) * size
    b = np.sin(2 * np.pi * .27 * TT + .6) * calm; S[:, 2] += .0016 * b; S[:, 4] += .10 * b                              # breath
    j = after(HIT * s + .13, 3.1, .13); S[:, 4] += .55 * j; S[:, 2] += .0024 * j; S[:, 3] -= .22 * j                    # a small start when it lands
    out = out + S
    at = lambda A: lambda q: np.array([np.interp(q / 30, TT, A[:, i]) for i in range(6)])
    return at(out), at(S)
