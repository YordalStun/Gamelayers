# Puts a piece of the opening together:   film.py <pictures folder> <out folder> <first> <last+1> [wait] [png=file]
# keep: 10 bit with every light level, for the finishing (looks grey in a player). look: to watch.
import os, subprocess, sys, time
W = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); L = os.path.join(W, 'lib'); sys.path[:0] = [os.path.join(W, 'film'), os.path.join(W, 'tape', 'drop')] + ([L] if os.path.isdir(L) else [])
import imageio_ffmpeg, numpy as np, numba as nb, cv2, fx, spots
from timing import *
_b = spots.basis
def rolled(q):  # the light in the mist needs to know that the camera leans
    p, r, U, f = _b(q); a = np.radians(q[5]) if len(q) > 5 else 0.; return p, r * np.cos(a) + U * np.sin(a), U * np.cos(a) - r * np.sin(a), f
spots.basis = rolled
D, out, lo, hi = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4]); wait = 'wait' in sys.argv[5:]; png = next((x[4:] for x in sys.argv[5:] if x.startswith('png=')), None); tag = 'wait' if wait else ''
C = np.load(os.path.join(W, 'film', 'cams.npy')); S = lambda x: float(np.clip(x, 0, 1) ** 2 * (3 - 2 * np.clip(x, 0, 1))); eye = lambda k: 1.35 - .35 * S((k - HOLD) / (LEVEL - HOLD - 14))
FF = imageio_ffmpeg.get_ffmpeg_exe(); TH = os.environ.get('NUMBA_NUM_THREADS', '4'); K, TOP = 50., 60.; a = b = None
@nb.njit(parallel=True, fastmath=True)
def code(x, o):
    q = 65535. / np.log2(1 + K * TOP)
    for j in nb.prange(x.shape[0]):
        for i in range(x.shape[1]):
            for v in range(3): o[j, i, v] = int(min(65535., np.log2(1 + K * min(max(x[j, i, v], 0.), TOP)) * q + .5))
def ff(name, pix, w, h, *how): return subprocess.Popen([FF, '-y', '-v', 'error', '-f', 'rawvideo', '-pix_fmt', pix, '-s', f'{w}x{h}', '-r', '30', '-i', '-', *how, os.path.join(out, name)], stdin=subprocess.PIPE, **(dict(creationflags=0x4000) if os.name == 'nt' else {}))
A, B = f'{tag}keep{lo:04d}.part.mkv', f'{tag}look{lo:04d}.part.mp4'
for n in range(lo, hi):
    t = time.time(); k = HOLD if wait else n; e = fx.load(f'{D}/{tag}{n:04d}.exr')
    x = (fx.shade(e, C[k][:6], 8 + (k - WALK) / 30) * eye(k)).astype(np.float32); h, w = x.shape[:2]
    if a is None:
        o = np.empty((h, w, 3), np.uint16)
        a = ff(A, 'rgb48le', w, h, '-vf', 'scale=out_color_matrix=bt709:out_range=pc:flags=accurate_rnd+full_chroma_int', '-pix_fmt', 'yuv444p10le', '-c:v', 'libx265', '-preset', 'fast', '-crf', '7', '-x265-params', f'log-level=error:keyint=30:range=full:colormatrix=bt709:pools={TH}')
        b = ff(B, 'bgr24', w, h, '-vf', 'scale=out_color_matrix=bt709:out_range=tv', '-pix_fmt', 'yuv420p', '-c:v', 'libx264', '-preset', 'faster', '-crf', '17', '-threads', TH, '-colorspace', 'bt709', '-color_primaries', 'bt709', '-color_trc', 'bt709')
    code(x, o); a.stdin.write(o.tobytes()); y = np.ascontiguousarray((np.clip(fx.grade(x), 0, 1)[..., ::-1] * (1 if wait else S(k / 14)) * 255 + .5).astype(np.uint8)); b.stdin.write(y.tobytes())
    if n == lo and png: open(png, 'wb').write(cv2.imencode('.png', y)[1].tobytes())
    print('frame', n, round(time.time() - t, 2), flush=True)
for p in (a, b):
    p.stdin.close()
    if p.wait(): sys.exit('the video could not be written')
for f in (A, B): os.replace(os.path.join(out, f), os.path.join(out, f.replace('.part', '')))
print('PIECE', lo, hi, flush=True)
