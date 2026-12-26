# render.py plate <u> <w> <spp> <out> | range <u-file> <i0> <i1> <step> <w> <spp> <dir> | shadow <res>
import bpy,sys,numpy as np,time
from mathutils import Matrix
import cam
bpy.ops.wm.open_mainfile(filepath='forest.blend'); s=bpy.context.scene; c=s.camera; s.render.engine='CYCLES'
cy=s.cycles; cy.device='CPU'; cy.use_denoising=True; cy.denoiser='OPENIMAGEDENOISE'; cy.denoising_prefilter='FAST'; cy.max_bounces=5; cy.diffuse_bounces=2; cy.glossy_bounces=1; cy.transmission_bounces=3; cy.transparent_max_bounces=12; cy.sample_clamp_indirect=4; cy.caustics_reflective=cy.caustics_refractive=False; cy.use_adaptive_sampling=True; cy.adaptive_threshold=.03
s.render.use_persistent_data=True; s.view_layers[0].use_pass_mist=True; s.view_layers[0].use_pass_z=True
m=s.world.mist_settings; m.start=0; m.depth=80; m.falloff='INVERSE_QUADRATIC'
s.render.image_settings.media_type='MULTI_LAYER_IMAGE' if hasattr(s.render.image_settings,'media_type') else None
s.render.image_settings.file_format='OPEN_EXR_MULTILAYER'; s.render.image_settings.color_depth='16'
def setcam(u):
    p,r,U,f=cam.basis(u); M=Matrix.Identity(4)
    for i in range(3): M[i][0]=r[i]; M[i][1]=U[i]; M[i][2]=-f[i]; M[i][3]=p[i]
    c.matrix_world=M
ASP=1028/749
def size(w,h): s.render.resolution_x=w; s.render.resolution_y=h; s.render.resolution_percentage=100
def go(out): t=time.time(); s.render.filepath=out; bpy.ops.render.render(write_still=True); print('done',out,round(time.time()-t,1),flush=True)
k=sys.argv[1]
if k=='plate': u,w,n,o=float(sys.argv[2]),int(sys.argv[3]),int(sys.argv[4]),sys.argv[5]; c.data.sensor_fit='VERTICAL'; c.data.sensor_height=36*9/16; size(w,round(w/ASP)); cy.samples=n; setcam(u); go(o)
elif k=='range':
    us=np.load(sys.argv[2]); i0,i1,st,w,n=map(int,sys.argv[3:8]); c.data.sensor_fit='VERTICAL'; c.data.sensor_height=36*9/16; size(w,round(w/ASP)); cy.samples=n
    s.render.use_motion_blur=True; s.render.motion_blur_shutter=.5; c.rotation_mode='QUATERNION'
    import os
    for i in range(len(us)): setcam(float(us[i])); c.keyframe_insert('location',frame=i); c.keyframe_insert('rotation_quaternion',frame=i)
    for i in range(i0,i1,st):
        o=f'{sys.argv[8]}/{i:04d}.exr'
        if not os.path.exists(o): s.frame_set(i); go(o)
elif k=='shadow':
    n=int(sys.argv[2]); size(n,n); cy.samples=1; cy.use_denoising=False; c.data.type='ORTHO'; c.data.ortho_scale=48
    S=cam.SUN; f=-S; r=np.cross(f,[0,0,1.]); r/=np.linalg.norm(r); U=np.cross(r,f); p=np.array([0,8,2.])+S*60; M=Matrix.Identity(4)
    for i in range(3): M[i][0]=r[i]; M[i][1]=U[i]; M[i][2]=-f[i]; M[i][3]=p[i]
    c.matrix_world=M; bpy.data.objects['ground'].hide_render=True; np.savez('shadow_cam.npz',r=r,U=U,f=f,p=p,scale=48); go('shadow.exr')
