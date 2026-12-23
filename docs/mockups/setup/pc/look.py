# Says how far the test pictures are from the same ones made on another PC (in %): the first and the last, so also what stays loaded in between.
import pathlib, sys
W = pathlib.Path(__file__).resolve().parent; sys.path.insert(0, str(W / 'py'))
import numpy as np, OpenEXR
D = []
for n, r in np.load(W / 'fin' / 'look.npz').items():
    a = [p.channels['RGB'].pixels for p in OpenEXR.File(f'{sys.argv[1]}/{n}.exr', separate_channels=False).parts if 'RGB' in p.channels][0].astype(np.float32); f = a.shape[0] // r.shape[0]; r = np.sqrt(np.maximum(r.astype(np.float32), 0))
    if f and a.shape[1] // r.shape[1] == f:
        b = np.sqrt(np.maximum(a[:r.shape[0] * f, :r.shape[1] * f].reshape(r.shape[0], f, r.shape[1], f, 3).mean((1, 3)), 0)); D.append(float(np.abs(b - r).mean() / r.mean() * 100)); print(n, round(D[-1], 2))
if D: print('OFF', round(max(D), 2))
