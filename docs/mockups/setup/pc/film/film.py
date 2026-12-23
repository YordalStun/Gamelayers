# Puts a piece of the clean film together:   film.py <first> <last+1> <folder>
# Two videos at once: one to look at, and one for the finishing (10 bit, every light level kept, looks grey in a player).
import os, subprocess, sys, time
W = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); L = os.path.join(W, 'lib'); sys.path[:0] = [os.path.join(W, 'film')] + ([L] if os.path.isdir(L) else [])
lo, hi, out = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3]
import imageio_ffmpeg, numpy as np, numba as nb, ground
FF = imageio_ffmpeg.get_ffmpeg_exe(); H, WD = ground.H, ground.W; TH = os.environ.get('NUMBA_NUM_THREADS', '4')
K, TOP = 50., 60.  # code = log2(1+K*light) / log2(1+K*TOP)


@nb.njit(parallel=True, fastmath=True, cache=True)
def code(x, o):
    q = 65535. / np.log2(1 + K * TOP)
    for j in nb.prange(x.shape[0]):
        for i in range(x.shape[1]):
            for v in range(3): o[j, i, v] = min(65535., np.log2(1 + K * min(max(x[j, i, v], 0.), TOP)) * q + .5)


def ff(name, pix, *how):
    e = dict(creationflags=0x4000) if os.name == 'nt' else {}
    return subprocess.Popen([FF, '-y', '-v', 'error', '-f', 'rawvideo', '-pix_fmt', pix, '-s', f'{WD}x{H}', '-r', '30', '-i', '-', *how, os.path.join(out, name)], stdin=subprocess.PIPE, **e)


A = f'keep{lo:04d}.part.mkv'; B = f'look{lo:04d}.part.mp4'
a = ff(A, 'rgb48le', '-vf', 'scale=out_color_matrix=bt709:out_range=pc:flags=accurate_rnd+full_chroma_int', '-pix_fmt', 'yuv444p10le', '-c:v', 'libx265', '-preset', os.environ.get('PRE', 'fast'), '-crf', os.environ.get('CRF', '7'), '-x265-params', f'log-level=error:keyint=30:range=full:colormatrix=bt709:pools={TH}')
b = ff(B, 'bgr24', '-vf', 'scale=out_color_matrix=bt709:out_range=tv', '-pix_fmt', 'yuv420p', '-c:v', 'libx264', '-preset', 'faster', '-crf', '18', '-threads', TH, '-colorspace', 'bt709', '-color_primaries', 'bt709', '-color_trc', 'bt709')
o = np.empty((H, WD, 3), np.uint16)
for n in range(lo, hi):
    t = time.time(); x = ground.ground(n); code(x, o); a.stdin.write(o.data)
    y = np.ascontiguousarray((np.clip(ground.grade(x), 0, 1) * 255 + .5).astype(np.uint8)); b.stdin.write(y.data)
    if n == lo and os.environ.get('PNG'): open(os.environ['PNG'], 'wb').write(ground.cv2.imencode('.png', y)[1].tobytes())
    print('frame', n, round(time.time() - t, 2), flush=True)
for p in (a, b):
    p.stdin.close()
    if p.wait(): sys.exit('the video could not be written')
for f in (A, B): os.replace(os.path.join(out, f), os.path.join(out, f.replace('.part', '')))
print('PIECE', lo, hi, flush=True)
