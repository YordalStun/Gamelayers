"""TRIAL: only the light that comes out of the tape, as its own pictures. glowfilm.py lays them over the finished film, so nothing else changes.

  python3 glow.py <first> <last> <step>       same settings and folder as shot.py; writes OUT/0060.exr ... with the light and what itself shines
"""
import os, sys
HERE = os.path.dirname(os.path.abspath(__file__)); src = open(HERE + "/shot.py").read(); cut = src.index('    for k in range(a, b + 1, st):\n        o = f"{OUT}/')
new = '''
    for o in s.objects:
        if o.type == "LIGHT": o.hide_render = True; o.animation_data_clear()
    for m in bpy.data.materials:
        for q in (m.node_tree.nodes if m.node_tree else ()):
            for name in ("Emission Strength", "Strength"):
                if name in q.inputs and (q.type in ("EMISSION", "BSDF_PRINCIPLED")): [m.node_tree.links.remove(l) for l in q.inputs[name].links]; q.inputs[name].default_value = 0
    w_ = bpy.data.worlds.new("dark"); w_.use_nodes = True; [setattr(q.inputs["Strength"], "default_value", 0) for q in w_.node_tree.nodes if q.type == "BACKGROUND"]; s.world = w_
    lit = bpy.data.materials.new("inside"); lit.use_nodes = True; b_ = lit.node_tree.nodes["Principled BSDF"]; b_.inputs["Emission Color"].default_value = (1, .56, .20, 1); b_.inputs["Emission Strength"].default_value = 30; lit.cycles.emission_sampling = "FRONT"
    for o in dst.objects:
        if o.name.split(".")[0] in ("Well", "Hub floor"):
            for q in o.material_slots: q.link = "OBJECT"; q.material = lit
    for x, e in ((-21, .010), (21, .010), (0, .016)):      # what the lit air above the window gives back to the label and the moss
        l = bpy.data.lights.new("air", "POINT"); l.energy = e; l.color = (1, .60, .25); l.shadow_soft_size = .012; q = bpy.data.objects.new("air", l); s.collection.objects.link(q); q.parent = tape; q.location = (x, 2, 34); q.visible_camera = False
    s.view_layers[0].use_pass_emit = True; s.view_layers[0].use_pass_mist = False
'''
sys.argv[0] = "shot.py"; exec(compile(src[:cut] + new + src[cut:], "shot.py", "exec"), dict(__name__="__main__", __file__=HERE + "/shot.py"))
