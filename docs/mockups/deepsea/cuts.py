import bpy,math,os,numpy as np
from mathutils import Matrix,Euler
bpy.ops.wm.open_mainfile(filepath='sea.blend'); s=bpy.context.scene; ME={}
for m in bpy.data.meshes:
    b=m.name.split('.')[0]
    if b in('stag','fan','brain','tubes','anem','blade','table'): ME.setdefault(b,[]).append(m)
for o in list(s.objects):
    if o.type!='CAMERA' and o.name!='sun': bpy.data.objects.remove(o)
s.render.engine='CYCLES'; cy=s.cycles; cy.samples=24; cy.use_denoising=True; s.render.film_transparent=True; s.view_settings.view_transform='Standard'
if hasattr(s.render.image_settings,'media_type'): s.render.image_settings.media_type='IMAGE'
s.render.image_settings.file_format='PNG'; s.render.image_settings.color_mode='RGBA'; s.render.image_settings.color_depth='16'; s.render.resolution_x=s.render.resolution_y=320
bpy.data.lights['sun'].energy=4; w=s.world.node_tree.nodes['Background'].inputs; w[0].default_value=(.45,.62,.72,1); w[1].default_value=.8; c=s.camera; c.data.type='ORTHO'; os.makedirs('sp2/cut',exist_ok=True)
for k,L in ME.items():
    for i,m in enumerate(L):
        o=bpy.data.objects.new('x',m); s.collection.objects.link(o); V=np.array([v.co[:] for v in m.vertices]); lo,hi=V.min(0),V.max(0); H=max(hi[2],(hi[0]-lo[0])); c.data.ortho_scale=H*1.08; c.matrix_world=Matrix.Translation(((hi[0]+lo[0])/2,-8,H*.50))@Euler((math.pi/2,0,0)).to_matrix().to_4x4(); s.render.filepath=os.path.abspath(f'sp2/cut/{k}{i}.png'); bpy.ops.render.render(write_still=True); bpy.data.objects.remove(o)
