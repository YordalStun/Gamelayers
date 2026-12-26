# render.py plate <u> <w> <spp> <out> | range <u-file> <i0> <i1> <step> <w> <spp> <dir> | shadow <res>
import bpy,sys,numpy as np,time
from mathutils import Matrix
import cam,spots
bpy.ops.wm.open_mainfile(filepath='forest2.blend'); s=bpy.context.scene; c=s.camera; s.render.engine='CYCLES'
cy=s.cycles; cy.device='CPU'; cy.use_denoising=True; cy.denoiser='OPENIMAGEDENOISE'; cy.denoising_prefilter='FAST'; cy.max_bounces=5; cy.diffuse_bounces=2; cy.glossy_bounces=1; cy.transmission_bounces=3; cy.transparent_max_bounces=12; cy.sample_clamp_indirect=4; cy.caustics_reflective=cy.caustics_refractive=False; cy.use_adaptive_sampling=True; cy.adaptive_threshold=.03
s.render.use_persistent_data=True; s.view_layers[0].use_pass_mist=True; s.view_layers[0].use_pass_z=True
m=s.world.mist_settings; m.start=0; m.depth=80; m.falloff='INVERSE_QUADRATIC'
s.render.image_settings.media_type='MULTI_LAYER_IMAGE' if hasattr(s.render.image_settings,'media_type') else None
s.render.image_settings.file_format='OPEN_EXR_MULTILAYER'; s.render.image_settings.color_depth='16'
def setcam(u):
    p,r,U,f=cam.basis(u); M=Matrix.Identity(4)
    for i in range(3): M[i][0]=r[i]; M[i][1]=U[i]; M[i][2]=-f[i]; M[i][3]=p[i]
    c.matrix_world=M
import os
ASP=16/9 if os.environ.get("WIDE") else 1028/749
def size(w,h): s.render.resolution_x=w; s.render.resolution_y=h; s.render.resolution_percentage=100
def go(out): t=time.time(); s.render.filepath=out; bpy.ops.render.render(write_still=True); print('done',out,round(time.time()-t,1),flush=True)
SUN=bpy.data.lights['sun']; FI=bpy.data.lights['fire']; BG=[n for n in s.world.node_tree.nodes if n.type=='BACKGROUND'][0]; S0,B0,F0=SUN.energy,BG.inputs[1].default_value,FI.energy
def light(d,fire=1.):   # d: 0 = day, 1 = dusk at the campfire
    SUN.energy=S0*(1-.93*d); BG.inputs[1].default_value=B0*(1-.86*d); BG.inputs[0].default_value=(.46-.20*d,.60-.18*d,.62+.10*d,1); FI.energy=F0*fire*d
cam.basis0=cam.basis0
k,w,n=sys.argv[1],int(sys.argv[2]),int(sys.argv[3]); c.data.sensor_fit='VERTICAL'; c.data.sensor_height=36*9/16; size(w,round(w/ASP)); cy.samples=n
if k=='plate':      # plate <w> <spp> name=x,y,z,yaw,pitch:dusk:fire ...
    for a in sys.argv[4:]:
        o,v=a.split('='); v=v.split(':'); q=spots.P[v[0]] if v[0] in spots.P else np.array([float(i) for i in v[0].split(',')]); light(float(v[1]),float(v[2])); setcam(q); go(o)
        if 'x' in sys.argv[2:3]: pass
else:               # move <w> <spp> <name> <frames> <part>/<parts>
    import os,path
    m,N=sys.argv[4],int(sys.argv[5]); i0,st,i1,dr=int(sys.argv[6]),1,int(sys.argv[7]),sys.argv[8]; s.render.use_motion_blur=True; s.render.motion_blur_shutter=.5; c.rotation_mode='QUATERNION'
    for i in range(-1,N+2): setcam(spots.move(m,float(path.ease(i/N)))); c.keyframe_insert('location',frame=i+1); c.keyframe_insert('rotation_quaternion',frame=i+1)
    os.makedirs(dr+'/'+m,exist_ok=True)
    for i in range(i0,i1+1,st):
        o=f'{dr}/{m}/{i:03d}.exr'
        if not os.path.exists(o): light(spots.dusk(m,float(path.ease(i/N)))); s.frame_set(i+1); go(o)
