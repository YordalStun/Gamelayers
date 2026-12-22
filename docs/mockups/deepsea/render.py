# render.py <w> <spp> <dir> name[=dx,dy,dz,yaw,pitch] ...
import bpy,sys,os,time,numpy as np
from mathutils import Matrix
import spots
bpy.ops.wm.open_mainfile(filepath='sea.blend'); s=bpy.context.scene; c=s.camera; s.render.engine='CYCLES'; cy=s.cycles; cy.device='CPU'; cy.use_denoising=True; cy.denoiser='OPENIMAGEDENOISE'; cy.denoising_prefilter='FAST'; cy.max_bounces=4; cy.diffuse_bounces=2; cy.glossy_bounces=1; cy.transmission_bounces=2; cy.sample_clamp_indirect=4; cy.caustics_reflective=cy.caustics_refractive=False; cy.use_adaptive_sampling=True; cy.adaptive_threshold=.03
v=s.view_layers[0]; v.use_pass_mist=v.use_pass_z=v.use_pass_normal=True; m=s.world.mist_settings; m.start=0; m.depth=80; m.falloff='INVERSE_QUADRATIC'
if hasattr(s.render.image_settings,'media_type'): s.render.image_settings.media_type='MULTI_LAYER_IMAGE'
s.render.image_settings.file_format='OPEN_EXR_MULTILAYER'; s.render.image_settings.color_depth='16'; s.render.use_persistent_data=True
w,n,d=int(sys.argv[1]),int(sys.argv[2]),sys.argv[3]; os.makedirs(d,exist_ok=True); s.render.resolution_x=w; s.render.resolution_y=round(w*9/16); s.render.resolution_percentage=100; cy.samples=n; c.data.sensor_fit='VERTICAL'; c.data.sensor_height=36*9/16
B=s.world.node_tree.nodes['Background'].inputs; V=[(l,l.energy) for l in bpy.data.lights if l.name.startswith('vent')]; K='lib game match crew set'.split()
for a in sys.argv[4:]:
    k=a.split('=')[0]; q=spots.P[k]+(np.array([float(i) for i in a.split('=')[1].split(',')]) if '=' in a else 0); e,b,co,vt=spots.LIGHT[k]; bpy.data.lights['sun'].energy=e; B[0].default_value=(*co,1); B[1].default_value=b
    for l,z in V: l.energy=z*vt
    for o in s.objects: 
        if o.type=='MESH': o.hide_render=not (abs(o.matrix_world.translation.x-spots.P[k][0])<40 or o.name=='floor_'+k) or (o.name.startswith('floor_') and o.name!='floor_'+k)
    p,r,U,f=spots.basis(q); M=Matrix.Identity(4)
    for i in range(3): M[i][0]=r[i]; M[i][1]=U[i]; M[i][2]=-f[i]; M[i][3]=p[i]
    c.matrix_world=M; t=time.time(); s.render.filepath=os.path.abspath(f'{d}/{k}.exr'); bpy.ops.render.render(write_still=True); print('done',k,round(time.time()-t,1),flush=True)
