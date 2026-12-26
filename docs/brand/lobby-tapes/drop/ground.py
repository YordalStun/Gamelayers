"""The forest floor for the close-up, two metres across, laid over the scene's own ground.

Real height from an 8K scan (moss cushions, dips, twigs), tens of thousands of single moss strands growing on the moss,
scanned dead leaves, fir needles, roots and small plants, and a low, hard beam of sun through leaves. Needs get.py first.
"""
import math, os
import bpy, cv2, numpy as np
from mathutils import Matrix, Quaternion, Vector
HD = os.path.abspath("assets_hd").replace(os.sep, "/") + "/"; D = bpy.data; SIZE = 3.0; RELIEF = .17      # the scan is 3 m wide; how high its highest point is
SPOT = np.array([.262, .418])                                   # which place in the scan (from the top left, 0..1) lies under the tape


def image(p, data=False):
    i = D.images.load(os.path.abspath(HD + p), check_existing=True)
    if data: i.colorspace_settings.name = "Non-Color"
    return i


def node(t, k, links=(), **p):
    n = t.nodes.new("ShaderNode" + k)
    for a, v in p.items(): setattr(n, a, v)
    for i, v in links: t.links.new(v, n.inputs[i]) if hasattr(v, "is_output") or isinstance(v, bpy.types.NodeSocket) else setattr(n.inputs[i], "default_value", v)
    return n


def material(name):
    m = D.materials.new(name); m.use_nodes = True; t = m.node_tree; return m, t, t.nodes["Principled BSDF"], next(n for n in t.nodes if n.type == "OUTPUT_MATERIAL")


def mesh(name, V, F, UV=None, mats=(), smooth=True):
    """V: points, F: faces with one size (n x 3 or n x 4), UV: one per point."""
    me = D.meshes.new(name); V = np.asarray(V, np.float32); F = np.asarray(F, np.int32); k = F.shape[1]
    me.vertices.add(len(V)); me.vertices.foreach_set("co", V.ravel()); me.loops.add(F.size); me.loops.foreach_set("vertex_index", F.ravel()); me.polygons.add(len(F)); me.polygons.foreach_set("loop_start", np.arange(0, F.size, k, dtype=np.int32))
    if UV is not None: l = me.uv_layers.new(name="UVMap"); l.data.foreach_set("uv", np.asarray(UV, np.float32)[F.ravel()].ravel())
    me.polygons.foreach_set("use_smooth", np.full(len(F), smooth)); me.update(calc_edges=True); me.validate()
    for m in mats: me.materials.append(m)
    return me


def rot(q):                                       # n quaternions (w x y z) -> n matrices
    w, x, y, z = q.T; return np.stack([1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w), 2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w), 2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)], 1).reshape(-1, 3, 3)


def upright(N, spin):                             # matrices that stand something up along N, turned by spin
    N = N / np.linalg.norm(N, axis=1, keepdims=True); a = np.stack([np.cos(spin), np.sin(spin), np.zeros(len(N))], 1); x = a - N * (a * N).sum(1, keepdims=True); x /= np.linalg.norm(x, axis=1, keepdims=True); return np.stack([x, np.cross(N, x), N], 2)


class Ground:
    def __init__(s, scene, g, gz, land):
        s.sc, s.g, s.gz, s.L = scene, g, gz, np.array(land)
        d = cv2.imread(HD + "tex/forest_leaves_02_disp.png", -1); d = (d if d.ndim == 2 else d[..., 0]).astype(np.float32) / 65535; s.d = cv2.GaussianBlur(d, (0, 0), 1.0)
        c = cv2.imread(HD + "tex/forest_leaves_02_diff.jpg").astype(np.float32) / 255; c = cv2.resize(c, (2048, 2048), interpolation=cv2.INTER_AREA); h = cv2.cvtColor(c, cv2.COLOR_BGR2HSV); f = cv2.GaussianBlur(c, (0, 0), 1.5) - c
        green = np.clip((h[..., 0] - 40) / 12, 0, 1) * np.clip((h[..., 1] - .28) / .2, 0, 1); calm = np.clip(1.25 - cv2.GaussianBlur(np.abs(f).mean(-1), (0, 0), 3) * 16, 0, 1); s.moss = cv2.GaussianBlur(green * calm, (0, 0), 2.)
        # the scene's floor as a slope with its own slow waves
        q = np.linspace(-1.3, 1.3, 53); s.q = q; s.base = np.array([[gz(s.L[0] + x, s.L[1] + y)[1].z for x in q] for y in q], np.float32)
        s.z0 = float(s.sample(s.d, *s.uv(0., 0.)))

    def uv(s, x, y): return SPOT[0] + np.asarray(x) / SIZE, 1 - SPOT[1] + np.asarray(y) / SIZE      # x, y: metres from the tape

    @staticmethod
    def sample(a, u, v):
        n = a.shape[0]; x = (np.asarray(u) % 1) * n - .5; y = ((1 - np.asarray(v)) % 1) * n - .5; x0 = np.floor(x).astype(int); y0 = np.floor(y).astype(int); fx, fy = x - x0, y - y0; w = lambda i: i % n
        return (a[w(y0), w(x0)] * (1 - fx) + a[w(y0), w(x0 + 1)] * fx) * (1 - fy) + (a[w(y0 + 1), w(x0)] * (1 - fx) + a[w(y0 + 1), w(x0 + 1)] * fx) * fy

    def z(s, x, y):
        x, y = np.asarray(x, float), np.asarray(y, float); i = (np.clip(x, -1.29, 1.29) + 1.3) / .05; j = (np.clip(y, -1.29, 1.29) + 1.3) / .05; a = i.astype(int); b = j.astype(int); fx, fy = i - a, j - b; B = s.base
        base = (B[b, a] * (1 - fx) + B[b, a + 1] * fx) * (1 - fy) + (B[b + 1, a] * (1 - fx) + B[b + 1, a + 1] * fx) * fy
        r = np.hypot(x, y); e = np.clip((1.25 - r) / .5, 0, 1); e = e * e * (3 - 2 * e); return base + (s.sample(s.d, *s.uv(x, y)) - s.z0) * RELIEF * e + .02 * e - .02 * (1 - e)

    def normal(s, x, y, e=.004): return np.stack([-(s.z(x + e, y) - s.z(x - e, y)) / (2 * e), -(s.z(x, y + e) - s.z(x, y - e)) / (2 * e), np.ones_like(np.asarray(x, float))], -1)

    def add(s, name, me, loc=(0, 0, 0)):
        o = D.objects.new(name, me); s.sc.collection.objects.link(o); o.location = loc; return o

    # ---- the ground ----
    def floor(s, n=1100):
        k = np.linspace(-1, 1, n); a = 1.25 * np.sinh(k * 3.1) / math.sinh(3.1); X, Y = np.meshgrid(a, a); Z = s.z(X, Y); i = (np.arange(n - 1)[:, None] * n + np.arange(n - 1)).ravel()      # finest right at the tape: 0.6 mm
        m, t, b, _ = material("moss floor"); T = lambda q, data=False: node(t, "TexImage", image=image("tex/forest_leaves_02_" + q, data)).outputs[0]
        hs = node(t, "HueSaturation", [("Color", T("diff.jpg")), ("Hue", .515), ("Saturation", 1.12), ("Value", .80)]); ao = node(t, "Mix", [(0, .85), (6, hs.outputs[0]), (7, T("ao.jpg", True))], data_type="RGBA", blend_type="MULTIPLY")
        tint = node(t, "Mix", [(0, 1.), (6, ao.outputs[2]), (7, (.72, .90, .52, 1))], data_type="RGBA", blend_type="MULTIPLY"); t.links.new(tint.outputs[2], b.inputs["Base Color"])
        t.links.new(T("rough.jpg", True), b.inputs["Roughness"]); nm = node(t, "NormalMap", [("Color", T("nor.jpg", True)), ("Strength", .9)]); t.links.new(nm.outputs[0], b.inputs["Normal"]); b.inputs["Specular IOR Level"].default_value = .35
        u, v = s.uv(X, Y); s.add("close floor", mesh("close floor", np.stack([X, Y, Z], -1).reshape(-1, 3), np.stack([i, i + 1, i + n + 1, i + n], 1), np.stack([u, v], -1).reshape(-1, 2), [m]), (*s.L, 0))

    # ---- moss: every strand on its own ----
    def strands(s, count=90000, under=None):
        with D.libraries.load(HD + "moss_01/moss_01.blend") as (x, y): y.objects = [f"moss_01_{q}_LOD0" for q in ("a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "tall_a", "tall_b")]
        g = s.g; K = []
        for o in y.objects:
            me = o.data; me.calc_loop_triangles(); V = np.empty(len(me.vertices) * 3, np.float32); me.vertices.foreach_get("co", V); li = np.array([q.loops[:] for q in me.loop_triangles]); vi = np.array([q.vertices[:] for q in me.loop_triangles]); U = np.empty(len(me.loops) * 2, np.float32); me.uv_layers[0].data.foreach_get("uv", U)
            K.append((V.reshape(-1, 3)[vi.ravel()], U.reshape(-1, 2)[li.ravel()]))
        m, t, b, out = material("moss strand"); T = lambda w, data=False: node(t, "TexImage", image=image("moss_01/textures/moss_01_" + w, data)).outputs[0]; geo = node(t, "NewGeometry"); isl = geo.outputs["Random Per Island"]
        ra = node(t, "MapRange", [(0, isl), (3, 1.3), (4, 2.9)]); rh = node(t, "MapRange", [(0, isl), (3, .475), (4, .515)]); h = node(t, "HueSaturation", [("Hue", rh.outputs[0]), ("Saturation", 1.05), ("Value", ra.outputs[0]), ("Color", T("diff_4k.jpg"))]); t.links.new(h.outputs[0], b.inputs["Base Color"]); b.inputs["Roughness"].default_value = .55; b.inputs["Specular IOR Level"].default_value = .35
        tr = node(t, "BsdfTranslucent", [("Color", h.outputs[0])]); mx = node(t, "MixShader", [(0, .40), (1, b.outputs[0]), (2, tr.outputs[0])]); ma = node(t, "MixShader", [(0, T("alpha_4k.png", True)), (1, node(t, "BsdfTransparent").outputs[0]), (2, mx.outputs[0])]); t.links.new(ma.outputs[0], out.inputs[0])
        s.K = K; n = count * 5; r = np.abs(g.normal(0, .30, n)); th = g.uniform(0, 2 * np.pi, n); x = r * np.cos(th); y_ = r * np.sin(th) + .06; ok = (g.random(n) < s.sample(s.moss, *s.uv(x, y_)) * 1.3) & (np.hypot(x, y_) < 1.1); x, y_ = x[ok][:count], y_[ok][:count]; n = len(x)
        N = s.normal(x, y_); N = N / np.linalg.norm(N, axis=1, keepdims=True) + g.normal(0, .28, (n, 3)) + [0, 0, .25]; R = upright(N, g.uniform(0, 6.28, n)); sc = g.uniform(.17, .40, n) * (.75 + .5 * s.sample(s.moss, *s.uv(x, y_))) * (1 + .4 * np.clip(np.hypot(x, y_) - .35, 0, 1)); zz = s.z(x, y_); kind = g.integers(0, len(K), n)
        lies = under(x, y_) if under is not None else np.zeros(n, bool)      # where the tape comes to lie the moss stands up first, and is pressed down once it's there
        for name, use, flat in (("moss strands", ~lies, 1.), ("moss standing", lies, 1.), ("moss pressed", lies, .25)): s.plant(name, np.where(use)[0], K, kind, sc, flat, R, x, y_, zz, m)
        print("moss strands", n, flush=True)

    def plant(s, name, I, K, kind, sc, flat, R, x, y_, zz, m):
        if not len(I): return
        P = []; Q = []
        for k, (V, U) in enumerate(K):
            q = I[kind[I] == k]; W = V[None] * np.stack([sc[q], sc[q], sc[q] * flat], 1)[:, None]; W = np.einsum("nij,nvj->nvi", R[q], W) + np.stack([x[q], y_[q], zz[q] - .0012], 1)[:, None]; P.append(W.reshape(-1, 3)); Q.append(np.tile(U, (len(q), 1)))
        P = np.concatenate(P); s.add(name, mesh(name, P, np.arange(len(P)).reshape(-1, 3), np.concatenate(Q), [m]), (*s.L, 0))

    # ---- fir needles and crumbs ----
    def needles(s, count=7500, under=None):
        g = s.g; m, t, b, _ = material("needle"); geo = node(t, "NewGeometry"); cr = node(t, "ValToRGB", [(0, geo.outputs["Random Per Island"])]); e = cr.color_ramp.elements; e[0].color = (.055, .022, .008, 1); e[1].color = (.20, .105, .038, 1); q = e.new(.86); q.color = (.11, .055, .02, 1); q = e.new(.93); q.color = (.035, .07, .012, 1); t.links.new(cr.outputs[0], b.inputs["Base Color"]); b.inputs["Roughness"].default_value = .45
        r = np.abs(g.normal(0, .34, count)); th = g.uniform(0, 6.28, count); x, y = r * np.cos(th), r * np.sin(th) + .08; L = g.uniform(.008, .019, count)
        if under is not None: near_ = under(x * .84, y * .76); x, y = np.where(near_, x + np.sign(x + 1e-6) * .07, x), np.where(near_, y + np.sign(y + 1e-6) * .05, y)      # none stick through the tape
        N = s.normal(x, y, .008); R = upright(N + g.normal(0, .22, (count, 3)), g.uniform(0, 6.28, count)); w = .00042
        u = np.linspace(-.5, .5, 5); bend = g.normal(0, .0022, count); V = []
        for a in range(5):
            f = (1 - abs(u[a] * 2) ** 3 * .85)
            for c in range(4): V.append(np.stack([u[a] * L, np.full(count, w * f * math.cos(c * math.pi / 2)) + bend * (1 - 4 * u[a] ** 2), np.full(count, w * .6 * f * math.sin(c * math.pi / 2))], 1))
        V = np.einsum("nij,nvj->nvi", R, np.stack(V, 1)) + np.stack([x, y, s.z(x, y) + g.uniform(.001, .0095, count)], 1)[:, None]; F = np.array([(a * 4 + c, a * 4 + (c + 1) % 4, a * 4 + 4 + (c + 1) % 4, a * 4 + 4 + c) for a in range(4) for c in range(4)])
        s.add("needles", mesh("needles", V.reshape(-1, 3), (F[None] + np.arange(count)[:, None, None] * 20).reshape(-1, 4), None, [m]), (*s.L, 0))

    # ---- fallen leaves, from scans, curled ----
    def leafkinds(s, k, flip, sat, val, trans):
        a = cv2.imread(HD + f"leaf/{k}/{k}_HD_Opacity.png", 0); q = cv2.resize(a, (1024, 1024), interpolation=cv2.INTER_AREA) > 90; n, lab, st, _ = cv2.connectedComponentsWithStats(q.astype(np.uint8)); B = [st[i][:4] / 1024 for i in range(1, n) if st[i][4] > 6000]
        m, t, b, out = material("leaf " + k); T = lambda w, data=False: node(t, "TexImage", image=image(f"leaf/{k}/{k}_HD_{w}.png", data)).outputs[0]; oi = node(t, "ObjectInfo"); rv = node(t, "MapRange", [(0, oi.outputs["Random"]), (3, val * .55), (4, val * 1.15)])
        h = node(t, "HueSaturation", [("Color", T("Color")), ("Saturation", sat), ("Value", rv.outputs[0])]); t.links.new(h.outputs[0], b.inputs["Base Color"]); t.links.new(T("Roughness", True), b.inputs["Roughness"]); nm = node(t, "NormalMap", [("Color", T("NormalGL", True)), ("Strength", 1.3)]); t.links.new(nm.outputs[0], b.inputs["Normal"]); b.inputs["Specular IOR Level"].default_value = .4
        tr = node(t, "BsdfTranslucent", [("Color", h.outputs[0]), ("Normal", nm.outputs[0])]); mx = node(t, "MixShader", [(0, trans), (1, b.outputs[0]), (2, tr.outputs[0])]); ma = node(t, "MixShader", [(0, T("Opacity", True)), (1, node(t, "BsdfTransparent").outputs[0]), (2, mx.outputs[0])]); t.links.new(ma.outputs[0], out.inputs[0]); r = []
        for v in range(3):                         # three ways to dry and curl for each leaf
            for x, y, w, h_ in B:
                nx, ny = 34, 22; U, W = np.meshgrid(np.linspace(-.01, 1.01, nx), np.linspace(-.01, 1.01, ny)); L = max(w, h_); A = (U - .5) * w / L; C = (W - .5) * h_ / L; g = s.g
                if h_ > w: A, C = -C, A             # stem to tip along x
                c1, c2, tw, p = g.uniform(.1, 1.1), g.uniform(-.5, .9), g.uniform(-.8, .8), g.uniform(0, 6, 3); Z = c1 * C ** 2 * 1.6 + c2 * A ** 2 * .7 + tw * A * C + .022 * np.sin(A * 17 + p[0]) * np.abs(C) * 4 + .016 * np.sin(C * 21 + A * 9 + p[1]) - .018 * np.exp(-(C / .025) ** 2)
                i = (np.arange(ny - 1)[:, None] * nx + np.arange(nx - 1)).ravel(); r.append(mesh("dead leaf", np.stack([A, C, Z], -1).reshape(-1, 3), np.stack([i, i + 1, i + nx + 1, i + nx], 1), np.stack([x + U * w, 1 - (y + W * h_)], -1).reshape(-1, 2), [m]))
        return r

    def leaves(s, count, keep):
        g = s.g; dry = s.leafkinds("LeafSet008", 0, .82, .62, .22); green = s.leafkinds("LeafSet014", 0, .85, .42, .40); red = s.leafkinds("LeafSet015", 0, .75, .5, .25)[:0]; O = []
        for i in range(count):
            for _ in range(20):
                r = abs(g.normal(0, .42)); th = g.uniform(0, 6.28); x, y = r * math.cos(th), r * math.sin(th) + .1
                if not keep(x, y): break
            else: continue
            K = green if g.random() < .07 else dry; me = K[g.integers(len(K))]; o = s.add("floor leaf", me); sz = g.uniform(.030, .066); o.scale = (sz,) * 3; N = Vector(s.normal(x, y, .014)); N.z *= 1.5
            o.rotation_mode = "QUATERNION"; o.rotation_quaternion = Quaternion(Vector(g.normal(size=3)).normalized(), g.normal(0, .22)) @ Vector((0, 0, 1)).rotation_difference(N) @ Quaternion((1, 0, 0), math.pi if g.random() < .35 else 0) @ Quaternion((0, 0, 1), g.uniform(0, 6.28))
            a = np.linspace(0, 6.28, 9)[:-1]; o.location = (s.L[0] + x, s.L[1] + y, float(max(s.z(x, y), s.z(x + .4 * sz * np.cos(a), y + .4 * sz * np.sin(a)).mean())) + .0055); O.append(o)
        return O

    # ---- roots, bark, twigs, small plants ----
    def scans(s, keep):
        g = s.g
        def bring(k, want):
            with D.libraries.load(HD + f"{k}/{k}.blend") as (x, y): names = [n for n in x.objects if want(n)]; y.objects = list(names)
            return {n: o.data for n, o in zip(names, y.objects) if o and o.type == "MESH"}
        def tune(M, val, sat, trans=0.):
            for m in {m for me in M.values() for m in me.materials if m}:
                t = m.node_tree; b = next((n for n in t.nodes if n.type == "BSDF_PRINCIPLED"), None)
                if not b or not b.inputs["Base Color"].links: continue
                h = node(t, "HueSaturation", [("Color", b.inputs["Base Color"].links[0].from_socket), ("Value", val), ("Saturation", sat)]); t.links.new(h.outputs[0], b.inputs["Base Color"])
                if trans: b.inputs["Transmission Weight"].default_value = 0; b.inputs["Subsurface Weight"].default_value = trans; b.inputs["Subsurface Radius"].default_value = (.4, 1, .1); b.inputs["Subsurface Scale"].default_value = .004
        def put(me, x, y, sc, sink, turn, lean=.0, name="floor"):
            o = s.add(name, me, (s.L[0] + x, s.L[1] + y, float(s.z(x, y)) - sink)); o.scale = (sc,) * 3; o.rotation_mode = "QUATERNION"; N = Vector(s.normal(x, y, .05)); o.rotation_quaternion = Quaternion(Vector(g.normal(size=3)).normalized(), lean) @ Vector((0, 0, 1)).rotation_difference(N) @ Quaternion((0, 0, 1), turn); return o
        R = bring("root_cluster_02", lambda n: n[-1] in "bdfgh"); tune(R, .40, .92); q = lambda k: next(v for n, v in R.items() if n.endswith(k))
        for k, x, y, sc, sink, turn in (("f", .02, .164, .42, .034, 1.72), ("g", -.155, .035, .30, .006, .30), ("f", -.16, .40, .50, .050, 1.35), ("b", .36, .40, .70, .02, 2.4)): put(q(k), x, y, sc, sink, turn)
        s.creep([o for o in s.sc.objects if o.name.startswith("floor") and o.data in list(R.values())])
        B = bring("bark_debris_01", lambda n: "LOD0" in n or "LOD" not in n); tune(B, .7, 1.); T = bring("dry_branches_medium_01", lambda n: "LOD0" in n or "LOD" not in n); tune(T, .55, 1.); P = bring("shrub_sorrel_01", lambda n: "LOD0" in n or "LOD" not in n); tune(P, .75, 1.05, .25); print("bark", len(B), "twigs", len(T), "sorrel", len(P))
        B, T, P = (list(v.values()) for v in (B, T, P)); ext = lambda me: max(np.ptp(np.array([v.co[:] for v in me.vertices]), 0))
        for i in range(16):
            x, y = g.normal(0, .35), g.normal(.12, .3)
            if B and not keep(x, y): me = B[i % len(B)]; put(me, x, y, g.uniform(.018, .05) / ext(me), -.001, g.uniform(0, 6.28), g.normal(0, .3))
        for x, y, L, a in ((.13, -.085, .20, .5), (-.16, -.05, .16, 2.3), (-.30, .28, .4, .2), (.33, .20, .35, 1.9), (.1, .62, .6, .4)):
            if T: me = T[g.integers(len(T))]; put(me, x, y, L / ext(me), -.004, a, .05)
        for i in range(60):
            x, y = g.normal(0, .42), g.normal(.22, .32)
            if P and not keep(x * .8, y * .8): put(P[g.integers(len(P))], x, y, g.uniform(.55, 1.1), .002, g.uniform(0, 6.28), g.normal(0, .15), "plant")

    def creep(s, roots, count=9000):
        """Moss also grows on the upper sides of the roots."""
        g = s.g; bpy.context.view_layer.update()
        P, N = [], []
        for o in roots:
            me = o.data; M = np.array(o.matrix_world); n = len(me.polygons); c = np.empty(n * 3); me.polygons.foreach_get("center", c); q = np.empty(n * 3); me.polygons.foreach_get("normal", q); a = np.empty(n); me.polygons.foreach_get("area", a); c = c.reshape(-1, 3) @ M[:3, :3].T + M[:3, 3]; q = q.reshape(-1, 3) @ M[:3, :3].T; q /= np.linalg.norm(q, axis=1, keepdims=True) + 1e-9
            w = a * np.clip((q[:, 2] - .25) * 2, 0, 1) * (np.sin(c[:, 0] * 41 + 1) + np.sin(c[:, 1] * 37 + c[:, 0] * 23) + g.normal(0, .3, n) > .25)
            if w.sum() <= 0: continue
            i = g.choice(n, count // len(roots), p=w / w.sum()); P.append(c[i] + g.normal(0, .0012, (len(i), 3))); N.append(q[i])
        P, N = np.concatenate(P), np.concatenate(N); n = len(P); R = upright(N + g.normal(0, .3, (n, 3)), g.uniform(0, 6.28, n)); sc = g.uniform(.14, .32, n); k = g.integers(0, len(s.K), n); A, Q = [], []
        for j, (V, U) in enumerate(s.K):
            q = np.where(k == j)[0]; W = np.einsum("nij,nvj->nvi", R[q], V[None] * sc[q][:, None, None]) + P[q][:, None]; A.append(W.reshape(-1, 3)); Q.append(np.tile(U, (len(q), 1)))
        A = np.concatenate(A); s.add("root moss", mesh("root moss", A, np.arange(len(A)).reshape(-1, 3), np.concatenate(Q), [D.materials["moss strand"]]))

    # ---- one hard, low beam of sun through leaves ----
    def beam(s, sun, power=1.):
        l = D.lights.new("beam", "SPOT"); l.energy = 520 * power; l.color = (1, .82, .56); l.spot_size = math.radians(24); l.spot_blend = .35; l.shadow_soft_size = .012; l.use_nodes = True; t = l.node_tree; em = next(n for n in t.nodes if n.type == "EMISSION")
        tc = node(t, "TexCoord"); s.drift = node(t, "Mapping", [("Vector", tc.outputs["Normal"])]); a = node(t, "TexNoise", [("Vector", s.drift.outputs[0]), ("Scale", 11.), ("Detail", 2.5), ("Distortion", .6)]); r = node(t, "MapRange", [(0, a.outputs[0]), (1, .42), (2, .50)]); t.links.new(r.outputs[0], em.inputs["Strength"])
        o = D.objects.new("beam", l); s.sc.collection.objects.link(o); S = Vector(sun).normalized(); o.location = Vector((*s.L, float(s.z(0, 0)))) + S * 2.4; o.rotation_euler = S.to_track_quat("Z", "Y").to_euler(); return o


def _air(s, beam, loose, first, last, loop):
    """A little wind up in the trees and down here: the sun patches wander and flicker, leaves and small plants stir. Everything comes round after `loop` pictures."""
    g = np.random.default_rng(77); TAU = 2 * math.pi
    wave = lambda k, ph, w=(1., .5, .28): sum(a * math.sin(TAU * (i + 1) * k / loop + p) for i, (a, p) in enumerate(zip(w, ph)))
    P = g.uniform(0, TAU, (6, 3)); e0 = beam.data.energy; loc = s.drift.inputs["Location"]
    for k in range(first, last + 1, 3):
        loc.default_value = (.0085 * wave(k, P[0]), .0075 * wave(k, P[1]), .006 * wave(k, P[2])); loc.keyframe_insert("default_value", frame=k)
        beam.data.energy = e0 * (1 + .10 * wave(k, P[3]) + .035 * wave(k, P[4], (0, .6, 1.))); beam.data.keyframe_insert("energy", frame=k)
    gust = lambda k, d: .45 + .55 * max(0., math.sin(TAU * k / loop - d)) ** 2      # it passes over the floor from left to right
    things = [(o, (g.uniform(1.2, 4.5) if g.random() < .45 else g.uniform(.2, .9))) for o in loose if not o.animation_data] + [(o, g.uniform(2.2, 5.5)) for o in s.sc.objects if o.name.startswith("plant")]
    for o, size in things:
        q0 = o.rotation_quaternion.copy(); ph = g.uniform(0, TAU, 3); ph2 = g.uniform(0, TAU, 3); ax = Vector((g.normal(), g.normal(), 0)).normalized(); d = (o.location.x - s.L[0]) * 2.4 + 1.
        for k in range(first, last + 1, 3):
            a = math.radians(size) * gust(k, d) * wave(k, ph, (.55, .55, .35)); o.rotation_quaternion = Quaternion(ax, a) @ Quaternion((0, 0, 1), .4 * math.radians(size) * gust(k, d) * wave(k, ph2)) @ q0; o.keyframe_insert("rotation_quaternion", frame=k)
    print("stirring", len(things), flush=True)


Ground.air = _air


def _fill(s, sun):
    """Some sun further on, so the way up to the trees isn't one dark patch."""
    S = Vector(sun).normalized()
    for x, y, e, w in ((-.25, 1.15, 420, 34), (.75, 2.1, 520, 30)):
        l = D.lights.new("further sun", "SPOT"); l.energy = e; l.color = (1, .82, .56); l.spot_size = math.radians(w); l.spot_blend = 1.; l.shadow_soft_size = .03
        o = D.objects.new("further sun", l); s.sc.collection.objects.link(o); z = float(s.gz(s.L[0] + x, s.L[1] + y)[1].z); o.location = Vector((s.L[0] + x, s.L[1] + y, z)) + S * 2.6; o.rotation_euler = S.to_track_quat("Z", "Y").to_euler()


Ground.fill = _fill


def rest(G, yaw, w=.05, h=.032):
    """How the tape lies: on its highest points, tilted the way they lie, sunk a little into the moss."""
    X, Y = np.meshgrid(np.linspace(-w, w, 41), np.linspace(-h, h, 27)); c, s_ = math.cos(yaw), math.sin(yaw); x, y = X * c - Y * s_, X * s_ + Y * c; Z = G.z(x, y); A = np.c_[x.ravel(), y.ravel(), np.ones(x.size)]; W = np.ones(x.size); z = Z.ravel()
    for _ in range(12): p = np.linalg.lstsq(A * W[:, None], z * W, rcond=None)[0]; e = z - A @ p; W = np.where(e > np.percentile(e, 60), 1., .12)
    return Vector((-p[0], -p[1], 1)).normalized(), float(p[2] + np.percentile(z - A @ p, 93))
