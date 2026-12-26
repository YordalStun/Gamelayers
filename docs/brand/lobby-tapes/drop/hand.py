"""The person holding the camera.

What they mean to do comes first (watch the floor, notice the tape, lean in twice, look up, then stand up). That goes through a body:
arms with weight that lag, go a touch too far and come back; eyes that lead and legs that follow; breath, small corrections and a
tremor that gets worse while moving. path(k) gives x y z yaw pitch roll in picture k; shake(k) is only the unintended part.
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
    g = np.random.default_rng(seed); n = 4 * N; f = np.fft.rfftfreq(n, 1 / R8); s = np.where((f > lo) & (f < hi), np.maximum(f, .05) ** -.9, 0) * np.exp(2j * np.pi * g.random(len(f))); x = np.fft.irfft(s, n)[:N]; return x / x.std()


def after(t0, hz, dec): u = np.clip(TT - t0, 0, None); return np.where(TT > t0, np.sin(2 * np.pi * hz * u) * np.exp(-u / dec), 0)
def build(land, floor, down, walk):
    """walk: the walk's own camera for each picture from WALK on (x y z yaw pitch)."""
    s = 1 / 30; tn, th = REACT * s, HOLD * s
    # ---- what they mean to do ----
    seen = move(tn, .34, .85); lean = .55 * move(tn + .62, 1.0, .8) + .45 * move(tn + 2.05, 1.15, .8)
    look = move(th, 1.45, .82); rise = move(th + .20, 1.75, .78); dip = np.exp(-((TT - th - .14) / .13) ** 2)      # the knees give a little before they push
    dist = FAR + (NEAR - FAR) * lean; pit = down + 2.5 + 9. * (1 - seen) + 1.2 * lean; yaw = -2. + 2.4 * (1 - seen) - .9 * lean
    a = math.radians(-down) + math.radians(4) * lean; low = np.stack([land[0] + .012 * lean - .006, land[1] - dist * np.cos(a), floor + .008 + dist * np.sin(a) - .015 * (1 - seen)], 1)
    k = np.clip(TT * 30, 0, None); W = np.stack([np.interp(np.maximum(k - WALK, 0), np.arange(len(walk)), walk[:, i]) for i in range(5)], 1)
    side = .040 * np.sin(np.pi * rise) - .012 * np.sin(2 * np.pi * rise); P = low + (W[:, :3] - low) * rise[:, None]; P[:, 0] += side; P[:, 1] += .030 * np.sin(np.pi * rise); P[:, 2] -= .013 * dip
    yaw = yaw + (W[:, 3] - yaw) * look + 1.5 * np.sin(np.pi * look); pit = pit + (W[:, 4] - pit) * look; rol = -.7 + .5 * lean + (.7 - .5 * lean) * look + 1.9 * np.sin(np.pi * rise) * np.cos(np.pi * rise * .8)
    # ---- through a body: only the difference with the walk's camera, so it meets that exactly ----
    e = np.clip((LEVEL * s + .12 - TT) / .55, 0, 1); e = e * e * (3 - 2 * e); Q = np.stack([body(P[:, i] - W[:, i], 1.9, .78) for i in range(3)] + [body(yaw - W[:, 3], 2.5, .62), body(pit - W[:, 4], 2.7, .60), body(rol, 1.7, .6)], 1) * e[:, None]
    # ---- what they don't mean to do ----
    v = np.abs(np.gradient(rise)) + .8 * np.abs(np.gradient(look)); v = body(v / v.max(), 2., 1.); calm = 1 - move(LEVEL * s - .35, 1.9)      # by then the steady walk has taken over
    size = (1 + 1.7 * v) * calm; S = np.zeros((N, 6))
    for i, (dr, ha, tr) in enumerate(((.0026, .00085, .00010), (.0022, .00070, .00008), (.0024, .00095, .00012), (.30, .125, .022), (.27, .135, .026), (.22, .10, .015))): S[:, i] = (dr * wander(10 + i, .12, .7) + ha * wander(30 + i, .9, 3.2) + tr * wander(50 + i, 6, 10.5)) * size
    b = np.sin(2 * np.pi * .27 * TT + .6) * calm; S[:, 2] += .0016 * b; S[:, 4] += .10 * b                              # breath
    j = after(HIT * s + .13, 3.1, .13); S[:, 4] += .55 * j; S[:, 2] += .0024 * j; S[:, 3] -= .22 * j                    # a small start when it lands
    f = after(th + 1.62, 2.6, .17) * calm; S[:, 2] += .0075 * f; S[:, 4] += .35 * f                                    # weight comes down on both feet
    out = np.concatenate([W, np.zeros((N, 1))], 1) + Q + S
    at = lambda A: lambda q: np.array([np.interp(q / 30, TT, A[:, i]) for i in range(6)])
    return at(out), at(S)
