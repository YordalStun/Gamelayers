# leafr.py plate | leafr.py <spp> <frame,frame,...>: the welcome screen's leaves, every one turned on its own stem for that exact moment, as a layer of its own
import sys,os,time; import bpy,numpy as np; sys.path.insert(0,'.'); import cam,fx
bpy.ops.wm.open_mainfile(filepath='forest4.blend'); s=bpy.context.scene; c=s.camera; s.render.engine='CYCLES'; PL=sys.argv[1]=='plate'; cy=s.cycles; cy.device='CPU'; cy.use_denoising=True; cy.denoiser='OPENIMAGEDENOISE'; cy.denoising_prefilter='FAST'; cy.max_bounces=5; cy.diffuse_bounces=2; cy.glossy_bounces=1; cy.transmission_bounces=3; cy.transparent_max_bounces=12; cy.sample_clamp_indirect=4; cy.caustics_reflective=cy.caustics_refractive=False
cy.samples=64 if PL else int(sys.argv[1]); s.render.use_persistent_data=True; vl=s.view_layers[0]; vl.use_pass_mist=True; vl.use_pass_z=True; m=s.world.mist_settings; m.start=0; m.depth=80; m.falloff='INVERSE_QUADRATIC'; s.render.use_motion_blur=False
if hasattr(s.render.image_settings,'media_type'): s.render.image_settings.media_type='MULTI_LAYER_IMAGE'
s.render.image_settings.file_format='OPEN_EXR_MULTILAYER'; s.render.image_settings.color_depth='16'; s.render.resolution_x,s.render.resolution_y,s.render.resolution_percentage=3840,2304,100
from mathutils import Matrix
p,r,U,f=cam.basis(0.); M=Matrix.Identity(4)
for i in range(3): M[i][0]=r[i]; M[i][1]=U[i]; M[i][2]=-f[i]; M[i][3]=p[i]
c.matrix_world=M; c.data.sensor_fit='VERTICAL'; c.data.sensor_height=36*9/16; 
if bpy.data.lights.get('fire'): bpy.data.lights['fire'].energy=0
for n_,e_ in dict(hutfront=112,hutfire=70,hutfill=92,porch=115,porch2=85).items(): bpy.data.lights[n_].energy=e_
[setattr(q_.inputs['Emission Strength'],'default_value',7.) for q_ in bpy.data.materials['hutember'].node_tree.nodes if q_.type=='BSDF_PRINCIPLED']; [setattr(m_.cycles,'emission_sampling','NONE') for m_ in bpy.data.materials]
bpy.context.preferences.filepaths.texture_cache_directory=os.path.abspath('../fin/tx'); s.render.use_texture_cache=True; s.render.use_auto_generate_texture_cache=True; s.render.use_persistent_data=False; 
Z=np.load('../setup/leaves.npz'); names=[str(n) for n in Z['names']]; mv=set(names)
def go(o): t=time.time(); s.render.filepath=o[:-4]+'.t.exr'; bpy.ops.render.render(write_still=True); os.replace(o[:-4]+'.t.exr',o); print('done',o,round(time.time()-t,1),flush=True)
if PL:
    for n in names: s.objects[n].visible_camera=False
    go('../setup/plate4.exr'); sys.exit()
s.render.film_transparent=True
for o in s.objects:
    if o.type=='MESH' and o.name not in mv: o.is_holdout=True
LM=np.load('../setup/leafmove.npz'); A,B,q=LM['a'],LM['b'],LM['q']; J=[]; k=0
for i,n in enumerate(names):
    o=s.objects[n]; mn=str(Z['mesh'][i]); me=o.data.copy(); o.data=me; v=Z[f'{mn}|v'].astype(np.float32); lf=Z[f'{mn}|leaf']; b=Z[f'{mn}|base'].astype(np.float32); a=Z[f'{mn}|tip']-b; a/=np.linalg.norm(a,axis=1,keepdims=True); sd=Z[f'{mn}|side'].astype(np.float32); sd=sd-(sd*a).sum(1,keepdims=True)*a; sd/=np.linalg.norm(sd,axis=1,keepdims=True)+1e-9; nn=np.cross(sd,a); nb=len(b); J.append((o,me,v,lf,b,a,sd,nn,slice(k,k+nb),np.where(lf>=0,q[k:k+nb][np.maximum(lf,0)],np.clip(v[:,0]/v[:,0].max(),0,1)))); k+=nb
def rot(ax,an):      # one turning matrix for each leaf
    x,y,z=ax.T; c_,s_=np.cos(an),np.sin(an); t=1-c_; return np.stack([np.stack([t*x*x+c_,t*x*y-s_*z,t*x*z+s_*y],-1),np.stack([t*x*y+s_*z,t*y*y+c_,t*y*z-s_*x],-1),np.stack([t*x*z-s_*y,t*y*z+s_*x,t*z*z+c_],-1)],1).astype(np.float32)
def pose(n):
    an=A[n].astype(np.float32)
    for i,(o,me,v,lf,b,a,sd,nn,sl,w) in enumerate(J):
        th=an[:,sl]; R=rot(sd,th[0])@rot(a,th[1])@rot(nn,th[2]); g=lf>=0; u=v.copy(); l=lf[g]; u[g]=b[l]+np.einsum('nij,nj->ni',R[l],v[g]-b[l])
        bv,bh=B[n][0][i]*w,B[n][1][i]*w; x,y,z=u.T; x1=x*np.cos(bh)-y*np.sin(bh); y1=x*np.sin(bh)+y*np.cos(bh); u=np.stack([x1*np.cos(bv)-z*np.sin(bv),y1,x1*np.sin(bv)+z*np.cos(bv)],1)      # the twig bends a little towards its end
        me.vertices.foreach_set('co',u.astype(np.float32).ravel()); me.update()
OUTD=os.environ.get('LVDIR','lv'); s.render.resolution_percentage=int(os.environ.get('PCT','100')); os.makedirs(f'../setup/{OUTD}',exist_ok=True)
for n in [int(x) for x in sys.argv[2].split(',')]:
    o=f'../setup/{OUTD}/{n:03d}.exr'
    if os.path.exists(o): continue
    t=time.time(); pose(n); print('pose',round(time.time()-t,1),end=' '); go(o)
print('LEAVES',flush=True)
