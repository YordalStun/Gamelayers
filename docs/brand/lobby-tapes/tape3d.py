"""Build a 3D cassette in Blender from the logo's own numbers and render it.

  python3 tape3d.py <concept> <label.png> <out prefix> [--shot hero|screen] [--frames N] [--size WxH] [--samples N] [--blend file]

Runs with the bpy module (pip install bpy) or: blender -b -P tape3d.py -- <same arguments>.
With --frames the reels turn and the loop is seamless.
With --act drop|bop|flip|mash the whole tape performs instead (each act sets its own length).
"""
import argparse, math, os, sys
import bpy
from mathutils import Vector
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import logos as L

ap = argparse.ArgumentParser()
ap.add_argument("concept", choices=L.CONCEPTS); ap.add_argument("label"); ap.add_argument("out")
ap.add_argument("--shot", default="hero"); ap.add_argument("--frames", type=int, default=0)
ap.add_argument("--size", default="1600x1100"); ap.add_argument("--samples", type=int, default=96); ap.add_argument("--blend"); ap.add_argument("--act", choices=["drop", "bop", "flip", "mash"])
a = ap.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:])
C = L.CONCEPTS[a.concept]
BACK = {"mixtape": "#e8763a", "layers": "#ff5fa2", "play": "#ffc53a", "player-two": "#3a5bd9"}[a.concept]

bpy.ops.wm.read_factory_settings(use_empty=True)
sc = bpy.context.scene


def lin(h):
    v = [int(h[i:i + 2], 16) / 255 for i in (1, 3, 5)]
    return [x / 12.92 if x <= .04045 else ((x + .055) / 1.055) ** 2.4 for x in v] + [1]


def mat(name, col, rough=.4, **kw):
    m = bpy.data.materials.new(name); m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = lin(col); b.inputs["Roughness"].default_value = rough
    for k, v in kw.items():
        b.inputs[k.replace("_", " ")].default_value = v
    return m


root = bpy.data.objects.new("Tape", None); sc.collection.objects.link(root)


def add(name, data, m, parent=root, loc=(0, 0, 0)):
    o = bpy.data.objects.new(name, data); sc.collection.objects.link(o)
    o.parent = parent; o.location = loc
    if m: data.materials.append(m)
    return o


def circle(x, y, r, n=72):
    return [(x + r * math.cos(t * 2 * math.pi / n), y + r * math.sin(t * 2 * math.pi / n)) for t in range(n)]


def rrect(x0, y0, x1, y1, r, n=10):
    out = []
    for cx, cy, s in [(x1 - r, y1 - r, 0), (x0 + r, y1 - r, 90), (x0 + r, y0 + r, 180), (x1 - r, y0 + r, 270)]:
        for i in range(n + 1):
            t = math.radians(s + 90 * i / n); out.append((cx + r * math.cos(t), cy + r * math.sin(t)))
    return out


def plate(name, loops, z0, z1, m, bevel=0, parent=root, loc=(0, 0)):
    """Flat shape with holes, thickness z0..z1. Loops use the logo's y-down units."""
    cu = bpy.data.curves.new(name, "CURVE"); cu.dimensions = "2D"; cu.fill_mode = "BOTH"
    cu.extrude = max((z1 - z0) / 2 - bevel, 0.0001); cu.bevel_depth = bevel; cu.bevel_resolution = 4; cu.offset = -bevel
    for pts in loops:
        s = cu.splines.new("POLY"); s.points.add(len(pts) - 1); s.use_cyclic_u = True
        for p, (x, y) in zip(s.points, pts): p.co = (x, -y, 0, 1)
    return add(name, cu, m, parent, (loc[0], -loc[1], (z0 + z1) / 2))


def hole_loops(grow=0):
    return [rrect(h[1] - grow, h[2] - grow, h[3] + grow, h[4] + grow, h[5] + grow) if h[0] == "rect"
            else circle(h[1], h[2], h[3] + grow) for h in L.holes(a.concept)]


wide = C["window"] == "wide"
ry = L.REEL_Y - (1.4 if wide else 0)
shell = mat("Shell", C["shell"], .32, Coat_Weight=.12); trap = mat("Shell raised", C["trap"], .4, Coat_Weight=.1)
well = mat("Well", C["well"], .8, Specular_IOR_Level=.1); hubm = mat("Hub", C["hub"], .35); pack = mat("Tape", C["pack"], .45, Specular_IOR_Level=.3)
steel = mat("Screw", "#b9b9bd", .3, Metallic=1.0)

# Shell: back, front with openings, raised head block
plate("Shell back", [rrect(-50, -32, 50, 32, 4)], -5, 0, shell, .5)
plate("Shell front", [rrect(-50, -32, 50, 32, 4)] + hole_loops(.0), .1, 4, shell, .5)
plate("Well", [rrect(-40, -20, 40, 17, 2)], 0, .3, well)
plate("Head block", [L.TRAP[:2] + [(35, 31.4), (-35, 31.4)]], 3, 5.4, trap, .5)
for x, y, r in [(-24, 27, 1.7), (24, 27, 1.7), (-10, 28, 1.3), (10, 28, 1.3)]:
    plate("Guide hole", [circle(x, y, r)], 5.3, 5.42, well)
for x, y in [(-47.4, -29.4), (47.4, -29.4), (-47.2, 29.2), (47.2, 29.2)]:
    plate("Screw", [circle(x, y, 1.25)], 3.8, 4.15, steel, .12)
    for w, h in ((.9, .18), (.18, .9)):
        plate("Screw slot", [rrect(x - w, y - h, x + w, y + h, .1)], 4.1, 4.17, well)

# Paper label: planar UVs, so the logo artwork lands exactly where it was drawn
lab = plate("Label", [rrect(*L.LABEL, 3)] + hole_loops(.35), 3.95, 4.12, None)
bpy.context.view_layer.objects.active = lab; lab.select_set(True); bpy.ops.object.convert(target="MESH")
lab = bpy.context.view_layer.objects.active; me = lab.data
uv = me.uv_layers.new(name="UV") if not me.uv_layers else me.uv_layers[0]
for lp in me.loops:
    v = me.vertices[lp.vertex_index].co; uv.data[lp.index].uv = ((v.x + 50) / 100, (v.y + 32) / 64)
pm = mat("Paper", "#ffffff", .8, Specular_IOR_Level=.15); nt = pm.node_tree
tx = nt.nodes.new("ShaderNodeTexImage"); tx.image = bpy.data.images.load(os.path.abspath(a.label))
if a.blend: tx.image.pack()
nt.links.new(tx.outputs["Color"], nt.nodes["Principled BSDF"].inputs["Base Color"])
me.materials.clear(); me.materials.append(pm)

# Reels
reels, keys = [], {}
for side, kind in zip((-1, 1), C["hubs"]):
    pivot = bpy.data.objects.new("Reel", None); sc.collection.objects.link(pivot); pivot.parent = root
    pivot.location = (side * L.REEL_X, -ry, 0); reels.append(pivot)
    if wide:
        R = 15 if side < 0 else 9.5
        plate("Tape pack", [circle(0, 0, R, 128)], .4, 2.2, pack, .15, pivot)
        for k in range(1, 5):                      # wound edge rings catch the light
            rr = 6 + (R - 6) * k / 5
            plate("Wind", [circle(0, 0, rr + .1, 96), circle(0, 0, rr, 96)], 2.1, 2.24, well, 0, pivot)
    if kind == "teeth":
        r = 5.6
        plate("Hub ring", [circle(0, 0, r), circle(0, 0, r * .68)], .3, 3.2, hubm, .25, pivot)
        for i in range(6):
            o = plate("Tooth", [rrect(-.7, -r * .8, .7, -r * .38, .15)], .3, 3, hubm, .12, pivot); o.rotation_euler.z = i * math.pi / 3
        if wide: plate("Hub floor", [circle(0, 0, r * .68)], 2.15, 2.3, well, 0, pivot)
    if kind == "dpad":
        s, t = 7, 2.4
        plate("D-pad", [[(-t, -s), (t, -s), (t, -t), (s, -t), (s, t), (t, t), (t, s), (-t, s), (-t, t), (-s, t), (-s, -t), (-t, -t)]], .3, 5, hubm, .45, pivot); keys["dpad"] = pivot
    if kind == "buttons":
        for i, col in enumerate(L.BUTTONS):
            t = math.radians(i * 90 - 90)
            keys[i] = plate("Button", [circle(4.8 * math.cos(t), 4.8 * math.sin(t), 2.7)], .3, 4.8, mat("Button", col, .22, Coat_Weight=.6), .5, pivot)
if wide:
    for y in (15.5,):
        plate("Tape run", [rrect(-34, y, 34, y + .3, .1)], .5, 2, pack)
    gl = mat("Window", "#ffffff", .04, Alpha=.03)
    x0, y0, x1, y1 = L.holes(a.concept)[0][1:5]
    plate("Window", [rrect(x0, y0, x1, y1, 1.6)], 3.3, 3.5, gl)

# Set: seamless coloured backdrop, big soft key, rim strip
back = mat("Backdrop", BACK, .75)
bpy.ops.mesh.primitive_plane_add(size=3000, location=(0, 0, -9 if a.shot == "hero" else -16)); bpy.context.object.data.materials.append(back)
w = bpy.data.worlds.new("World"); sc.world = w; w.use_nodes = True
w.node_tree.nodes["Background"].inputs[0].default_value = (1, 1, 1, 1); w.node_tree.nodes["Background"].inputs[1].default_value = .33


def area(loc, size, power, target=(0, 0, 0)):
    d = bpy.data.lights.new("Area", "AREA"); d.shape = "RECTANGLE"; d.size, d.size_y = size; d.energy = power
    o = bpy.data.objects.new("Area", d); sc.collection.objects.link(o); o.location = loc
    o.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()


area((-150, 90, 120), (70, 70), 330000)
area((160, 60, 50), (20, 120), 60000)

cd = bpy.data.cameras.new("Cam"); cam = bpy.data.objects.new("Cam", cd); sc.collection.objects.link(cam); sc.camera = cam
cd.clip_end = 5000; cd.lens = 70
if a.shot == "hero":
    loc, aim = (32, -128, 194), (0, -3, 0); root.rotation_euler = (0, 0, math.radians(7))
else:
    loc, aim = ((0, -58, 300), (0, 3, 0)) if a.act else ((0, -46, 235), (0, 0, 0))
cam.location = loc; cam.rotation_euler = (Vector(aim) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()



def ease(t):
    t = min(max(t, 0), 1); return t * t * (3 - 2 * t)


def act_pose(kind, f, n):
    """Tape position, rotation (degrees) and scale at frame f of n."""
    t = f / n; loc, rot, sca = [0, 0, 0], [0, 0, 0], [1, 1, 1]
    if kind == "drop":                             # flies in, lands, bounces twice, holds, hops out
        if f < 9:
            u = 1 - (f / 9) ** 1.6; loc = [-45 * u, 118 * u, 55 * u]; rot = [-50 * u, 30 * u, 75 * u]
        elif f < 17:
            u = (f - 9) / 8; h = 4 * u * (1 - u); loc[2] = 34 * h; rot = [9 * h, -7 * h, -9 * h]
        elif f < 22:
            u = (f - 17) / 5; h = 4 * u * (1 - u); loc[2] = 9 * h; rot = [0, 3 * h, 3 * h]
        if f in (9, 17): sca = [1.06, 1.05, .7]
        if f > n - 9:
            u = (f - (n - 9)) / 9; u = u * u - .1 * math.sin(u * math.pi); loc = [50 * u, 125 * u, 50 * u]; rot = [-30 * u, 0, -40 * u]
    if kind == "bop":                              # two beats: lean left, lean right, squash on the beat
        b = 2 * math.pi * t; hop = abs(math.sin(b))
        loc = [7 * math.sin(b), 9 * hop - 4, 14 * hop]; rot = [0, 13 * math.sin(b), -9 * math.sin(b)]
        q = (1 - hop) ** 3; sca = [1 + .07 * q, 1 - .1 * q, 1]
    if kind == "flip":                             # to side B, hold, and back to side A
        for start, base in ((2, 0), (n // 2 + 2, 180)):
            u = (f - start) / 14
            if u >= 0: rot[1] = base + 180 * ease(u)
            if 0 <= u <= 1: loc[2] = 42 * math.sin(math.pi * u); rot[2] = 10 * math.sin(math.pi * u)
    return loc, rot, sca


def bake(o, path, value, f):
    setattr(o, path, value); o.keyframe_insert(path, frame=f + 1)


if a.act:
    n = a.frames = {"drop": 42, "bop": 24, "flip": 44, "mash": 32}[a.act]
    if a.act == "flip":                            # give the tape a real side B
        side = bpy.data.objects.new("Side B", None); sc.collection.objects.link(side)
        copies = {}
        for o in list(root.children_recursive):
            if o.name.startswith("Shell back"): o.hide_render = True; continue
            copies[o] = o.copy(); sc.collection.objects.link(copies[o])
        for o, c in copies.items(): c.parent = copies.get(o.parent, side)
        side.parent = root; side.rotation_euler.y = math.pi
    if a.act == "mash":
        presses = {0: [2, 14], 1: [5, 17, 26], 2: [8, 20, 26], 3: [11, 23]}     # button: frames it is hit
        tilt = [(0, 9), (0, 9), (9, 0), (9, 0), (0, -9), (0, -9), (-9, 0), (0, 9)]
    for f in range(n + 1):
        loc, rot, sca = act_pose(a.act, f % n if a.act != "drop" else f, n)
        if a.act == "mash":
            hit = 0
            for i, times in presses.items():
                d = max([1 - abs(f - t) / 2 for t in times] + [0]); hit = max(hit, d)
                z = keys[i].get("z0", keys[i].location.z); keys[i]["z0"] = z
                bake(keys[i], "location", (keys[i].location.x, keys[i].location.y, z - 3 * d), f)
            k = math.sin(math.pi * (f % 4) / 4); tx, ty = tilt[(f // 4) % 8]
            bake(keys["dpad"], "rotation_euler", (math.radians(tx * k), math.radians(ty * k), 0), f)
            loc = [1.6 * hit, -1.2 * hit, -1.5 * hit]; rot = [0, 3 * hit - 2 * k, 1.8 * math.sin(2 * math.pi * f / 16)]
        bake(root, "location", loc, f); bake(root, "rotation_euler", [math.radians(v) for v in rot], f); bake(root, "scale", sca, f)

# Loop: teeth repeat every 60 degrees; the controller reels need a full turn
if a.frames:
    turn = -2 * math.pi / (6 if C["hubs"][0] == "teeth" and not wide else 1 if not wide else 6)
    for p in ([] if a.act == "mash" else reels):
        for f, v in ((1, 0), (a.frames + 1, turn)):
            p.rotation_euler.z = v; p.keyframe_insert("rotation_euler", index=2, frame=f)
        act = p.animation_data.action
        fcs = act.layers[0].strips[0].channelbags[0].fcurves if hasattr(act, "layers") and act.layers else act.fcurves
        for k in fcs[0].keyframe_points: k.interpolation = "LINEAR"

r = sc.render; r.engine = "CYCLES"; sc.cycles.device = "CPU"; sc.cycles.samples = a.samples; sc.cycles.use_denoising = True
sc.cycles.max_bounces = 6; r.use_persistent_data = True
r.resolution_x, r.resolution_y = map(int, a.size.split("x"))
sc.view_settings.view_transform = "Standard"; sc.view_settings.exposure = .22; r.image_settings.file_format = "PNG"; r.filepath = os.path.abspath(a.out)
sc.frame_start = 1; sc.frame_end = max(a.frames, 1); r.fps = 24
if a.blend: bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(a.blend))
bpy.ops.render.render(animation=bool(a.frames), write_still=not a.frames)
