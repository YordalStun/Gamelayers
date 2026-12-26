"""Put a Lobby Tapes cassette into another Blender file, such as the forest scene of the welcome screen.

  python3 tape_into.py <scene.blend> <concept> --save <new.blend>            only add the tape and save a copy
  python3 tape_into.py forest.blend mixtape --forest --still out.png          one picture
  python3 tape_into.py forest.blend mixtape --forest --play --frames out/f-   the tape flies in between the trees and plays

Runs with the bpy module or: blender -b -P tape_into.py -- <same arguments>. The scene you give it is never changed.
The tape lands at the spot of the old logo: straight ahead of the camera, 3 m away and a little above the middle.
Everything hangs on one empty called "Tape", so it can be moved, turned and scaled as one thing. The two "Reel" empties turn the reels.
--forest uses the camera of docs/mockups/forest/cam.py (run from that folder). Without it, the scene's own camera is used.
"""
import argparse, math, os, sys
import bpy
from mathutils import Matrix, Vector
HERE = os.path.dirname(os.path.abspath(__file__))

ap = argparse.ArgumentParser()
ap.add_argument("scene"); ap.add_argument("concept"); ap.add_argument("--forest", action="store_true")
ap.add_argument("--save"); ap.add_argument("--still"); ap.add_argument("--play", action="store_true"); ap.add_argument("--frames")
ap.add_argument("--first", type=int, default=1); ap.add_argument("--last", type=int, default=96); ap.add_argument("--step", type=int, default=1)
ap.add_argument("--window", action="store_true", help="draw the scene once and then only the part around the tape (much faster)")
ap.add_argument("--size", default="1280x768"); ap.add_argument("--samples", type=int, default=48)
ap.add_argument("--distance", type=float, default=3.0); ap.add_argument("--width", type=float, default=1.15, help="width of the tape in metres")
ap.add_argument("--key", type=float, default=46, help="soft light on the front of the tape, in watts; 0 for none")
ap.add_argument("--exposure", type=float, default=0.0)
a = ap.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:])

bpy.ops.wm.open_mainfile(filepath=os.path.abspath(a.scene))
sc = bpy.context.scene; cam = sc.camera
sc.render.resolution_x, sc.render.resolution_y = map(int, a.size.split("x")); sc.render.resolution_percentage = 100
if a.forest:
    sys.path.insert(0, os.getcwd()); import cam as path
    p, r, U, f = path.basis(0.0); M = Matrix.Identity(4)
    for i in range(3): M[i][0] = r[i]; M[i][1] = U[i]; M[i][2] = -f[i]; M[i][3] = p[i]
    cam.matrix_world = M; cam.data.sensor_fit = "VERTICAL"; cam.data.sensor_height = 36 * 9 / 16
bpy.context.view_layer.update()

# Bring the tape in, without the studio it was photographed in
with bpy.data.libraries.load(os.path.join(HERE, a.concept + ".blend")) as (src, dst):
    dst.objects = [n for n in src.objects if n.split(".")[0] not in ("Plane", "Area", "Cam")]
box = bpy.data.collections.new("Lobby Tapes"); sc.collection.children.link(box)
for o in dst.objects: box.objects.link(o)
tape = next(o for o in dst.objects if o.name.split(".")[0] == "Tape")
reels = [o for o in dst.objects if o.name.split(".")[0] == "Reel"]
bpy.context.view_layer.update()

W = cam.matrix_world.copy(); right, up, back = (W.col[i].to_3d().normalized() for i in range(3)); eye = W.translation
lens = cam.data.lens / (cam.data.sensor_height if cam.data.sensor_fit == "VERTICAL" else cam.data.sensor_width * sc.render.resolution_y / sc.render.resolution_x)
face = Matrix((right, up, back)).transposed().to_quaternion()


def spot(x, y, d):
    """A place in the picture (0..1 from the top left) and a distance in metres, as a point in the scene."""
    return eye + (-back + right * (x - .5) * sc.render.resolution_x / sc.render.resolution_y / lens + up * (.5 - y) / lens) * d


def pose(x, y, d, yaw=0., pitch=0., roll=0.):
    tape.rotation_mode = "QUATERNION"; tape.location = spot(x, y, d)
    turn = Matrix.Rotation(yaw, 4, "Y") @ Matrix.Rotation(pitch, 4, "X") @ Matrix.Rotation(roll, 4, "Z")
    tape.rotation_quaternion = face @ turn.to_quaternion(); tape.scale = (a.width / 100,) * 3


pose(.5, .42, a.distance, math.radians(-24), math.radians(-9), math.radians(-4))
if a.key:                                          # a leaf-soft light from the upper left, only as wide as it needs to be
    d = bpy.data.lights.new("Tape light", "AREA"); d.energy = a.key; d.size = 1.6; d.color = (1, .93, .80); d.cycles.is_caustics_light = False
    k = bpy.data.objects.new("Tape light", d); box.objects.link(k); k.location = spot(-.55, -.35, a.distance * .72)
    k.rotation_euler = (tape.location - k.location).to_track_quat("-Z", "Y").to_euler(); k.visible_camera = False

if a.play:                                         # flies the way the old logo's first layer flew: far right, between the trees, to the front
    last = None
    for n in range(0, 97):
        u = min(n / 40, 1); e = 1 - (1 - u) ** 3; b = math.exp(-max(n - 40, 0) / 9) * math.sin(max(n - 40, 0) * .55) if n > 40 else 0
        far = math.exp(math.log(17) * (1 - e) + math.log(a.distance) * e)
        x = .72 + (.60 - .72) * min(e * 2, 1) if e < .5 else .60 + (.5 - .60) * (e - .5) * 2
        idle = math.radians(5) * math.sin((n - 40) / 24 * math.pi / 1.2) if n > 40 else 0
        pose(x, .50 - .08 * e, far, math.radians(-24) + (1 - e) * 3.6 + idle, math.radians(-5) + .10 * b, math.radians(-3) + (1 - e) * .7 + .05 * b)
        q = tape.rotation_quaternion
        if last and q.dot(last) < 0: tape.rotation_quaternion = -q
        last = tape.rotation_quaternion.copy()
        for path_ in ("location", "rotation_quaternion"): tape.keyframe_insert(path_, frame=n)
        for o in reels: o.rotation_euler.z = -.13 * n; o.keyframe_insert("rotation_euler", index=2, frame=n)
    sc.frame_start, sc.frame_end = 1, 96; sc.render.fps = 24; sc.frame_set(60)

if a.save:
    bpy.ops.file.pack_all() if os.path.getsize(a.scene) < 50e6 else None
    bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(a.save), copy=True); print("saved", a.save)
if a.still or a.frames:
    R = sc.render; c = sc.cycles; R.engine = "CYCLES"; c.samples = a.samples; c.use_denoising = True; c.use_adaptive_sampling = True; c.adaptive_threshold = .04
    c.max_bounces = 5; c.diffuse_bounces = 2; c.glossy_bounces = 2; c.transparent_max_bounces = 12; c.sample_clamp_indirect = 4; R.use_persistent_data = True
    if hasattr(R.image_settings, "media_type"): R.image_settings.media_type = "IMAGE"
    R.image_settings.file_format = "PNG"; sc.view_settings.view_transform = "AgX"; sc.view_settings.look = "AgX - Medium High Contrast"; sc.view_settings.exposure = a.exposure
    if a.still: R.filepath = os.path.abspath(a.still); bpy.ops.render.render(write_still=True)
    def window(n):
        """Only draw the part of the picture the tape is in, blur and shadow included. plate.png has the rest."""
        P = []
        for m in (n - 1, n, n + 1):
            sc.frame_set(max(m, 0))
            for c_ in ((-50, -32), (50, -32), (50, 32), (-50, 32)):
                for z in (-6, 6):
                    v = tape.matrix_world @ Vector((*c_, z)) - eye; k = v.dot(-back); P.append((.5 + v.dot(right) / k * lens * R.resolution_y / R.resolution_x, .5 + v.dot(up) / k * lens))
        R.use_border = True; R.use_crop_to_border = False; g = .015
        R.border_min_x = max(min(x for x, _ in P) - g, 0); R.border_max_x = min(max(x for x, _ in P) + g, 1); R.border_min_y = max(min(y for _, y in P) - g, 0); R.border_max_y = min(max(y for _, y in P) + g, 1)
    if a.window:
        for o in dst.objects: o.hide_render = True
        R.image_settings.color_mode = "RGBA"; R.filepath = os.path.abspath(a.frames + "plate.png"); c.samples = a.samples * 3
        if not os.path.exists(R.filepath): bpy.ops.render.render(write_still=True)
        for o in dst.objects: o.hide_render = False
        c.samples = a.samples
    if a.frames:
        R.use_motion_blur = True; R.motion_blur_shutter = .4
        for n in range(a.first, a.last + 1, a.step):
            out = os.path.abspath(f"{a.frames}{n:04d}.png")
            if os.path.exists(out): continue
            if a.window: window(n)
            sc.frame_set(n); R.filepath = out; bpy.ops.render.render(write_still=True)
