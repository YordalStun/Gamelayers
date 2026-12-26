"""Ages the tape's paper label: rubbed edges and corners, creases, a faint ring, dirt, ink that has faded a little.

  python3 worn.py <label.png, the more pixels the better> <out.png> [how much, 1 = a tape that has been in a coat pocket for years]
"""
import sys
import cv2, numpy as np
src, out, K = sys.argv[1], sys.argv[2], float(sys.argv[3]) if len(sys.argv) > 3 else 1.
a = cv2.imread(src).astype(np.float32) / 255; H, W = a.shape[:2]; g = np.random.default_rng(21); mm = W / 100      # the picture is 100 mm wide
S = lambda x: np.clip(x, 0, 1) ** 2 * (3 - 2 * np.clip(x, 0, 1))
def noise(size, seed, det=4):                      # soft noise with details, sizes in mm
    r = np.random.default_rng(seed); o = 0; w = 0
    for k in range(det): s = size / 2 ** k; n = r.normal(size=(int(64 / s) + 4, int(100 / s) + 4)).astype(np.float32); o = o + cv2.resize(n, (W, H), interpolation=cv2.INTER_CUBIC) * .55 ** k; w += .3 ** k
    return (o - o.mean()) / o.std()
yy, xx = np.mgrid[0:H, 0:W].astype(np.float32); x, y = xx / mm - 50, yy / mm - 32
x0, y0, x1, y1, r = -45, -28, 45, 14.5, 3          # the label's own outline (logos.py)
qx, qy = np.abs(x - (x0 + x1) / 2) - (x1 - x0) / 2 + r, np.abs(y - (y0 + y1) / 2) - (y1 - y0) / 2 + r; edge = -(np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0) - r)      # mm in from the edge
hx, hy = np.maximum(np.abs(x) - 30, 0), np.maximum(np.abs(y - .1) - 8.9, 0); win = np.hypot(hx, hy)                # mm out from the window
paper = np.float32([.80, .88, .93]); bare = np.float32([.70, .79, .85])
# ink: a bit faded, and unevenly
lum = a.mean(-1, keepdims=True); fade = (.10 + .05 * noise(9, 1)[..., None]) * K; a = a * (1 - fade) + paper * fade * .9
# rubbed to bare paper along the edges and at the corners
corner = np.exp(-np.minimum.reduce([np.hypot(x - cx, y - cy) for cx, cy in ((x0, y0), (x1, y0), (x1, y1), (x0, y1))]) / 5); n = noise(2.2, 2, 5)
rub = S((.38 + 2.0 * corner + .34 * n - edge) / .28) * K; rub = np.maximum(rub, S((.16 + .22 * n - win) / .2) * .8 * K)
sc = S((noise(1.1, 3, 5) * .6 + noise(14, 4, 2) - 2.35) / .35) * .75 * K; rub = np.clip(np.maximum(rub, sc), 0, 1)[..., None]; a = a * (1 - rub) + bare * (1 + .05 * noise(.5, 5, 2)[..., None]) * rub
# creases: thin broken lines, light on the ridge, dark beside it
def crease(p, q, bend, wd, seed):
    p, q = np.float32(p), np.float32(q); d = q - p; L = np.hypot(*d); u = d / L; s = (x - p[0]) * u[0] + (y - p[1]) * u[1]; t = -(x - p[0]) * u[1] + (y - p[1]) * u[0] - bend * np.sin(np.clip(s / L, 0, 1) * np.pi) - .10 * np.sin(s * 1.9 + seed) - .05 * np.sin(s * 4.7); on = S(s / 2) * S((L - s) / 6) * np.clip(.75 + .4 * noise(3, seed, 2), 0, 1.2)
    return np.exp(-(t / wd) ** 2) * on, np.exp(-((t - wd * 1.6) / (wd * 1.8)) ** 2) * on
for i, (p, q, b, w) in enumerate((((45, -19), (29, -28), .7, .10), ((-45, 5.5), (-33, 14.5), -.6, .09), ((-14, -28), (-7, -11), .5, .05), ((34, -12), (45, 2), .8, .05))):
    li, da = crease(p, q, b, w, 30 + i); a = a * (1 - .28 * K * da[..., None]); a = a * (1 - .72 * K * li[..., None]) + bare * .72 * K * li[..., None]
# hairline scratches
sl = np.zeros((H, W), np.float32)
for _ in range(int(46 * K)):
    p = np.array([g.uniform(-46, 46), g.uniform(-28, 15)]); t = g.normal(.25, .7); l = g.exponential(6) + 1.5; q = p + l * np.array([np.cos(t), np.sin(t)]); cv2.line(sl, tuple(int(v) for v in (p + [50, 32]) * mm), tuple(int(v) for v in (q + [50, 32]) * mm), float(g.uniform(.2, .75)), max(1, int(g.uniform(.02, .07) * mm)), cv2.LINE_AA)
a = a * (1 - .5 * sl[..., None]) + bare * .5 * sl[..., None]
# age: yellowed towards the edges, handled dirt, the ghost of a mug
yel = np.clip(.10 + .22 * np.exp(-edge / 5) + .05 * noise(20, 6, 3), 0, .5)[..., None] * K; a = a * (1 - yel + yel * np.float32([.62, .84, .96]))
dirt = np.clip(.05 + .06 * noise(6, 7, 6) + .16 * np.exp(-edge / 1.6), 0, .4)[..., None] * K; a = a * (1 - dirt * np.float32([1.05, 1., .92]))
d = np.hypot(x - 37, y + 33) + .35 * noise(8, 8, 3); ring = np.exp(-((d - 19) / .55) ** 2) * .20 + np.exp(-((d - 18.2) / 1.6) ** 2) * .07 + .035 * S((19 - d) / 2); ring = ring * np.clip(.8 + .45 * noise(11, 9, 2), 0, 1.4) * K; a = a * (1 - ring[..., None] * np.float32([1.5, 1.1, .75]))
cv2.imwrite(out, (np.clip(a, 0, 1) * 255 + .5).astype(np.uint8))
