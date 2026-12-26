"""How the tape falls: a real physics drop onto bumpy leaves, tried many times. Keeps the most natural landing with the label up.

  python3 fall.py <out.npy> [tries]       out: one row per picture (30 a second): x y z (metres, from where it comes to rest) and qw qx qy qz
Worked out ten times life size, because the physics gets shaky with things this small.
"""
import math, sys
import bpy, numpy as np
from mathutils import Euler, Quaternion, Vector
K = 10.; N = 75; out = sys.argv[1]; tries = int(sys.argv[2]) if len(sys.argv) > 2 else 60
bpy.ops.wm.read_factory_settings(use_empty=True); sc = bpy.context.scene; sc.render.fps = 30; sc.gravity = (0, 0, -9.81 * K)
bpy.ops.rigidbody.world_add(); rw = sc.rigidbody_world; rw.substeps_per_frame = 40; rw.solver_iterations = 40; rw.point_cache.frame_end = N
g = np.random.default_rng(4); n = 90; ax = np.linspace(-9, 9, n); X, Y = np.meshgrid(ax, ax)
Z = sum(g.uniform(.4, 1) * a * np.sin(X * f * math.cos(t) + Y * f * math.sin(t) + p) for a, f, t, p in zip([.05, .05, .04, .03, .03], [1.1, 1.9, 3.1, 4.3, 5.2], g.uniform(0, 6, 5), g.uniform(0, 6, 5)))
me = bpy.data.meshes.new("floor"); i = (np.arange(n - 1)[:, None] * n + np.arange(n - 1)).ravel()
me.from_pydata(np.stack([X, Y, Z], -1).reshape(-1, 3).tolist(), [], np.stack([i, i + 1, i + n + 1, i + n], 1).tolist())


def body(name, me, kind, shape):
    o = bpy.data.objects.new(name, me); sc.collection.objects.link(o); bpy.context.view_layer.objects.active = o; o.select_set(True)
    bpy.ops.rigidbody.object_add(type=kind); o.select_set(False); r = o.rigid_body; r.collision_shape = shape; r.use_margin = True; r.collision_margin = .01; return o


fl = body("floor", me, "PASSIVE", "MESH"); fl.rigid_body.friction = .75; fl.rigid_body.restitution = .30
x, y, z = .5, .32, .055; bm = bpy.data.meshes.new("tape")
bm.from_pydata([(a * x, b * y, c * z) for a in (-1, 1) for b in (-1, 1) for c in (-1, 1)], [], [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)])
t = body("tape", bm, "ACTIVE", "BOX"); r = t.rigid_body; r.mass = .05; r.friction = .6; r.restitution = .38; r.linear_damping = .05; r.angular_damping = .25
best = None
for s in range(tries):
    q = np.random.default_rng(100 + s); t.rotation_mode = "QUATERNION"
    # let go by a hand: a short pushed start on frames 1-3 gives it its speed and its spin, then the physics takes over
    p0 = Vector((q.uniform(-1.2, 1.2), q.uniform(-1.5, .4), 9.)); v = Vector((q.uniform(-2.5, 2.5), q.uniform(0, 4), -4)); r0 = Euler((q.uniform(-1.2, 1.2), q.uniform(-1.2, 1.2), q.uniform(-.7, .7))).to_quaternion(); w = Vector((q.uniform(-7, 7), q.uniform(-7, 7), q.uniform(-2, 2)))
    t.animation_data_clear(); r.kinematic = True
    for f in (1, 2, 3):
        d = (f - 1) / 30; t.location = p0 + v * d; t.rotation_quaternion = Quaternion(w.normalized(), w.length * d) @ r0
        t.keyframe_insert("location", frame=f); t.keyframe_insert("rotation_quaternion", frame=f)
    r.kinematic = True; r.keyframe_insert("kinematic", frame=3); r.kinematic = False; r.keyframe_insert("kinematic", frame=4)
    rw.point_cache.frame_start = 1; sc.frame_set(1); R = []
    for f in range(1, N + 1):
        sc.frame_set(f); m = t.matrix_world; R.append([*m.translation, *m.to_quaternion()])
    R = np.array(R); up = Quaternion(R[-1, 3:]) @ Vector((0, 0, 1)); side = Quaternion(R[-1, 3:]) @ Vector((1, 0, 0)); yaw = math.degrees(math.atan2(side.y, side.x))
    hit = int(np.argmax(R[:, 2] < .75)); still = int(np.max(np.where(np.linalg.norm(np.diff(R[:, :3], axis=0), axis=1) > .02)[0], initial=0)) + 1; slide = float(np.linalg.norm(R[-1, :2] - R[hit, :2])); hop = float(R[min(hit + 2, N - 1):, 2].max())
    spin = sum(Quaternion(R[k, 3:]).rotation_difference(Quaternion(R[k + 1, 3:])).angle if True else 0 for k in range(hit, N - 1))
    good = abs(up.z) > .97 and 8 < still - hit < 30 and hop < 2.4
    score = min(hop, 1.6) * 1.5 + min(spin, 7) * .35 - slide * .12
    if good and (best is None or score > best[0]): best = (score, s, R, hit, still, up.z); print(f"try {s}: score {score:.2f} hits at {hit}, still at {still}, bounces to {hop * 10:.0f} cm, slides {slide * 10:.0f} cm, turns {math.degrees(spin):.0f} deg", flush=True)
# A tape is the same shape both ways up, and the floor has no direction: choose the side and the way it lies without touching the physics
R = best[2]; Qs = [Quaternion(a) for a in R[:, 3:]]
if best[5] < 0: Qs = [a @ Quaternion((1, 0, 0), math.pi) for a in Qs]
side = Qs[-1] @ Vector((1, 0, 0)); turn = Quaternion((0, 0, 1), math.radians(9) - math.atan2(side.y, side.x)); Qs = [turn @ a for a in Qs]
P = np.array([turn @ Vector(a) for a in R[:, :3]]) / K; P[:, :2] -= P[-1, :2]; P[:, 2] -= P[-1, 2] - .0055
np.save(out, np.c_[P, np.array(Qs)])
