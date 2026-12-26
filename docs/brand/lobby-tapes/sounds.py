"""Lobby Tapes sounds in three styles, each timed to the hit frames in tape3d.py.

  python3 sounds.py <folder with the recordings> <output folder>

deck  real cassette deck and tape recordings (BigSoundBank, CC0): buttons, clunks, the tape going in
glow  the family of the start sound that was picked ("clean and modern"), made with the same instruments (synth.py)
keys  a soft electric piano with a little tape wobble

Each style has: drop, bop, flip, mash (the animations), reels (loop for the render screen) and done (render finished).
No noise layers are used in glow and keys, so there is no hiss.
"""
import os, re, subprocess, sys, wave
import numpy as np
from scipy import signal
from scipy.io import wavfile
from synth import *

REC, OUT = sys.argv[1], sys.argv[2]
hz = lambda s: 440 * 2 ** (({'C': 0, 'D': 2, 'E': 4, 'F': 5, 'F#': 6, 'G': 7, 'G#': 8, 'A': 9, 'B': 11, 'C#': 1, 'D#': 3}[s[:-1]] + 12 * (int(s[-1]) + 1) - 69) / 12)
F24 = lambda f: f / 24
MASH = [(2, 0), (5, 1), (8, 2), (11, 3), (14, 0), (17, 1), (20, 2), (23, 3), (26, 1), (26, 2)]     # frame at 16 fps, button
LEN = dict(drop=42 / 24, bop=4.0, flip=44 / 24, mash=2.0, reels=8.0, done=3.0)
LOOPS = ("bop", "reels")


def blank(d): return np.zeros((2, int(round(d * SR))))


def put(y, x, at, g=1., pan=0.):
    i = int(at * SR); n = min(x.shape[1], y.shape[1] - i)
    if n > 0: y[:, i:i + n] += x[:, :n] * g * np.array([[np.cos((pan + 1) * np.pi / 4)], [np.sin((pan + 1) * np.pi / 4)]]) * 1.414


def filt(x, lo=None, hi=None, o=2):
    if lo: x = signal.sosfiltfilt(signal.butter(o, lo, "hp", fs=SR, output="sos"), x, axis=-1)
    if hi: x = signal.sosfiltfilt(signal.butter(o, hi, "lp", fs=SR, output="sos"), x, axis=-1)
    return x


# ---- deck: real recordings, cut close, with the room noise faded away ----
def cut(rec, at, d, hi=7500, lo=45, pre=.012):
    """One moment out of a recording. at = roughly where it hits; the real start is found nearby."""
    sr, x = wavfile.read(f"{REC}/{rec}.wav"); x = filt(x.T.astype(float), lo, hi)
    i = max(int((at - .06) * sr), 0); near = np.abs(x[:, i:i + int(.14 * sr)]).max(0); on = i + int(np.argmax(near > near.max() * .25))
    a = max(on - int(pre * sr), 0); y = x[:, a:a + int(d * sr)].copy(); n = y.shape[1]
    y *= np.minimum(np.arange(n) / (.006 * sr), 1) * np.minimum((n - np.arange(n)) / (.45 * n), 1) ** 1.5
    return y / np.abs(y).max()


def slow(x, k): return signal.resample(x, int(x.shape[1] * k), axis=1)      # slower is also lower and heavier


def deck(kind):
    y = blank(LEN[kind] + 1.2)
    clunk = slow(cut("0568", 2.67, .22, 5000), 1.35); stop = cut("0566", 6.67, .22, 6000); play = cut("0565", 25.96, .16, 6500)
    lid = cut("0571", 3.62, .30, 6000); lid2 = cut("0571", 6.6, .30, 6000); insert = cut("2690", 1.14, .34, 5500); air = cut("1797", .21, .42, 2600, 120)
    buttons = [cut("0570", 3.05, .13, 4200), cut("0570", 5.73, .13, 4200), cut("0570", 8.97, .13, 4200), cut("0570", 9.18, .13, 4200)]
    if kind == "drop":
        put(y, air, .02, .16, -.3); put(y, insert, F24(9), .85); put(y, clunk, F24(9), .75); put(y, lid, F24(17), .45, .15); put(y, stop, F24(22), .22, -.1); put(y, air, F24(33), .13, .3)
    if kind == "flip":
        put(y, air, F24(2), .20, -.3); put(y, lid, F24(15), .55, .1); put(y, clunk, F24(16), .55); put(y, air, F24(24), .20, .3); put(y, lid2, F24(37), .5, -.1); put(y, clunk, F24(38), .6)
    if kind == "mash":
        for f, b in MASH: put(y, slow(buttons[b], (1.12, 1., .92, .84)[b]), f / 16, .62, (-.05, .25, .05, -.25)[b])
    if kind == "bop":                              # a beat played on the deck itself
        kick = filt(slow(clunk, 1.6), 40, 420); kick /= np.abs(kick).max(); snare = stop
        for b in range(4):
            put(y, kick, b, .95); put(y, kick, b + .625, .5); put(y, snare, b + .5, .55)
            for k, g in ((0, .16), (.25, .30), (.375, .12), (.75, .30), (.875, .15)): put(y, buttons[(b + int(k * 8)) % 4], b + k, g, .3 if int(k * 8) % 2 else -.2)
    if kind == "reels":                            # one hub tooth after the other, very soft
        tick = filt(slow(buttons[1], 1.5), 90, 1500); tick /= np.abs(tick).max()
        for i in range(20): put(y, tick, i * .4, .26 if i % 2 == 0 else .17, -.35 if i % 2 == 0 else .35)
        t = np.arange(y.shape[1]) / SR; y += .012 * np.sin(2 * np.pi * 100 * t) * (1 + .25 * np.sin(2 * np.pi * .625 * t))
    if kind == "done":
        put(y, stop, .02, .7); put(y, slow(lid2, 1.1), .34, .75); put(y, clunk, .36, .5)
    return y + filt(room(filt(y, 200), .55, 3800, .6, .008, 4), 200) * .22


# ---- glow: smooth hollow tones that open and close, in one warm room ----
def tone(names, at, d, L, a=1., bright=1500, att=.022, seed=1):
    n = int(L * HR); t = T(n); u = np.clip(t - at, 0, None); e = (t >= at) * (1 - np.exp(-u / att)) * np.exp(-u / d) * a
    x = sum(saws(hz(s), n, 5, 8, .8, 3, .9, seed=seed * 31 + i) for i, s in enumerate(names)) / len(names) ** .6 * .55
    return lp(x, 250 + bright * np.exp(-u / (d * .4)), .05) * e


def rise(names, to, L, a=1., seed=1):              # swells up into a hit and stops there
    n = int(L * HR); t = T(n); u = np.clip(t / to, 0, 1); e = u ** 2.4 * (t < to) * np.clip((to - t) / .03, 0, 1) * a
    return lp(sum(saws(hz(s), n, 5, 9, .9, 3, .8, seed=seed * 17 + i) for i, s in enumerate(names)) / len(names) * .6, 180 + 1100 * u ** 2, .1) * e


def soft_boom(at, L, a, f=55.): return boom(int(L * HR), at, f, f * 1.45, .05, .26, 1.4, .10) * a


def bell(name, at, L, a, seed):                    # rounded glassy note: a few pure partials, no click
    n = int(L * HR); t = np.clip(T(n) - at, 0, None); on = T(n) >= at; f = hz(name); g = np.random.default_rng(seed); o = 0
    for k, w, d in ((1, 1, .55), (2, .28, .30), (3.01, .10, .16), (4.2, .05, .08)): o = o + w * np.sin(2 * np.pi * f * k * t) * np.exp(-t / d)
    o = o * (1 - np.exp(-t / .004)) * on * a; p = g.uniform(-.35, .35); return np.stack([o * np.cos((p + 1) * np.pi / 4), o * np.sin((p + 1) * np.pi / 4)]) * 1.2


def glow(kind):
    L = LEN[kind] + 2.2; x = 0
    if kind == "drop":
        x = rise(["D3", "A3"], F24(9), L, .30) + tone(["D2", "A2", "D3", "F#3"], F24(9), .55, L, .95, seed=2) + soft_boom(F24(9), L, .5)
        x = x + tone(["A3", "E4"], F24(17), .4, L, .42, seed=3) + bell("F#5", F24(22), L, .11, 4) + bell("A5", F24(22) + .09, L, .08, 5)
    if kind == "flip":
        x = rise(["A2", "E3"], F24(16), L, .32) + tone(["G2", "D3", "G3", "B3"], F24(16), .42, L, .8, seed=2) + soft_boom(F24(16), L, .34, 49)
        x = x + tone(["D2", "A2", "D3", "F#3", "E4"], F24(38), .7, L, .95, seed=3) + soft_boom(F24(38), L, .42)
    if kind == "mash":
        N = ("A4", "D5", "E5", "F#5")
        for i, (f, b) in enumerate(MASH): x = x + bell(N[b], f / 16, L, .26, i) + tone([N[b][:-1] + str(int(N[b][-1]) - 1)], f / 16, .13, L, .30, 900, .006, i + 9)
    if kind == "bop":
        C = (["D2", "A2", "F#3", "C#4"], ["B2", "F#3", "A3", "D4"], ["G2", "D3", "F#3", "B3"], ["A2", "E3", "G3", "C#4"])
        for b, c in enumerate(C):
            x = x + tone(c, b, .34, L, .85, 1700, .012, b + 1) + tone(c[1:], b + .5, .2, L, .42, 1100, .012, b + 7) + soft_boom(b, L, .42) + soft_boom(b + .5, L, .22)
            x = x + bell(("A4", "F#4", "D5", "E5")[b], b + .25, L, .10, b) + bell(("F#5", "D5", "B4", "C#5")[b], b + .75, L, .09, b + 4)
    if kind == "reels":
        n = int(L * HR); t = T(n)
        for i, c in enumerate((["D3", "A3", "E4"], ["G2", "D3", "B3"], ["D3", "F#3", "A3"], ["A2", "E3", "B3"])):
            u = np.clip((t - i * 2) / 2.6, 0, 1); x = x + lp(sum(saws(hz(s), n, 5, 8, .9, 3, .8, seed=i * 9 + k) for k, s in enumerate(c)) * .16, 420 + 500 * np.sin(np.pi * u), .05) * np.sin(np.pi * u) ** 1.2
            x = x + bell(("A4", "D5", "F#4", "E5")[i], i * 2 + .8, L, .05, i)
    if kind == "done":
        x = tone(["A2", "E3"], .02, .3, L, .5, seed=1) + tone(["D3", "A3"], .26, .35, L, .55, seed=2) + tone(["D2", "A2", "D3", "F#3", "A3", "E4"], .52, 1.2, L, 1., seed=3) + soft_boom(.52, L, .4) + bell("F#5", .62, L, .10, 1) + bell("A5", .74, L, .09, 2)
    y = down(x); r = room(hp(y, 130), 1.3 if kind in ("mash", "bop") else 2.4, 4200, .5); return y + r * (.35 if kind in ("mash", "bop") else .55)


# ---- keys: electric piano (a tine and its bark), chorus, a slow tape wobble ----
def key(name, at, L, v=.7, d=1.4, pan=0.):
    n = int(L * SR); t = np.clip(np.arange(n) / SR - at, 0, None); on = np.arange(n) / SR >= at; f = hz(name)
    w = .9 * np.sin(2 * np.pi * .7 * (t + at)) * .0009 * f / .7 / 2                 # wobble as a small phase drift
    bark = (1.5 * v ** 1.6) * np.exp(-t / .22) + .22 * v; body = np.sin(2 * np.pi * f * t + w + bark * np.sin(2 * np.pi * f * t + w)) * np.exp(-t / (d * (220 / f) ** .35))
    tine = .10 * v * np.sin(2 * np.pi * f * 7.02 * t) * np.exp(-t / .05) if f * 7 < 9000 else 0
    x = (body + tine) * (1 - np.exp(-t / .003)) * on * v; return np.stack([x * np.cos((pan + 1) * np.pi / 4), x * np.sin((pan + 1) * np.pi / 4)]) * .5


def keys(kind):
    L = LEN[kind] + 2.2; x = blank(L)[:, :int(L * SR)]
    def chord(names, at, v=.6, d=1.3, roll=.012):
        nonlocal x
        for i, s in enumerate(names): x = x + key(s, at + i * roll, L, v * (1 if i else 1.1), d, -.35 + .7 * i / max(len(names) - 1, 1))
    if kind == "drop":
        for i, s in enumerate(("E5", "C#5", "A4")): x = x + key(s, .06 + i * .10, L, .26, .5, .4 - .4 * i)
        chord(["D2", "A2", "F#3", "C#4", "E4"], F24(9), .72, 1.5, .008); chord(["A4", "C#5"], F24(17), .34, .8); chord(["F#5"], F24(22), .24, .7)
    if kind == "flip":
        for i, s in enumerate(("A3", "C#4", "E4", "F#4")): x = x + key(s, F24(2) + i * .125, L, .32, .6, -.4 + .25 * i)
        chord(["G2", "D3", "F#3", "B3"], F24(16), .62, .9)
        for i, s in enumerate(("B4", "A4", "F#4", "E4")): x = x + key(s, F24(24) + i * .125, L, .30, .6, .4 - .25 * i)
        chord(["D2", "A2", "F#3", "E4"], F24(38), .66, 1.4)
    if kind == "mash":
        for f, b in MASH: x = x + key(("A4", "D5", "E5", "F#5")[b], f / 16, L, .46, .45, (-.1, .3, .1, -.3)[b])
        chord(["D3", "A3"], 2 / 16, .4, .8); chord(["G2", "D3"], 14 / 16, .4, .8); chord(["A2", "E3"], 23 / 16, .4, .8)
    if kind == "bop":                              # easy, late-night groove
        for b, (r, c) in enumerate((("D2", ["F#3", "A3", "C#4", "E4"]), ("B1", ["D3", "A3", "C#4", "F#4"]), ("G1", ["B3", "D4", "F#4", "A4"]), ("A1", ["C#4", "E4", "G4", "B4"]))):
            chord([r], b, .75, .8); chord([r], b + .66, .45, .4); chord(c, b + .02, .40, .7, .006); chord(c, b + .5, .30, .22, .004)
            x = x + key(("A4", "F#4", "D5", "E5")[b], b + .75, L, .30, .5, .3) + key(("E5", "A4", "B4", "C#5")[b], b + .875, L, .24, .5, -.3)
            x[:, :] += down(soft_boom(b, L, .34, 52) + soft_boom(b + .5, L, .14, 52))[:, :x.shape[1]]
    if kind == "reels":
        for i, c in enumerate((["D3", "A3", "E4", "F#4"], ["G2", "D3", "B3", "F#4"], ["D3", "A3", "C#4", "E4"], ["A2", "E3", "B3", "C#4"])):
            for j, s in enumerate(c): x = x + key(s, i * 2 + j * .5, L, .26 if j else .32, 1.8, -.4 + .27 * j)
    if kind == "done":
        for i, s in enumerate(("A3", "D4", "F#4")): x = x + key(s, .02 + i * .13, L, .42, .7, -.3 + .3 * i)
        chord(["D2", "A2", "F#3", "C#4", "E4", "A4"], .44, .62, 2.0, .018)
    y = chorus(warm(filt(x, 45, 6500), 1.15), .45, .0016, .6); return y + room(hp(y, 160), 1.1 if kind in ("mash", "bop") else 1.8, 4000, .5) * .32


# ---- one finish for all ----
def save(path, y):
    q = wave.open(path, "wb"); q.setnchannels(2); q.setsampwidth(2); q.setframerate(SR); q.writeframes((np.clip(y, -1, 1).T * 32767).astype("<i2").tobytes()); q.close()


def loud(y):                                       # loudest 0.4 s, weighted like the ear: short and long sounds end up equally loud
    k = filt(y, 150) + filt(y, 1500) * .5; p = signal.fftconvolve((k ** 2).mean(0), np.ones(int(.4 * SR)) / int(.4 * SR), "valid"); return 10 * np.log10(p.max() + 1e-12)


os.makedirs(OUT, exist_ok=True); names = sys.argv[3:] or ["deck", "glow", "keys"]
for style in names:
    for kind, d in LEN.items():
        y = {"deck": deck, "glow": glow, "keys": keys}[style](kind); y = filt(y, 38)
        if style == "glow": y = filt(y, 38) + filt(y, 420) * 1.1 + filt(y, 1500) * .7      # as open as the start sound
        n = int(round(d * SR))
        if kind in LOOPS or kind in ("drop", "flip", "mash"):      # tails run on into the start, so it repeats without a gap
            w = np.zeros((2, n))
            for i in range(0, y.shape[1], n): w[:, :min(n, y.shape[1] - i)] += y[:, i:i + n]
            loop = w
        g = 10 ** (({"reels": -29}.get(kind, -20) - loud(y)) / 20)
        tail = np.ones(y.shape[1]); m = int(.6 * SR); tail[-m:] = np.linspace(1, 0, m) ** 2
        if kind not in LOOPS: save(f"{OUT}/{style}-{kind}.wav", ceiling(y * tail * g, .8))
        if kind != "done": save(f"{OUT}/{style}-{kind}-loop.wav", ceiling(loop * g, .8))
    print(style, "ready", flush=True)
