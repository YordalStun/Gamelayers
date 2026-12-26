"""The opening's sound: the forest as it already sounds, a tape landing in leaves, then the walk's own sound. All real recordings (CC0).

  python3 sound.py <recordings folder> <setup-forest.wav> <setup-leg1.wav> <out.wav> <seconds> [<when a card is clicked>]
"""
import sys
import numpy as np
from scipy import signal
from timing import *
from scipy.io import wavfile
SR = 48000; REC, BED, LEG, OUT, L = sys.argv[1:5] + [float(sys.argv[5])]; N = int(L * SR); y = np.zeros((2, N))
def rd(f): sr, x = wavfile.read(f); x = x.astype(float) / (32768 if x.dtype == np.int16 else 1); return x.T if x.ndim == 2 else np.stack([x, x])
def filt(x, lo, hi): return signal.sosfiltfilt(signal.butter(2, [lo, hi], "bp", fs=SR, output="sos"), x, axis=-1)
def cut(rec, at, d, lo, hi, slow=1.):
    x = rd(f"{REC}/{rec}.wav"); i = int((at - .05) * SR); x = filt(x[:, max(i, 0):i + int((d + .3) * SR)], lo, hi); a = np.abs(x[:, :int(.12 * SR)]).max(0); on = max(int(np.argmax(a > a.max() * .3)) - 200, 0)
    x = x[:, on:on + int(d * SR)]; n = x.shape[1]; x = x * np.minimum(np.arange(n) / 150, 1) * np.clip((n - np.arange(n)) / (.6 * n), 0, 1) ** 1.6; x = signal.resample(x, int(n * slow), axis=1); return x / np.abs(x).max()
def put(x, t, g, pan=0.):
    i = int(t * SR); n = min(x.shape[1], N - i); y[:, i:i + n] += x[:, :n] * g * np.array([[1 - max(pan, 0)], [1 + min(pan, 0)]])
bed = rd(BED)[:, :N]; y[:, :bed.shape[1]] += bed * .9
leg = rd(LEG); CLICK = float(sys.argv[6]) if len(sys.argv) > 6 else HOLD / 30; put(leg, CLICK + (WALK - HOLD) / 30 - .5, .9)
A, C, Z = HIT / 30, HIT / 30 + .40, HIT / 30 + .55         # first hit, second, comes to rest (fall.py)
# moss: a soft low thud, some plastic, only a breath of leaves
put(cut("0137", 1.91, .30, 60, 900, 1.3), A, .42); put(cut("0137", 5.52, .34, 200, 4200), A, .13, .1); put(cut("0630", 2.76, .13, 180, 3800, 1.3), A, .24, .1); put(cut("2689", .11, .18, 220, 4200), A + .004, .16, .1)
put(cut("0137", 1.91, .22, 70, 1000, 1.15), C, .20); put(cut("0630", 4.44, .11, 220, 3800, 1.25), C, .15); put(cut("2689", 1.45, .15, 260, 4200), C + .01, .12)
put(cut("0137", 28.55, .5, 200, 4500), Z, .07, -.05)
t = np.arange(N) / SR; y *= np.clip(t / .5, 0, 1) * np.clip((L - t) / .5, 0, 1); y *= .8 / max(np.abs(y).max(), .8); wavfile.write(OUT, SR, (y.T * 32767).astype(np.int16))
