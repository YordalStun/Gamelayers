# fin.py = walkr.py (scene, light) + the hut's light + walkf.py (mist inside the render, real camera blur), with no mist inside the hut
import re
w=open('../forest/walkf.py').read()
a=w.index("from mathutils import Quaternion"); b=w.index("# the camera's real movement"); mist=w[a:b]
def r(s,x,y): assert s.count(x)==1,(s.count(x),x[:60]); return s.replace(x,y)
mist=mist.replace("PQ=np.load('../setup/frames.npy'); ","")
# the stretch of the view that lies inside the hut carries no mist: slab test with the camera's place (HP) set for every frame
slab='''
import math; OX,OY,HD,FZ=[float(v) for v in np.load('../hut/hut.npy')]; HPS=[]; SUNS=[]
def clear(N,K,dist):      # metres of the line of sight inside the hut
    def v3(op,a,b=None):
        n=N.new('ShaderNodeVectorMath'); n.operation=op
        for i,q in enumerate((a,b)):
            if q is None: continue
            if hasattr(q,'node'): K.new(q,n.inputs[i])
            else: n.inputs[i].default_value=q
        return n.outputs['Value'] if op in('DOT_PRODUCT','LENGTH') else n.outputs[0]
    def ma(op,a,b):
        n=N.new('ShaderNodeMath'); n.operation=op
        for i,q in enumerate((a,b)):
            if hasattr(q,'node'): K.new(q,n.inputs[i])
            else: n.inputs[i].default_value=q
        return n.outputs[0]
    ge=N.new('ShaderNodeNewGeometry'); I_=ge.outputs['Incoming']; c_,s_=math.cos(HD),math.sin(HD); cb=N.new('ShaderNodeCombineXYZ')
    for i,q in enumerate(((-c_,s_,0),(-s_,-c_,0),(0,0,-1))): K.new(v3('DOT_PRODUCT',I_,q),cb.inputs[i])
    d=v3('ADD',cb.outputs[0],(1.3e-5,1.7e-5,1.1e-5)); hp=N.new('ShaderNodeCombineXYZ'); HPS.append(hp); o=hp.outputs[0]
    A_=v3('DIVIDE',v3('SUBTRACT',(-2.65,.05,-.1),o),d); B_=v3('DIVIDE',v3('SUBTRACT',(2.65,6.75,3.6),o),d); lo=N.new('ShaderNodeSeparateXYZ'); hi=N.new('ShaderNodeSeparateXYZ'); K.new(v3('MINIMUM',A_,B_),lo.inputs[0]); K.new(v3('MAXIMUM',A_,B_),hi.inputs[0])
    t0=ma('MAXIMUM',ma('MAXIMUM',ma('MAXIMUM',lo.outputs[0],lo.outputs[1]),lo.outputs[2]),0.); t1=ma('MINIMUM',ma('MINIMUM',ma('MINIMUM',hi.outputs[0],hi.outputs[1]),hi.outputs[2]),dist); return ma('MAXIMUM',ma('SUBTRACT',t1,t0),0.)
def sunny(N): n=N.new('ShaderNodeValue'); n.outputs[0].default_value=1.; SUNS.append(n); return n.outputs[0]
'''
mist=r(mist,"# mist: what a camera ray sees",slab+"# mist: what a camera ray sees")
mist=r(mist,"m('MULTIPLY',cd.outputs['View Distance'],-P['k'])","m('MULTIPLY',m('SUBTRACT',cd.outputs['View Distance'],clear(N_,K_,cd.outputs['View Distance'])),-P['k'])")
mist=r(mist,"b=m('ADD',m('MULTIPLY',m('POWER',cs,5.),.10),m('MULTIPLY',m('POWER',cs,22.),.30))","b=m('MULTIPLY',m('ADD',m('MULTIPLY',m('POWER',cs,5.),.10),m('MULTIPLY',m('POWER',cs,22.),.30)),sunny(N_))")
# the sky through 80 m of mist, less what is inside the hut
mist=r(mist,"for i in range(3): L_.new(wm('ADD',c0[i]*st*ts,wm('MULTIPLY',wm('ADD',wm('MULTIPLY',wa,P['amb'][i]),wm('MULTIPLY',wb2,P['glow'][i])),1-ts)),wcc.inputs[i])","wb2=wm('MULTIPLY',wb2,sunny(wt.nodes)); TS=wm('EXPONENT',wm('MULTIPLY',wm('SUBTRACT',80.,clear(wt.nodes,L_,80.)),-P['k'])); T1=wm('SUBTRACT',1.,TS)\nfor i in range(3): L_.new(wm('ADD',wm('MULTIPLY',c0[i]*st,TS),wm('MULTIPLY',wm('ADD',wm('MULTIPLY',wa,P['amb'][i]),wm('MULTIPLY',wb2,P['glow'][i])),T1)),wcc.inputs[i])")
mist=r(mist,"sk=wt.nodes.new('ShaderNodeEmission'); ","")
head='''# fin.py <w> <dir> <job job ...>     job = frame:samples[:x0,x1,y0,y1]     one real render per video frame. Made by mk.py
import sys,os,time; W_,DR=int(sys.argv[1]),sys.argv[2]; JOBS=[j.split(':') for j in sys.argv[3:]]
if len(JOBS)==1 and JOBS[0][0].startswith('@'): JOBS=[j.split(':') for j in open(JOBS[0][0][1:]).read().split()]
src=open('walkr.py').read().replace('forest2.blend','forest4.blend').replace("J=json.load(open('../setup/hide.json'))","J=[]"); src=src[:src.index("os.makedirs(dr,exist_ok=True)\\nfor i in I:")]; os.environ['WIDE']='1'; sys.argv=['walkr.py',str(W_),'8',DR,'../fin/poses.npy','0']; exec(src)
if os.environ.get('HUTONLY'):      # quick looks at the inside: without the forest around it
    keep_=set(bpy.data.collections['hut'].objects); bpy.data.batch_remove([o_ for o_ in s.objects if o_.type=='MESH' and o_ not in keep_]); print('only the hut',len(s.objects),flush=True)
PO=np.load('../fin/poses.npy'); s.view_layers[0].use_pass_z=False
for n_,e_ in dict(hutfront=112,hutfire=70,hutfill=92,porch=115,porch2=85).items(): bpy.data.lights[n_].energy=e_
[setattr(q.inputs['Emission Strength'],'default_value',7.) for q in bpy.data.materials['hutember'].node_tree.nodes if q.type=='BSDF_PRINCIPLED']
cy.max_bounces=6; cy.diffuse_bounces=3; cy.transparent_max_bounces=12; cy.adaptive_threshold=float(os.environ.get('AT','.02')); cy.adaptive_min_samples=int(os.environ.get('AMIN','0'))
s.render.image_settings.exr_codec='DWAA'; os.makedirs('../fin/tx',exist_ok=True); bpy.context.preferences.filepaths.texture_cache_directory=os.path.abspath('../fin/tx'); s.render.use_texture_cache=True; s.render.use_auto_generate_texture_cache=True; s.render.use_persistent_data=False; 
if os.environ.get('FAR'): [setattr(m_.cycles,'emission_sampling','NONE') for m_ in bpy.data.materials]      # candles and coals don't light the forest: cleaner and quicker
cy.use_animated_seed=True
'''
tail='''
S=lambda x:float(np.clip(x,0,1)**2*(3-2*np.clip(x,0,1))); hazy=lambda u:1-.55*S((u-12.5)/6.2)
def hutspace(p): x,y=p[0]-OX,p[1]-OY; return x*math.cos(HD)-y*math.sin(HD),x*math.sin(HD)+y*math.cos(HD),p[2]-FZ
c.rotation_mode='QUATERNION'; s.render.motion_blur_shutter=.5; s.render.motion_blur_position='CENTER'; hinge=bpy.data.objects['doorhinge']
def curves(o): a_=o.animation_data.action; return a_.fcurves if hasattr(a_,'fcurves') else [f_ for l_ in a_.layers for st_ in l_.strips for cb in st_.channelbags for f_ in cb.fcurves]
def at(n):      # the camera and the door as they move through this one frame
    c.animation_data_clear(); hinge.animation_data_clear(); last=None; hi=2543 if n<3000 else len(PO)-1; lo=0 if n<3000 else 3000; mv=False
    for k in(-1,0,1):
        P_=PO[min(max(n+k,lo),hi)]; setcam(P_[:5]); M=c.matrix_world.copy(); q=M.to_quaternion(); q=-q if last is not None and q.dot(last)<0 else q; last=q; c.location=M.to_translation(); c.rotation_quaternion=q; c.keyframe_insert('location',frame=n+k); c.keyframe_insert('rotation_quaternion',frame=n+k)
        hinge.rotation_euler[2]=math.radians(P_[6]); 
        if DMOVE(n): hinge.keyframe_insert('rotation_euler',frame=n+k,index=2)
    for o_ in(c,hinge):
        if o_.animation_data and o_.animation_data.action:
            for f_ in curves(o_):
                for k in f_.keyframe_points: k.interpolation='LINEAR'
    if not DMOVE(n): hinge.rotation_euler[2]=math.radians(PO[n][6])
    mv=not np.allclose(PO[max(n-1,lo)],PO[min(n+1,hi)]); s.render.use_motion_blur=mv; h=hutspace(PO[n][:3]); u=PO[n][5]
    for q in HPS:
        for i in range(3): q.inputs[i].default_value=h[i]
    for q in SUNS: q.outputs[0].default_value=hazy(u if u<39 else 19.)
    s.frame_set(n)
DMOVE=lambda n: 0<PO[n][6]<104
# MODE=film (default): whole picture, leaves moving | plate<k>: stop k without its moving leaves | leaf<k>: only the moving leaves of stop k, on nothing
sys.path.insert(0,'../fin'); from leafmove import Leaves; import OpenEXR; MODE=os.environ.get('MODE','film'); ST=[0,66,132,198,264,322,380,589,625]; LV=None; q_=MODE[4:] if MODE.startswith('leaf') else MODE[5:]
if os.environ.get('HUTONLY'): pass
elif MODE=='film': LV=Leaves(s,'../fin/leaves.npz')
elif 1<=int(q_)<=6:
    LV=Leaves(s,'../fin/leaves.npz','stop'+q_); mv_=set(LV.names)
    if MODE.startswith('plate'):
        for n_ in mv_: s.objects[n_].visible_camera=False
    else:
        s.render.film_transparent=True
        for o_ in s.objects:
            if o_.type=='MESH' and o_.name not in mv_: o_.is_holdout=True
if MODE!='film': W2=np.load('../hut/walk2.npy')[ST[int(q_)]]; PO[:]=np.r_[W2,104. if (int(q_)>=7 or os.environ.get('OPEN')) else 0.]
def slim(a,b):      # only what the film needs: colour (half, lightly packed) and distance
    p=[q for q in OpenEXR.File(a,separate_channels=False).parts]; o={}
    for q in p:
        for k,v in q.channels.items():
            if k.endswith('Combined'): x=v.pixels.astype(np.float16); o['RGBA' if x.shape[2]==4 else 'RGB']=x
            if k.endswith('Mist.Z') or k.endswith('Mist'): z=v.pixels.astype(np.float16); o['Mist.Z']=z if z.ndim==2 else z[...,0].copy()
    if MODE=='film' or MODE.startswith('plate'): o['RGB']=o.pop('RGBA')[...,:3].copy()
    OpenEXR.File(dict(compression=OpenEXR.DWAA_COMPRESSION,dwaCompressionLevel=20.),o).write(b); os.remove(a)
def still(n):      # the camera stands at the stop
    PO_=PO[0]; setcam(PO_[:5]); hinge.rotation_euler[2]=math.radians(PO_[6]); s.render.use_motion_blur=False; h=hutspace(PO_[:3])
    for q in HPS:
        for i in range(3): q.inputs[i].default_value=h[i]
    for q in SUNS: q.outputs[0].default_value=hazy(PO_[5])
    s.frame_set(1)
os.makedirs(DR,exist_ok=True)
for j in JOBS:
    n=int(j[0]); o=f'{DR}/{n if MODE.startswith("plate") else format(n,"04d")}{os.environ.get("TAG","")}{"_"+j[1] if os.environ.get("TEST") else ""}.exr'
    if os.path.exists(o): continue
    if time.time()+80*float(j[1])+200>float(os.environ.get('UNTIL','inf')): print('PAUSE',flush=True); sys.exit()      # not enough time left for this one: stop between two pictures
    cy.samples=int(j[1]); s.render.use_border=len(j)>2; s.render.use_crop_to_border=len(j)>2
    if len(j)>2: s.render.border_min_x,s.render.border_max_x,s.render.border_min_y,s.render.border_max_y=[float(v) for v in j[2].split(',')]
    at(n) if MODE=='film' else still(n); LV and LV.pose(n); t=time.time(); s.render.filepath=o[:-4]+'.t.exr'; bpy.ops.render.render(write_still=True); slim(o[:-4]+'.t.exr',o[:-4]+'.u.exr'); os.replace(o[:-4]+'.u.exr',o); print('done',o,round(time.time()-t,1),flush=True)
print('ALLDONE',flush=True)
'''
open('fin.py','w').write(head+mist+tail)
