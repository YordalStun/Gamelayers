# Deep Sea's crew page, the third one. The first had a blur of bubbles that sounded like static, the second a chord that never stopped and
# hummed like an electric heater. So nothing here goes on all the time: round bubbles, a whale far away, and silence in between.
#   deep_sea_crew.py <crew.m4a>
import subprocess, sys
import numpy as np
SR = 48000; LEN = 30; MELT = 1.2       # the app melts the last second into the first
n = LEN * SR; r = np.random.default_rng(12); out = np.zeros((2, n))
def put(y, at, p):                     # it goes round: what's still sounding at the end goes on at the start
    a = (np.clip(p, -1, 1) + 1) * np.pi / 4; i = (int(at * SR) + np.arange(len(y))) % n
    out[0][i] += y * np.cos(a); out[1][i] += y * np.sin(a)
def bubble(at, f, gain, p):
    m = int(.42 * SR); u = np.arange(m) / SR; e = np.sin(np.pi / 2 * np.clip(u / .025, 0, 1)) ** 2 * np.exp(-u / .07) * np.cos(np.pi / 2 * u / .42) ** 2
    y = np.sin(2 * np.pi * (f * u + f * 1.1 * u * u / 2)) * e * gain
    for k in range(5): put(y * .4 ** k, at + k * .29, p * (-1) ** k * (1 - .12 * k))
def whale(at, notes, gain, p):
    for f0, f1, d in notes:
        m = int(d * SR); u = np.linspace(0, 1, m); f = f0 * (f1 / f0) ** (u ** 1.3) * (1 + .01 * np.sin(2 * np.pi * 4.4 * u * d) * u); w = 2 * np.pi * np.cumsum(f) / SR
        y = (np.sin(w) + .22 * np.sin(2 * w) + .06 * np.sin(3 * w)) * np.sin(np.pi * u ** .8) ** 2 * gain
        for k in range(7): put(y * .5 ** k, at + k * .43, p * (-1) ** k * (1 - .1 * k))
        at += d + .5
at = .8
while at < LEN - .8:                   # one to four in a row, then nothing for a while
    f = r.uniform(300, 620); p = r.uniform(-.7, .7); g = r.uniform(.45, 1)
    for k in range(r.integers(1, 5)): bubble(at, f * r.uniform(.85, 1.25), g * r.uniform(.6, 1), p + r.uniform(-.2, .2)); at += r.uniform(.13, .3)
    at += r.uniform(1.4, 3.6)
out *= 10 ** (-27 / 20) / np.abs(out).max(); bub = out.copy(); out[:] = 0
whale(6.2, ((230, 340, 1.9), (330, 250, 1.6)), 1, -.5); whale(20.5, ((290, 380, 1.5), (370, 240, 2.4)), .8, .5)
x = bub + out / np.abs(out).max() * 10 ** (-33 / 20)
x = np.concatenate([x, x[:, :int(MELT * SR)]], 1).T.astype(np.float32)
subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', 'f32le', '-ar', str(SR), '-ac', '2', '-i', '-', '-c:a', 'aac', '-b:a', '128k', '-movflags', '+faststart', sys.argv[1]], input=x.tobytes(), check=True)
