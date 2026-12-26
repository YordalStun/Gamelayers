# A tiny stand-in for the forest (a flat floor, a camera, the sun), so the whole close-up can be tried where the scene isn't.   blender -b -P small.py -- <file.blend>
import bpy, sys
bpy.ops.wm.read_factory_settings(use_empty=True); s = bpy.context.scene
bpy.ops.mesh.primitive_grid_add(x_subdivisions=60, y_subdivisions=60, size=12, location=(-4.335, -6.825, 0)); o = bpy.context.object; o.name = 'ground'
for v in o.data.vertices: v.co.x -= 4.335; v.co.y -= 6.825; v.co.z = .3657  # the floor is measured without the object's own place
o.location = (0, 0, 0); o.data.materials.append(bpy.data.materials.new('floor'))
c = bpy.data.objects.new('Cam', bpy.data.cameras.new('Cam')); s.collection.objects.link(c); s.camera = c; s.world = bpy.data.worlds.new('World')
l = bpy.data.objects.new('Sun', bpy.data.lights.new('Sun', 'SUN')); l.data.energy = 3; l.rotation_euler = (.6, .3, 0); s.collection.objects.link(l)
bpy.ops.wm.save_as_mainfile(filepath=sys.argv[-1]); print('SMALL')
