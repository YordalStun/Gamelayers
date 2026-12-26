"""Puts the opening together: mist and film colours on the new shot, then over into the walk's clean light, without a cut.

  python3 join.py <out folder> <last picture>       run from the forest's folder. OUT, FALL, POSES as for shot.py; WALKMKV = walk-1.mkv
"""
import os, subprocess, sys
import numpy as np, cv2
sys.path[:0] = [os.getcwd(), os.path.dirname(os.path.abspath(__file__))]
import fx
from timing import *
if os.path.exists("../setup/gobo2.npy"): fx.GOB = np.load("../setup/gobo2.npy").astype(np.float32)      # the glade lets more sun in
if os.path.exists("../hut/shadow3.exr"): _s = [v for k, v in fx.load("../hut/shadow3.exr").items() if "Depth" in k or k == "Z"][0]; _s = _s if _s.ndim == 2 else _s[..., 0]; fx.SH = np.where(_s > 1e5, 1e5, _s).astype(np.float32)
E = os.environ; D = E["OUT"]; out = sys.argv[1]; last = int(sys.argv[2]); os.makedirs(out, exist_ok=True)
C = np.load(D + "/cams.npy"); S = lambda x: float(np.clip(x, 0, 1) ** 2 * (3 - 2 * np.clip(x, 0, 1)))
h, w = fx.load(f"{D}/0000.exr")["Combined"].shape[:2]
p = subprocess.Popen(["ffmpeg", "-v", "error", "-i", E["WALKMKV"], "-vf", f"scale=in_color_matrix=bt709:in_range=pc:flags=accurate_rnd+full_chroma_int", "-frames:v", str(last - WALK + 1), "-f", "rawvideo", "-pix_fmt", "rgb48le", "-"], stdout=subprocess.PIPE, bufsize=1 << 22)
OFF = np.float32([-.307, .826, -.576]) * 64      # see film4k/fromvideo.py
def walk():
    r = np.frombuffer(p.stdout.read(3840 * 2304 * 6), np.uint16).reshape(2304, 3840, 3).astype(np.float32)
    x = np.maximum((np.exp2((r - OFF) * (np.log2(1 + 50. * 60.) / 65535)) - 1) / 50., 0); return cv2.resize(x, (w, h), interpolation=cv2.INTER_AREA)
def eye(k): return 1.35 - .35 * S((k - HOLD) / (LEVEL - HOLD - 14))      # a camera opens up for the dark floor and closes again as the bright trees come in
for k in range(0, last + 1):
    m = walk() if k >= WALK else None
    if not os.path.exists(f"{D}/{k:04d}.exr") and k <= LEVEL + 2 and k > 0:      # a draft leaves pictures out: hold the one before
        cv2.imwrite(f"{out}/{k:04d}.png", y16); continue
    a = S((k - (LEVEL - 12)) / 12) if m is not None else 0.
    if a < 1: x = fx.shade(fx.load(f"{D}/{k:04d}.exr"), C[k], 8 + (k - WALK) / 30) * eye(k)
    if a > 0: x = m if a >= 1 else x * (1 - a) + m * a
    y = fx.grade(x.astype(np.float32)) * S(k / 14); y16 = (np.clip(y, 0, 1)[..., ::-1] * 65535).astype(np.uint16); cv2.imwrite(f"{out}/{k:04d}.png", y16)
