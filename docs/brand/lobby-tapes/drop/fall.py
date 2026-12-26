"""How the tape falls: a real physics drop onto bumpy leaves, tried many times. Keeps the most natural landing with the label up.

  python3 fall.py <out.npy> [tries]       out: 120 rows a second: x y z (metres, from where it comes to rest) and qw qx qy qz
Worked out ten times life size, because the physics gets shaky with things this small.
"""
import math, sys
import bpy, numpy as np
from mathutils import Euler, Quaternion, Vector
K = 10.; FPS = 120; N = 230; out = sys.argv[1]; tries = int(sys.argv[2]) if len(sys.argv) > 2 else 60
bpy.ops.wm.read_factory_settings(use_empty=True); sc = bpy.context.scene; sc.render.fps = FPS; sc.gravity = (0, 0, -9.81 * K)
bpy.ops.rigidbody.world_add(); rw = sc.rigidbody_world; rw.substeps_per_frame = 12; rw.solver_iterations = 40; rw.point_cache.frame_end = N
g = np.random.default_rng(4); n = 90; ax = np.linspace(-9, 9, n); X, Y = np.meshgrid(ax, ax)
Z = sum(g.uniform(.4, 1) * a * np.sin(X * f * math.cos(t) + Y * f * math.sin(t) + p) for a, f, t, p in zip([.05, .05, .04, .03, .03], [1.1, 1.9, 3.1, 4.3, 5.2], g.uniform(0, 6, 5), g.uniform(0, 6, 5)))
me = bpy.data.meshes.new("floor"); i = (np.arange(n - 1)[:, None] * n + np.arange(n - 1)).ravel()
me.from_pydata(np.stack([X, Y, Z], -1).reshape(-1, 3).tolist(), [], np.stack([i, i + 1, i + n + 1, i + n], 1).tolist())


def body(name, me, kind, shape):
    o = bpy.data.objects.new(name, me); sc.collection.objects.link(o); bpy.context.view_layer.objects.active = o; o.select_set(True)
    bpy.ops.rigidbody.object_add(type=kind); o.select_set(False); r = o.rigid_body; r.collision_shape = shape; r.use_margin = True; r.collision_margin = .01; return o


fl = body("floor", me, "PASSIVE", "MESH"); fl.rigid_body.friction = .95; fl.rigid_body.restitution = .34      # moss: soft, and it grips
x, y, z = .5, .32, .055; bm = bpy.data.meshes.new("tape")
bm.from_pydata([(a * x, b * y, c * z) for a in (-1, 1) for b in (-1, 1) for c in (-1, 1)], [], [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)])
t = body("tape", bm, "ACTIVE", "BOX"); r = t.rigid_body; r.mass = .05; r.friction = .6; r.restitution = .40; r.linear_damping = .04; r.angular_damping = .12
best = None
for s in range(tries):
    q = np.random.default_rng(100 + s); t.rotation_mode = "QUATERNION"
    # let go by a hand: a short pushed start on frames 1-3 gives it its speed and its spin, then the physics takes over
    p0 = Vector((q.uniform(-.8, .8), q.uniform(-1., .3), 6.2)); v = Vector((q.uniform(-3, 3), q.uniform(-1, 4), -1.5)); r0 = Euler((q.uniform(-1.0, 1.0), q.uniform(-1.0, 1.0), q.uniform(-.7, .7))).to_quaternion(); w = Vector((q.uniform(-4.5, 4.5), q.uniform(-4.5, 4.5), q.uniform(-1.5, 1.5)))      # slips out of a hand, 60 cm up
    t.animation_data_clear(); r.kinematic = True
    for f in (1, 2, 3):
        d = (f - 1) / FPS; t.location = p0 + v * d; t.rotation_quaternion = Quaternion(w.normalized(), w.length * d) @ r0
        t.keyframe_insert("location", frame=f); t.keyframe_insert("rotation_quaternion", frame=f)
    r.kinematic = True; r.keyframe_insert("kinematic", frame=3); r.kinematic = False; r.keyframe_insert("kinematic", frame=4)
    rw.point_cache.frame_start = 1; sc.frame_set(1); R = []
    for f in range(1, N + 1):
        sc.frame_set(f); m = t.matrix_world; R.append([*m.translation, *m.to_quaternion()])
    R = np.array(R); up = Quaternion(R[-1, 3:]) @ Vector((0, 0, 1)); side = Quaternion(R[-1, 3:]) @ Vector((1, 0, 0)); yaw = math.degrees(math.atan2(side.y, side.x))
    low = np.array([(np.abs(np.array((Quaternion(a[3:]).to_matrix()))[2]) @ [x, y, z]) for a in R]); hit = int(np.argmax(R[:, 2] - low < .12)); step = np.linalg.norm(np.diff(R[:, :3], axis=0), axis=1) * FPS / K
    turn_ = np.array([2 * math.acos(min(abs(float(R[k, 3:] @ R[k + 1, 3:])), 1)) for k in range(N - 1)]); rate = np.degrees(turn_) * FPS; moving = np.where((step > .02) | (rate > 25))[0]; still = int(moving.max(initial=0)) + 1
    air = rate[5:hit].mean(); after = rate[hit + 2:]; turned = math.degrees(turn_[hit:].sum()); hop = float((R[:, 2] - low)[hit + 6:still + 1].max(initial=0)) / K; slide = float(np.linalg.norm(R[-1, :2] - R[hit, :2])) / K; T_ = (still - hit) / FPS
    # what a dropped tape looks like: one clear bounce, half a turn or a bit more, a last wobble. No whirling
    good = abs(up.z) > .97 and .42 < T_ < 1.15 and .010 < hop < .08 and 120 < turned < 420 and np.percentile(after, 97) < 1000 and slide < .16
    score = min(T_, .8) * 2 + min(hop, .055) * 25 + min(turned, 260) / 200 - np.percentile(after, 97) / 700 - slide * 3
    if good and (best is None or score > best[0]): best = (score, s, R, hit, still, up.z); print(f"try {s}: score {score:.2f}, falls {hit / FPS:.2f} s, lands at {step[hit - 3]:.1f} m/s, moves on for {T_:.2f} s, bounces {hop * 100:.0f} cm, slides {slide * 100:.0f} cm, turns {turned:.0f} deg, fastest {np.percentile(after, 97):.0f} deg/s (in the air {air:.0f})", flush=True)
# A tape is the same shape both ways up, and the floor has no direction: choose the side and the way it lies without touching the physics
R = best[2]; Qs = [Quaternion(a) for a in R[:, 3:]]
if best[5] < 0: Qs = [a @ Quaternion((1, 0, 0), math.pi) for a in Qs]
side = Qs[-1] @ Vector((1, 0, 0)); turn = Quaternion((0, 0, 1), math.radians(9) - math.atan2(side.y, side.x)); Qs = [turn @ a for a in Qs]
P = np.array([turn @ Vector(a) for a in R[:, :3]]) / K; P[:, :2] -= P[-1, :2]; P[:, 2] -= P[-1, 2] - .0055
np.save(out, np.c_[P, np.array(Qs)]); np.save(out.replace(".npy", "_hit.npy"), best[3] / FPS)
