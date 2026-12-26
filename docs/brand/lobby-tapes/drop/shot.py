"""The new opening: a real-size tape is dropped on the forest floor, the camera waits, then rises and pans up into the walk.

  python3 shot.py <first> <last> <step>        run from the forest's working folder (forest.blend, cam.py, spots.py)
Settings: W=640 SPP=8 OUT=folder WAIT=1 (the camera stays where it stopped: for the loop behind the choice, pictures HOLD to HOLD + LOOP) POSES=poses.npy FALL=fall.npy TAPE=mixtape SCENE=forest.blend
Writes OUT/0000.exr ... (light and distance, no mist yet; join.py adds that) and OUT/cams.npy (where the camera is).
The clock is the film's: 30 pictures a second. The walk's first picture (240 in the film) is picture WALK here.
"""
import math, os, sys
import bpy, numpy as np
from mathutils import Matrix, Quaternion, Vector
sys.path[:0] = [os.getcwd()]
import cam, spots
HERE = os.path.dirname(os.path.abspath(__file__)); E = os.environ.get
sys.path[:0] = [HERE]
from timing import *
LAND = Vector((-4.335, -6.825)); FLOOR = float(E("FLOOR", .3657)); DOWN = float(E("DOWN", -40.))      # where it comes to rest (and how high the floor is there); how steeply the camera looks down at it
F = np.load(E("FALL")); PO = np.load(E("POSES"))[:, :5]
ease = lambda x: (lambda q: q * q * q * (q * (6 * q - 15) + 10))(min(1., max(0., x)))


import hand
pose, shake = hand.build(LAND, FLOOR, DOWN, PO[240:])


if __name__ == "__main__":
    a, b, st = map(int, sys.argv[1:4]); W, SPP, OUT = int(E("W", 640)), int(E("SPP", 8)), E("OUT", "shot"); os.makedirs(OUT, exist_ok=True)
    if not E("WAIT"): np.save(OUT + "/cams.npy", np.array([np.r_[pose(k), shake(k)] for k in range(LEVEL + 110)]))
    bpy.ops.wm.open_mainfile(filepath=E("SCENE", "forest.blend")); s = bpy.context.scene; c = s.camera; ground = bpy.data.objects["ground"]; g = np.random.default_rng(12)
    from mathutils.bvhtree import BVHTree
    vs = [v.co.copy() for v in ground.data.vertices]; near = lambda v: (v.xy - LAND).length < 4      # a copy of the floor to measure on: asking Blender itself re-checks all 20,000 objects each time
    tree = BVHTree.FromPolygons(vs, [tuple(q.vertices) for q in ground.data.polygons if near(vs[q.vertices[0]])])
    gz = lambda x, y: (lambda h: (h[0] is not None, h[0], h[1]))(tree.ray_cast(Vector((x, y, 5)), Vector((0, 0, -1))))
    if "hut" in bpy.data.collections:              # the scene of the walk: same lamps, same glade, same gaps in the leaves as its own renders (setup/hut/hutr.py, film4k/mk.py)
        for n_, e_ in dict(hutfront=112, hutfire=70, hutfill=92, porch=115, porch2=85, fire=0).items():
            if n_ in bpy.data.lights: bpy.data.lights[n_].energy = e_
        for q_ in bpy.data.materials["hutember"].node_tree.nodes:
            if q_.type == "BSDF_PRINCIPLED": q_.inputs["Emission Strength"].default_value = 7.
        for m_ in bpy.data.materials: m_.cycles.emission_sampling = "NONE"
        import cv2; im = next(i for i in bpy.data.images if "gobo" in i.name.lower()); w_, h_ = im.size; q_ = cv2.resize(np.load(E("GOBO", "../setup/gobo2.npy")).astype(np.float32), (w_, h_))[::-1]; im.pixels.foreach_set(np.dstack([q_, q_, q_, np.ones_like(q_)]).ravel().astype(np.float32)); im.update(); im.pack()
    import ground as close; YAW = math.radians(9); G = close.Ground(s, g, gz, LAND); n, z0 = close.rest(G, YAW); z0 += .0042; print("floor", round(z0, 4), "used", FLOOR, "tilt", round(math.degrees(n.angle(Vector((0, 0, 1)))), 1), flush=True)
    # the tape, 10 cm wide
    with bpy.data.libraries.load(os.path.join(HERE, "..", E("TAPE", "mixtape") + ".blend")) as (src, dst): dst.objects = [n for n in src.objects if n.split(".")[0] not in ("Plane", "Area", "Cam")]
    box = bpy.data.collections.new("Lobby Tapes"); s.collection.children.link(box)
    for o in dst.objects: box.objects.link(o)
    tape = next(o for o in dst.objects if o.name.split(".")[0] == "Tape"); tape.rotation_mode = "QUATERNION"; tape.scale = (.001,) * 3
    lean = Vector((0, 0, 1)).rotation_difference(n)      # it lies the way the floor slopes
    for m in {q.material for o in dst.objects for q in o.material_slots if q.material}:      # in daylight the studio shine is too much
        b_ = m.node_tree.nodes.get("Principled BSDF")
        if not b_: continue
        t_ = m.node_tree; N_ = close.node; co = N_(t_, "TexCoord").outputs["Object"]
        if m.name.startswith("Shell"):             # handled plastic: faint grain, smudges and hairline scratches
            fine = N_(t_, "TexNoise", [("Vector", co), ("Scale", 3.2), ("Detail", 3.)]); smudge = N_(t_, "TexNoise", [("Vector", co), ("Scale", .07), ("Detail", 5.)]); hair = N_(t_, "Mapping", [("Vector", co), ("Scale", (.05, 2.6, 1)), ("Rotation", (0, 0, .5))]); scr = N_(t_, "TexNoise", [("Vector", hair.outputs[0]), ("Scale", 1.), ("Detail", 2.)]); sr = N_(t_, "MapRange", [(0, scr.outputs[0]), (1, .68), (2, .74)])
            ro = N_(t_, "MapRange", [(0, smudge.outputs[0]), (1, .35), (2, .7), (3, .34), (4, .58)]); ad = N_(t_, "Math", [(0, ro.outputs[0]), (1, sr.outputs[0])], operation="MAXIMUM"); t_.links.new(ad.outputs[0], b_.inputs["Roughness"]); bu = N_(t_, "Bump", [("Height", fine.outputs[0]), ("Strength", .10), ("Distance", .08)]); t_.links.new(bu.outputs[0], b_.inputs["Normal"]); b_.inputs["Coat Weight"].default_value = 0; b_.inputs["Specular IOR Level"].default_value = .5
        if m.name.startswith("Shell"):             # pale where hands and pockets rubbed the edges, dust that stayed
            C_ = tuple(b_.inputs["Base Color"].default_value); xyz = N_(t_, "SeparateXYZ", [("Vector", co)]); far_ = lambda q, lim: N_(t_, "Math", [(0, lim), (1, N_(t_, "Math", [(0, q)], operation="ABSOLUTE").outputs[0])], operation="SUBTRACT").outputs[0]
            ed = N_(t_, "Math", [(0, far_(xyz.outputs[0], 50.)), (1, far_(xyz.outputs[1], 32.))], operation="MINIMUM"); en = N_(t_, "TexNoise", [("Vector", co), ("Scale", .42), ("Detail", 7.), ("Roughness", .65)]); th_ = N_(t_, "MapRange", [(0, en.outputs[0]), (1, .42), (2, .72), (3, .15), (4, 2.6)]); df = N_(t_, "Math", [(0, th_.outputs[0]), (1, ed.outputs[0])], operation="SUBTRACT"); wr = N_(t_, "MapRange", [(0, df.outputs[0]), (1, 0.), (2, .8), (3, 0.), (4, .55)])
            pale = N_(t_, "Mix", [(0, wr.outputs[0]), (6, C_), (7, (.20, .185, .165, 1))], data_type="RGBA"); sm = N_(t_, "MapRange", [(0, sr.outputs[0]), (3, 0.), (4, .35)]); hl = N_(t_, "Mix", [(0, sm.outputs[0]), (6, pale.outputs[2]), (7, (.17, .16, .15, 1))], data_type="RGBA")
            du = N_(t_, "TexNoise", [("Vector", co), ("Scale", .16), ("Detail", 9.), ("Roughness", .75)]); dr = N_(t_, "MapRange", [(0, du.outputs[0]), (1, .5), (2, .78), (3, 0.), (4, .38)]); dd = N_(t_, "Mix", [(0, dr.outputs[0]), (6, hl.outputs[2]), (7, (.20, .16, .11, 1))], data_type="RGBA"); t_.links.new(dd.outputs[2], b_.inputs["Base Color"])
        if m.name.startswith("Screw"): rn = N_(t_, "TexNoise", [("Vector", co), ("Scale", 1.6), ("Detail", 6.)]); rs = N_(t_, "MapRange", [(0, rn.outputs[0]), (1, .45), (2, .62)]); rc = N_(t_, "Mix", [(0, rs.outputs[0]), (6, (.42, .41, .40, 1)), (7, (.16, .075, .035, 1))], data_type="RGBA"); t_.links.new(rc.outputs[2], b_.inputs["Base Color"]); b_.inputs["Roughness"].default_value = .5; me_ = N_(t_, "MapRange", [(0, rs.outputs[0]), (3, 1.), (4, .15)]); t_.links.new(me_.outputs[0], b_.inputs["Metallic"])
        if m.name.startswith("Hub"):               # white plastic goes yellow, and dirt stays in the corners
            hn = N_(t_, "TexNoise", [("Vector", co), ("Scale", .55), ("Detail", 7.), ("Roughness", .7)]); hm = N_(t_, "MapRange", [(0, hn.outputs[0]), (1, .40), (2, .72)]); ao_ = N_(t_, "AmbientOcclusion", [("Distance", .0016)]); hd = N_(t_, "MapRange", [(0, ao_.outputs["AO"]), (1, .35), (2, .95), (3, .75), (4, 0.)])
            h1 = N_(t_, "Mix", [(0, hm.outputs[0]), (6, (.56, .47, .32, 1)), (7, (.40, .31, .19, 1))], data_type="RGBA"); h2 = N_(t_, "Mix", [(0, hd.outputs[0]), (6, h1.outputs[2]), (7, (.10, .070, .040, 1))], data_type="RGBA"); t_.links.new(h2.outputs[2], b_.inputs["Base Color"]); b_.inputs["Roughness"].default_value = .55
        if m.name.startswith("Paper"):             # paper with a little tooth, a bit handled
            l_ = b_.inputs["Base Color"].links[0]; worn_ = os.path.join(HERE, "label-worn.jpg")
            if E("TAPE", "mixtape") == "mixtape" and os.path.exists(worn_): l_.from_node.image = bpy.data.images.load(worn_)
            dirt = N_(t_, "TexNoise", [("Vector", co), ("Scale", .11), ("Detail", 8.)]); dm = N_(t_, "MapRange", [(0, dirt.outputs[0]), (1, .3), (2, .7), (3, .60), (4, .76)]); x_ = N_(t_, "HueSaturation", [("Color", l_.from_socket), ("Value", dm.outputs[0]), ("Saturation", .92)]); t_.links.new(x_.outputs[0], b_.inputs["Base Color"])
            fi = N_(t_, "TexNoise", [("Vector", co), ("Scale", 5.), ("Detail", 4.)]); bu = N_(t_, "Bump", [("Height", fi.outputs[0]), ("Strength", .12), ("Distance", .06)]); t_.links.new(bu.outputs[0], b_.inputs["Normal"])
    last = None; TOUCH = float(np.load(E("FALL").replace(".npy", "_hit.npy"))); row = lambda k: (TOUCH + (k - HIT) / 30) * 120      # fall.npy has 120 rows a second
    for k in np.arange(0, HIT + 48, .25):          # four times a picture: a bounce is over quickly
        t_ = min(max(row(k), 0), len(F) - 1.001); i_, w_ = int(t_), t_ % 1; r = F[i_].copy(); r1 = F[i_ + 1] * np.r_[1, 1, 1, np.full(4, 1. if F[i_, 3:] @ F[i_ + 1, 3:] >= 0 else -1.)]; r = r * (1 - w_) + r1 * w_; r[3:] /= np.linalg.norm(r[3:])
        r[:2] *= -1; half = Quaternion((0, 0, 1), math.pi); q = lean @ half @ Quaternion(r[3:]) @ half; q = -q if last and q.dot(last) < 0 else q; last = q.copy()      # turned half round, so it comes in from the far side and not past the camera
        p = lean @ Vector((r[0], r[1], 0)); tape.location = (LAND.x + p.x, LAND.y + p.y, z0 + p.z + r[2] - .0055 + .001); tape.rotation_quaternion = q
        if row(k) <= 0: tape.location.z += 3
        tape.keyframe_insert("location", frame=k); tape.keyframe_insert("rotation_quaternion", frame=k)
    for o in dst.objects:                         # no sliding in from its hiding place
        if o is tape and o.animation_data:
            act = o.animation_data.action; fc = act.layers[0].strips[0].channelbags[0].fcurves if hasattr(act, "layers") else act.fcurves
            for u in fc:
                for m in u.keyframe_points: m.interpolation = "CONSTANT" if row(m.co.x) <= 0 else "LINEAR"
    # what lies around it. The leaves it hits jump away
    under = lambda x, y: (np.abs(x * math.cos(YAW) + y * math.sin(YAW)) < .050) & (np.abs(-x * math.sin(YAW) + y * math.cos(YAW)) < .032); keep = lambda x, y: (abs(x * math.cos(YAW) + y * math.sin(YAW)) < .062) and (abs(-x * math.sin(YAW) + y * math.cos(YAW)) < .044)
    G.floor(); G.strands(int(E("MOSS", 90000)), under); G.needles(under=under); G.scans(keep); loose = G.leaves(int(E("LEAVES", 150)), keep); sun_ = G.beam(cam.SUN, float(E("BEAM", 1))); G.fill(cam.SUN)
    for o in list(s.objects):                      # the forest's own small things here are too coarse this close
        if o.type == "MESH" and o.name.startswith("s.") and (o.location.xy - LAND).length < .75: o.hide_render = True
    for name, before in (("moss standing", True), ("moss pressed", False)):
        o = s.objects[name]
        for k in (0, HIT + 12): o.hide_render = (k > 0) == before; o.keyframe_insert("hide_render", frame=k)
    hit = HIT; I = LAND - Vector(F[int(TOUCH * 120)][:2])
    for o in loose:
        d = (o.location.xy - I).length
        if d > .13 or E("STILL"): continue
        p, tilt = o.location.copy(), o.rotation_quaternion.copy(); v = Vector(((p.x - I.x) / (d + .02) * g.uniform(.15, .5), (p.y - I.y) / (d + .02) * g.uniform(.15, .5), g.uniform(.45, 1.15) * (1 - d / .19))); ax = Vector(g.normal(size=3)).normalized(); sp = g.uniform(3, 9); L = max(2 * v.z / 7., .04)
        for k in range(hit - 1, hit + 30):
            t = min(max((k - hit) / 30, 0), L); e = 1 - (1 - t / L) ** 1.5; o.location = p + Vector((v.x * L * e, v.y * L * e, max(v.z * t - 3.5 * t * t, 0))); turn = sp * L * e
            o.rotation_quaternion = Quaternion((0, 0, 1), turn * ax.z) @ Quaternion(ax, math.sin(math.pi * t / L) * min(sp * .12, .8)) @ tilt; o.keyframe_insert("location", frame=k); o.keyframe_insert("rotation_quaternion", frame=k)
    G.air(sun_, loose, -3, max(LEVEL, HOLD + LOOP) + 6, LOOP)
    # camera: the walk's own lens
    c.data.sensor_fit = "VERTICAL"; c.data.sensor_height = 36 * 9 / 16; c.rotation_mode = "QUATERNION"; c.data.clip_start = .02; c.data.dof.use_dof = True; last = None
    for k in range(a - 1, b + 2):
        q = pose(min(max(k, 0), HOLD) if E("WAIT") else max(k, 0)); p, r, U, f = spots.basis(q[:5]); ro = math.radians(q[5]); r, U = r * math.cos(ro) + U * math.sin(ro), U * math.cos(ro) - r * math.sin(ro); dist = float(np.linalg.norm(p - np.array([LAND.x, LAND.y, z0 + .005]))); M = Matrix.Identity(4)
        for i in range(3): M[i][0], M[i][1], M[i][2], M[i][3] = r[i], U[i], -f[i], p[i]
        c.location = M.translation; q = M.to_quaternion(); q = -q if last and q.dot(last) < 0 else q; last = q.copy(); c.rotation_quaternion = q; u = 0. if E("WAIT") else ease((k - HOLD) / 40)
        c.data.dof.focus_distance = dist + focus(k) * (1 - u) + 8 * u; c.data.dof.aperture_fstop = float(E("FSTOP", 5.6)) + 40 * u
        c.keyframe_insert("location", frame=k); c.keyframe_insert("rotation_quaternion", frame=k); c.data.dof.keyframe_insert("focus_distance", frame=k); c.data.dof.keyframe_insert("aperture_fstop", frame=k)
    print("scene ready", flush=True)
    s.render.engine = "CYCLES"; cy = s.cycles; cy.samples = SPP; cy.use_denoising = True; cy.denoiser = "OPENIMAGEDENOISE"; cy.denoising_prefilter = "ACCURATE" if SPP > 24 else "FAST"; cy.denoising_input_passes = "RGB_ALBEDO_NORMAL"; cy.max_bounces = 5; cy.diffuse_bounces = 2; cy.glossy_bounces = 1
    cy.transmission_bounces = 3; cy.transparent_max_bounces = 12; cy.sample_clamp_indirect = 4; cy.caustics_reflective = cy.caustics_refractive = False; cy.use_adaptive_sampling = True; cy.adaptive_threshold = .03 if SPP < 24 else .01
    R = s.render; R.use_persistent_data = True; R.use_motion_blur = True; R.motion_blur_shutter = .5; R.resolution_x, R.resolution_y, R.resolution_percentage = W, round(W * .6), 100
    s.view_layers[0].use_pass_mist = True; m = s.world.mist_settings; m.start = 0; m.depth = 80; m.falloff = "INVERSE_QUADRATIC"
    R.image_settings.media_type = "MULTI_LAYER_IMAGE"; R.image_settings.file_format = "OPEN_EXR_MULTILAYER"; R.image_settings.color_depth = "16"
    for k in range(a, b + 1, st):
        o = f"{OUT}/{'wait' if E('WAIT') else ''}{k:04d}.exr"
        if os.path.exists(o): continue
        s.frame_set(k); R.filepath = o; bpy.ops.render.render(write_still=True); print("DONE", k, flush=True)
