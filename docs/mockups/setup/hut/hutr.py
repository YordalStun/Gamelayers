# pictures of the glade with the hut.  hutr.py <w> <spp> <dir> <poses.npy> <i,i,..>   |  hutr.py <w> <spp> <dir> x,y,z,yaw,pitch;...   (hut coordinates with HUT=1)      DOOR=<degrees open>   SHADOW=1   CROP=x0,x1,y0,y1
import sys,os; a=sys.argv[1:]; src=open('walkr.py').read().replace('forest2.blend','forest3.blend').replace("J=json.load(open('../setup/hide.json'))","J=[]").replace("../setup/shadow2.exr","../hut/shadow3.exr"); hd=src[:src.index("os.makedirs(dr,exist_ok=True)\nfor i in I:")]; import numpy as np,math
if ';' in a[3] or ',' in a[3]:
    q=np.array([[float(v) for v in p.split(',')] for p in a[3].split(';') if p]); h=np.load('../hut/hut.npy')
    if os.environ.get('HUT'): x,y=q[:,0].copy(),q[:,1].copy(); q[:,0]=h[0]+x*math.cos(h[2])+y*math.sin(h[2]); q[:,1]=h[1]-x*math.sin(h[2])+y*math.cos(h[2]); q[:,2]+=h[3]; q[:,3]+=math.degrees(h[2])
    np.save(f'../hut/pose_{os.getpid()}.npy',q); a[3]=f'../hut/pose_{os.getpid()}.npy'; a=a[:4]+[','.join(map(str,range(len(q))))]
os.environ['WIDE']='1'; sys.argv=['walkr.py',*a]
SH=os.environ.pop('SHADOW',None); exec(hd)
bpy.data.objects['doorhinge'].rotation_euler[2]=math.radians(float(os.environ.get('DOOR','104'))); 
for n_,e_ in dict(hutfront=112,hutfire=70,hutfill=92,porch=115,porch2=85).items(): bpy.data.lights[n_].energy=e_
[setattr(q.inputs['Emission Strength'],'default_value',7.) for q in bpy.data.materials['hutember'].node_tree.nodes if q.type=='BSDF_PRINCIPLED']
cy.max_bounces=6; cy.diffuse_bounces=3; cy.transparent_max_bounces=12; cy.adaptive_threshold=.02
if SH: os.environ['SHADOW']='1'; b=hd.index("if os.environ.get('SHADOW')"); exec(hd[b:])
if os.environ.get('CROP'): x0,x1,y0,y1=[float(v) for v in os.environ['CROP'].split(',')]; s.render.use_border=True; s.render.border_min_x,s.render.border_max_x,s.render.border_min_y,s.render.border_max_y=x0,x1,y0,y1
os.makedirs(dr,exist_ok=True)
if os.environ.get('DOORS'):      # the door swinging open, seen from one spot: one picture per video frame
    setcam(Q[I[0]])
    for k_,a_ in enumerate(os.environ['DOORS'].split(',')):
        o=f'{dr}/{k_:03d}.exr'
        if not os.path.exists(o): bpy.data.objects['doorhinge'].rotation_euler[2]=math.radians(float(a_)); go(o)
    print('WALKED',flush=True); sys.exit()
for i in I:
    o=f'{dr}/{i:03d}{os.environ.get("TAG","")}.exr'
    if not os.path.exists(o): setcam(Q[i]); go(o)
print('WALKED',flush=True)
