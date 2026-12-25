# Deep Sea's crew page, the second one: the first had a blur of bubbles and an echo made of noise that sounded like static, on tones so deep
# that small speakers buzz. This is all smooth tones: a warm chord that breathes, and now and then one round bubble with a clean echo.
#   deep_sea_crew.py <crew.m4a>
import subprocess, sys
import numpy as np
SR = 48000; LEN = 30; MELT = 1.2       # the app melts the last second into the first
n = LEN * SR; t = np.arange(n) / SR; r = np.random.default_rng(12)
out = np.zeros((2, n))
def pan(x, p): a = (p + 1) * np.pi / 4; return np.stack([x * np.cos(a), x * np.sin(a)])
# Everything goes round in exactly 30 seconds, so there's no seam to hear.
def whole(f): return round(f * LEN) / LEN
def swell(): return .5 + .32 * np.sin(2 * np.pi * t * r.integers(2, 4) / LEN + r.uniform(0, 6.3)) + .16 * np.sin(2 * np.pi * t * 5 / LEN + r.uniform(0, 6.3))
for f, a in ((98., 1.), (146.8, .75), (196., .5), (246.9, .3), (293.7, .2)):
    for side in (-1, 1): out += pan(np.sin(2 * np.pi * whole(f + side * .07) * t + r.uniform(0, 6.3)) * swell() * a, .55 * side)
out /= np.sqrt((out ** 2).mean())
bub = np.zeros((2, n))
def drop(at, f, gain, p):
    m = int(.42 * SR); u = np.arange(m) / SR; on = np.sin(np.pi / 2 * np.clip(u / .03, 0, 1)) ** 2; off = np.exp(-u / .075) * np.cos(np.pi / 2 * u / .42) ** 2
    y = np.sin(2 * np.pi * (f * u + f * .9 * u * u / 2)) * on * off * gain; i = (int(at * SR) + np.arange(m)) % n
    s = pan(y, p); bub[0][i] += s[0]; bub[1][i] += s[1]
at = 1.4
while at < LEN - 1:
    f = r.uniform(230, 430); p = r.uniform(-.6, .6); g = r.uniform(.5, 1)
    for k in range(r.integers(1, 3)):
        for e in range(5): drop(at + k * .23 + e * .31, f * (1 + .16 * k), g * .42 ** e, p * (-1) ** e * (1 - .1 * e))
    at += r.uniform(2.6, 5.2)
x = out * 10 ** (-37.5 / 20) + bub / np.abs(bub).max() * 10 ** (-29 / 20)
x = np.concatenate([x, x[:, :int(MELT * SR)]], 1).T.astype(np.float32)
subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'f32le', '-ar', str(SR), '-ac', '2', '-i', '-', '-c:a', 'aac', '-b:a', '128k', '-movflags', '+faststart', sys.argv[1]], input=x.tobytes(), check=True)
