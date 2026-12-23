# Makes a normal picture of one render, and says how far it is from the one rendered before (in %).
import pathlib, struct, sys, zlib
W = pathlib.Path(__file__).resolve().parent; sys.path.insert(0, str(W / 'py'))
import numpy as np, OpenEXR
o = {}
for p in OpenEXR.File(sys.argv[1], separate_channels=False).parts:
    for k, v in p.channels.items(): o[k] = v.pixels
a = o['RGB'].astype(np.float32); h, w = a.shape[:2]
r = np.load(W / 'fin' / 'look270.npy').astype(np.float32); f = h // r.shape[0]
if f and w // r.shape[1] == f:
    b = a[:r.shape[0] * f, :r.shape[1] * f].reshape(r.shape[0], f, r.shape[1], f, 3).mean((1, 3))
    print('OFF', round(float(np.abs(np.sqrt(np.maximum(b, 0)) - np.sqrt(np.maximum(r, 0))).mean() / np.sqrt(np.maximum(r, 0)).mean() * 100), 2))
x = a[: h // 2 * 2, : w // 2 * 2].reshape(h // 2, 2, w // 2, 2, 3).mean((1, 3)) * 2.6; x = x * (2.51 * x + .03) / (x * (2.43 * x + .59) + .14)
q = (np.clip(x, 0, 1) ** (1 / 2.2) * 255 + .5).astype(np.uint8); H, V = q.shape[:2]
raw = b''.join(b'\0' + q[i].tobytes() for i in range(H)); c = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
open(sys.argv[2], 'wb').write(b'\x89PNG\r\n\x1a\n' + c(b'IHDR', struct.pack('>IIBBBBB', V, H, 8, 2, 0, 0, 0)) + c(b'IDAT', zlib.compress(raw, 6)) + c(b'IEND', b''))
