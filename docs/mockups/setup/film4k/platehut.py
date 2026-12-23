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
bpy.context.preferences.filepaths.texture_cache_directory=os.path.abspath('../fin/tx'); s.render.use_texture_cache=True; s.render.use_auto_generate_texture_cache=True; s.render.use_persistent_data=False; cy.max_bounces=6; cy.diffuse_bounces=3
SMALL=os.environ.get('SMALL'); s.render.resolution_percentage=int(SMALL or 100); cy.samples=int(os.environ.get('SPP','48'))
Z=np.load('../setup/leaves.npz'); names=[str(n) for n in Z['names']]; mv=set(names)
def go(o): t=time.time(); s.render.filepath=o[:-4]+'.t.exr'; bpy.ops.render.render(write_still=True); os.replace(o[:-4]+'.t.exr',o); print('done',o,round(time.time()-t,1),flush=True)
hid=[n for n in names if n not in s.objects or s.objects[n].hide_render]; print('moving leaves',len(names),'gone or hidden now',len(hid),hid[:20],flush=True)
if os.environ.get('CROP'): s.render.use_border=s.render.use_crop_to_border=True; s.render.border_min_x,s.render.border_max_x,s.render.border_min_y,s.render.border_max_y=[float(v) for v in os.environ['CROP'].split(',')]
for n in names:
    if n in s.objects: s.objects[n].visible_camera=False
go('../setup/'+os.environ['OUTF'])
