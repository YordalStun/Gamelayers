# Adds the campfire clearing and three passing trees to forest.blend -> forest2.blend
import bpy,numpy as np,math,spots
from mathutils import Vector,Euler
bpy.ops.wm.open_mainfile(filepath='forest.blend'); sc=bpy.context.scene; col=sc.collection; rng=np.random.default_rng(3); D=bpy.data
def path_x(y): return .9*np.sin(y*.16+.4)+.05*y-.1
def hgt(x,y):
    d=np.abs(x-path_x(y)); h=.22*np.sin(x*.31+1)*np.cos(y*.27)+.10*np.sin(x*.9+y*.6)+.05*np.sin(x*2.1-y*1.7); b=np.clip((d-.7)/3.2,0,1); b=b*b*(3-2*b); return float(h*(.25+.75*b)+.42*b+.05*np.clip(np.abs(x)-7,0,30))
fx,fy=spots.FIRE; z0=hgt(fx,fy); print('fire',fx,fy,z0)
n=0
for o in list(col.objects):
    d=math.hypot(o.location.x-fx,o.location.y-fy); tall=o.name.startswith(('trunk','sapstem','br','gobo','ground','cam','sun'))
    near=o.name.startswith('br') and math.hypot(o.location.x-fx,o.location.y-fy)<1.6 and o.location.z<4
    if (not tall and d<1.35) or near: D.objects.remove(o); n+=1
print('cleared',n,sorted({m.name for m in D.meshes if m.users and not m.name.startswith(('lit','grass'))})[:70])
def put(me,x,y,z,rot,s): o=D.objects.new('fire',me); o.location=(x,y,z); o.rotation_euler=rot; o.scale=(s,)*3 if np.isscalar(s) else s; col.objects.link(o); return o
def M(k): return [m for m in D.meshes if k in m.name and m.users]
rocks=[o.data for o in col.objects if o.type=='MESH' and o.data and 'rock_moss' in (o.data.name+o.data.materials[0].name if o.data.materials and o.data.materials[0] else '')]; rocks=list(dict.fromkeys(rocks)); print('rocks',[r.name for r in rocks])
def ext(me): a=np.empty(len(me.vertices)*3); me.vertices.foreach_get('co',a); a=a.reshape(-1,3); return a.min(0),a.max(0)
for i in range(11):
    a=2*math.pi*i/11+rng.normal(0,.08); me=rocks[i%len(rocks)]; lo,hi=ext(me); s=.21/max(hi-lo)*rng.uniform(.85,1.25); x,y=fx+.42*math.cos(a),fy+.42*math.sin(a); put(me,x,y,hgt(x,y)-lo[2]*s-.03,(rng.normal(0,.2),rng.normal(0,.2),rng.uniform(0,6)),s)
# firewood + embers
def mat(name,c,e=0):
    m=D.materials.new(name); m.use_nodes=True; b=[q for q in m.node_tree.nodes if q.type=='BSDF_PRINCIPLED'][0]; b.inputs['Base Color'].default_value=(*c,1); b.inputs['Roughness'].default_value=.9
    if e: b.inputs['Emission Color'].default_value=(1,.22,.03,1); b.inputs['Emission Strength'].default_value=e
    return m
bark=[m for m in D.materials if m.name.startswith('barkC')][0]; char=mat('char',(.02,.016,.014)); ember=mat('ember',(.1,.02,.01),14)
def stick(p,q,r,m,seg=10):
    p,q=Vector(p),Vector(q); L=(q-p).length; V=[];F=[];U=[]
    for i in range(5):
        for j in range(seg): a=2*math.pi*j/seg; rr=r*(1+.10*math.sin(3*a+i)); V.append((rr*math.cos(a),rr*math.sin(a),L*i/4)); U.append((j/seg*.6,L*i/4))
    for i in range(4):
        for j in range(seg): F.append((i*seg+j,i*seg+(j+1)%seg,(i+1)*seg+(j+1)%seg,(i+1)*seg+j))
    F+= [tuple(range(seg))[::-1],tuple(range(4*seg,5*seg))]; me=D.meshes.new('stick'); me.from_pydata(V,[],F); l=me.uv_layers.new()
    for lp in me.loops: l.data[lp.index].uv=U[lp.vertex_index]
    me.materials.append(m); me.polygons.foreach_set('use_smooth',[True]*len(me.polygons)); o=put(me,*p,(0,0,0),1); o.rotation_mode='QUATERNION'; o.rotation_quaternion=(q-p).to_track_quat('Z','Y'); return o
for i in range(6): a=2*math.pi*i/6+.3; stick((fx+.33*math.cos(a),fy+.33*math.sin(a),z0+.03),(fx-.05*math.cos(a),fy-.05*math.sin(a),z0+.38),.036,char if i%2 else bark)
for _ in range(46): a=rng.uniform(0,6.28); r=.24*math.sqrt(rng.random()); s=rng.uniform(.018,.045); stick((fx+r*math.cos(a),fy+r*math.sin(a),z0+.02),(fx+r*math.cos(a)+s,fy+r*math.sin(a),z0+.03+s),s*.6,ember,5)
# log seats round it
for a,L in((200,1.5),(75,1.7),(-15,1.35)):
    t=math.radians(a); cx,cy=fx+1.45*math.cos(t),fy+1.45*math.sin(t); d=Vector((-math.sin(t),math.cos(t),0))*L/2; z=hgt(cx,cy)+.17; stick((cx-d.x,cy-d.y,z),(cx+d.x,cy+d.y,z+.02),.19,bark,28)
l=D.lights.new('fire','POINT'); l.energy=420; l.color=(1,.42,.12); l.shadow_soft_size=.16; o=D.objects.new('firelight',l); o.location=(fx,fy,z0+.55); col.objects.link(o)
tr=[o.data for o in col.objects if o.name.startswith('trunk') and o.data.name.startswith('tn')]; tr=list(dict.fromkeys(tr)); r0={'tn0':.34,'tn1':.42,'tn2':.28}
for i,(x,y,r) in enumerate(spots.POSTS): me=tr[i%len(tr)]; s=r/r0[me.name[:3]]; put(me,x,y,hgt(x,y),(0,0,i*2.1),(s,s,1))
np.save('fire.npy',np.array([fx,fy,z0])); bpy.ops.wm.save_as_mainfile(filepath='forest2.blend')
