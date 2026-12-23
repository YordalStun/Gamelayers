# Says how far one render is from the one made before on another PC (in %).
import pathlib, sys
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
