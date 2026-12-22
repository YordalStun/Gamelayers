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
# walk.py part: walkr.py <w> <spp> <dir> <file of poses .npy> <i,i,i...>     clearing: small plants gone, a gap in the canopy above it
k=int(sys.argv[1]); n=int(sys.argv[2]); dr=sys.argv[3]; Q=np.load(sys.argv[4]); I=[int(i) for i in sys.argv[5].split(',')]
c.data.sensor_fit='VERTICAL'; c.data.sensor_height=36*9/16; size(k,round(k*.6)); cy.samples=n; s.render.use_motion_blur=False; light(0.,0.)
import json; CX,CY=1.1,10.4; hid=0; J=json.load(open('../setup/hide.json'))
for o in s.objects:
    if o.name in J: o.hide_render=True; hid+=1
g=np.load('../setup/gobo2.npy').astype(np.float32); im=[i for i in bpy.data.images if 'gobo' in i.name.lower()]; print('hidden',hid,'gobo images',[(i.name,tuple(i.size)) for i in im],g.shape,flush=True)
for i in im[:1]:
    W_,H_=i.size; import cv2; q=cv2.resize(g,(W_,H_))[::-1]; i.pixels.foreach_set(np.dstack([q,q,q,np.ones_like(q)]).ravel().astype(np.float32)); i.update()
if os.environ.get('SHADOW'):      # where the sun is blocked, now that the glade is open (same camera as render.py shadow)
    size(2048,2048); cy.samples=1; cy.use_denoising=False; c.data.sensor_fit='AUTO'; c.data.type='ORTHO'; c.data.ortho_scale=48; S_=cam.SUN; f=-S_; r=np.cross(f,[0,0,1.]); r/=np.linalg.norm(r); U=np.cross(r,f); p=np.array([0,8,2.])+S_*60; M=Matrix.Identity(4)
    for i in range(3): M[i][0]=r[i]; M[i][1]=U[i]; M[i][2]=-f[i]; M[i][3]=p[i]
    c.matrix_world=M; bpy.data.objects['ground'].hide_render=True; go('../setup/shadow2.exr'); sys.exit()
os.makedirs(dr,exist_ok=True)
for i in I:
    o=f'{dr}/{i:03d}.exr'
    if not os.path.exists(o): setcam(Q[i]); go(o)
print('WALKED',flush=True)
