# Builds the Deep Sea world: five spots, 80 m apart along X, each looking along +Y. Saves sea.blend
import bpy,numpy as np,math,os
from mathutils import Matrix,Vector,Euler
R=os.path.abspath('.'); G=np.random.default_rng(11); bpy.ops.wm.read_factory_settings(use_empty=True); sc=bpy.context.scene; col=sc.collection
OX=dict(lib=0.,game=80.,match=160.,crew=240.,set=320.)
def img(p,data=False):
    i=bpy.data.images.load(R+'/'+p,check_existing=True)
    if data: i.colorspace_settings.name='Non-Color'
    return i
class M:
    def __init__(s,name): s.m=bpy.data.materials.new(name); s.m.use_nodes=True; s.t=s.m.node_tree; s.t.nodes.clear()
    def n(s,k,**p):
        q=s.t.nodes.new('ShaderNode'+k)
        for a,v in p.items():
            if a.startswith('i_'):
                key=a[2:]; key=int(key) if key.isdigit() else key.replace('_',' ')
                if isinstance(v,tuple) and hasattr(v[0],'outputs'): s.t.links.new(v[0].outputs[v[1]],q.inputs[key])
                else: q.inputs[key].default_value=v
            else: setattr(q,a,v)
        return q
    def out(s,b): s.n('OutputMaterial',i_Surface=(b,0)); return s.m
    def mix(s,f,a,b,mode='MIX'):
        q=s.n('Mix',data_type='RGBA',blend_type=mode)
        for i,v in((0,f),(6,a),(7,b)):
            if isinstance(v,tuple) and hasattr(v[0],'outputs'): s.t.links.new(v[0].outputs[v[1]],q.inputs[i])
            else: q.inputs[i].default_value=v
        return (q,2)
def c4(c,k=1.): return (c[0]*k,c[1]*k,c[2]*k,1)
def coral(name,a,b,ns=9.,bump=.5,tr=.25,rough=.7):   # dark in the creases, lighter toward the tips (z of the object), rough skin
    m=M(name); g=m.n('TexCoord'); oi=m.n('ObjectInfo'); sx=m.n('SeparateXYZ',i_Vector=(g,'Generated')); nz=m.n('TexNoise',i_Vector=(g,'Object'),i_Scale=ns,i_Detail=6.); h=m.n('Math',operation='MULTIPLY_ADD',i_0=(sx,2),i_1=.8,i_2=(m.n('Math',operation='MULTIPLY',i_0=(nz,0),i_1=.35),0))
    c=m.mix((h,0),c4(a),c4(b)); hs=m.n('HueSaturation',i_Color=c,i_Value=(m.n('MapRange',i_Value=(oi,'Random'),i_3=.7,i_4=1.25),0),i_Hue=(m.n('MapRange',i_Value=(oi,'Random'),i_3=.47,i_4=.53),0))
    v=m.n('TexVoronoi',i_Vector=(g,'Object'),i_Scale=ns*9); bp=m.n('Bump',i_Strength=bump,i_Distance=.02,i_Height=(v,0)); p=m.n('BsdfPrincipled',i_Base_Color=(hs,0),i_Roughness=rough,i_Normal=(bp,0)); t=m.n('BsdfTranslucent',i_Color=(hs,0)); return m.out(m.n('MixShader',i_0=tr,i_1=(p,0),i_2=(t,0)))
CO=dict(stag=coral('stag',(.10,.05,.16),(.62,.42,.78)),stag2=coral('stag2',(.20,.10,.03),(.95,.62,.22)),table=coral('table',(.05,.09,.06),(.35,.52,.30)),brain=coral('brain',(.10,.09,.02),(.50,.52,.18),6),fan=coral('fan',(.25,.02,.06),(.85,.12,.22),12,.2,.4),tube=coral('tube',(.18,.05,.02),(.95,.42,.10),7),pink=coral('pink',(.25,.06,.12),(.98,.45,.52),8,.3,.4),kelp=coral('kelp',(.05,.06,.01),(.34,.36,.07),3,.15,.5,.4),grass=coral('grass',(.02,.06,.02),(.20,.38,.10),3,.1,.45,.5),worm=coral('worm',(.55,.52,.45),(.85,.80,.72),14,.3,.2),plume=coral('plume',(.35,.01,.01),(.95,.06,.04),16,.4,.5))
def ground(name,tx,sc_,tint=(1,1,1),bump=.03,dark=None):
    m=M(name); g=m.n('NewGeometry'); mp=m.n('Mapping',i_Vector=(g,0),i_Scale=(sc_,)*3); im=lambda k,d:m.n('TexImage',image=img(f'assets/tex/{tx}_{k}.jpg' if os.path.exists(f'assets/tex/{tx}_{k}.jpg') else f'assets/tex/{tx}_{k}.png',d),i_Vector=(mp,0))
    c=m.mix(1.,(im('diff',False),0),c4(tint),'MULTIPLY'); nz=m.n('TexNoise',i_Vector=(g,0),i_Scale=.6,i_Detail=5.); c=m.mix((m.n('MapRange',i_Value=(nz,0),i_1=.4,i_2=.7),0),c,m.mix(1.,c,c4((.62,.66,.6)),'MULTIPLY')); b=m.n('Bump',i_Strength=.8,i_Distance=bump,i_Height=(im('disp',True),0))
    return m,m.n('BsdfPrincipled',i_Base_Color=c,i_Roughness=.85,i_Normal=(b,0))
_m,_b=ground('sand','coast_sand_02',.35,(1.05,1.,.9)); SAND=_m.out(_b); _m,_b=ground('silt','aerial_beach_01',.25,(.42,.42,.42)); SILT=_m.out(_b)
def lava():     # black rock with glowing cracks low down near the vent
    m,b=ground('lava','volcanic_rock_tiles',.5,(.22,.20,.20),.05); g=m.n('NewGeometry'); w=m.n('TexNoise',i_Vector=(g,0),i_Scale=1.6,i_Detail=4.); ad=m.n('VectorMath',operation='MULTIPLY_ADD'); m.t.links.new(w.outputs[1],ad.inputs[0]); ad.inputs[1].default_value=(.5,.5,.5); m.t.links.new(g.outputs[0],ad.inputs[2])
    v=m.n('TexVoronoi',feature='DISTANCE_TO_EDGE',i_Vector=(ad,0),i_Scale=2.1); cr=m.n('MapRange',i_Value=(v,0),i_1=.0,i_2=.016,i_3=1.,i_4=0.); d=m.n('VectorMath',operation='DISTANCE',i_0=(g,0)); d.inputs[1].default_value=(OX['crew']-1.75,4.4,.1); fa=m.n('MapRange',i_Value=(d,1),i_1=.25,i_2=1.75,i_3=1.,i_4=0.)
    k=m.n('Math',operation='MULTIPLY',i_0=(cr,0),i_1=(fa,0)); s=m.n('Math',operation='MULTIPLY',i_0=(k,0),i_1=11.); e=m.n('Emission',i_Color=(1.,.20,.025,1),i_Strength=(s,0)); return m.out(m.n('AddShader',i_0=(b,0),i_1=(e,0)))
LAVA=lava()
# ---------- meshes ----------
def mesh(name,V,F,mat,smooth=True):
    me=bpy.data.meshes.new(name); me.from_pydata([tuple(v) for v in V],[],[tuple(f) for f in F]); me.materials.append(mat); me.polygons.foreach_set('use_smooth',[smooth]*len(me.polygons)); me.update(); return me
def put(me,x,y,z,s=1.,rz=0.,rx=0.,ry=0.,sz=None): o=bpy.data.objects.new(me.name,me); o.matrix_world=Matrix.Translation((x,y,z))@Euler((rx,ry,rz)).to_matrix().to_4x4()@Matrix.Diagonal((s,s,sz or s,1)); col.objects.link(o); return o
class Tubes:
    def __init__(s,k=7): s.V=[];s.F=[];s.k=k;s.n=0
    def add(s,P,r,cap=True):
        P=np.asarray(P,float); r=np.broadcast_to(np.asarray(r,float),(len(P),)); k=s.k; T=np.gradient(P,axis=0); T/=np.linalg.norm(T,axis=1,keepdims=True)+1e-9; u=np.cross(T[0],[.31,.52,.79]); u/=np.linalg.norm(u); a=np.arange(k)*2*np.pi/k
        for i in range(len(P)):
            u=u-T[i]*(u@T[i]); u/=np.linalg.norm(u)+1e-9; v=np.cross(T[i],u); s.V.append(P[i]+r[i]*(np.cos(a)[:,None]*u+np.sin(a)[:,None]*v))
        b=s.n
        for i in range(len(P)-1):
            for j in range(k): q=(j+1)%k; s.F.append((b+i*k+j,b+i*k+q,b+i*k+k+q,b+i*k+k+j))
        s.n+=k*len(P)
        if cap: s.V.append((P[-1]+T[-1]*r[-1]*.8)[None]); s.F+=[(b+(len(P)-1)*k+j,b+(len(P)-1)*k+(j+1)%k,s.n) for j in range(k)]; s.n+=1
    def mesh(s,name,mat): return mesh(name,np.vstack(s.V),s.F,mat)
def vec(g,up=.6): d=g.normal(size=3); d[2]=abs(d[2])+up; return d/np.linalg.norm(d)
def staghorn(seed,mat,n0=7,spread=1.,th=.030,depth=4):
    g=np.random.default_rng(seed); t=Tubes(8)
    def br(p,d,r,L,k):
        P=[p]; D=d
        for i in range(5): D=D+g.normal(size=3)*.10+np.array([0,0,.10]); D/=np.linalg.norm(D); P.append(P[-1]+D*L/5)
        t.add(P,np.linspace(r,r*.72,6)*(1+.10*g.normal(size=6)))
        if k:
            for _ in range(g.integers(2,4)): i=g.integers(2,6); e=D+g.normal(size=3)*.62*spread; e[2]+=.15; br(P[i],e/np.linalg.norm(e),r*.74,L*g.uniform(.62,.92),k-1)
    for _ in range(n0): d=g.normal(size=3)*spread; d[2]=abs(d[2])+.7; br(np.r_[g.normal(size=2)*.08,0],d/np.linalg.norm(d),th,g.uniform(.22,.34),depth-1)
    return t.mesh('stag',CO[mat])
def fan(seed):
    g=np.random.default_rng(seed); t=Tubes(5)
    def br(p,a,r,L,k):
        P=[p]; b=a
        for i in range(4): b+=g.normal()*.10; P.append(P[-1]+np.array([math.sin(b),.06*g.normal(),math.cos(b)])*L/4)
        t.add(P,np.linspace(r,r*.7,5),k==0)
        if k: 
            for q in(-1,1): br(P[-1],a+q*g.uniform(.18,.42),r*.72,L*g.uniform(.78,.95),k-1)
            if g.random()<.7: br(P[2],a+g.choice([-1,1])*g.uniform(.5,.8),r*.55,L*.7,max(0,k-2))
    br(np.zeros(3),0.,.028,.24,7); return t.mesh('fan',CO['fan'])
def table(seed):
    g=np.random.default_rng(seed); t=Tubes(7); t.add([[0,0,0],[.02,0,.12],[0,.02,.25]],[.10,.07,.10])
    for a in np.linspace(0,2*np.pi,46,endpoint=False):
        L=g.uniform(.55,.85); P=[np.array([math.cos(a+.25*q*g.normal()),math.sin(a+.25*q*g.normal()),0])*L*q+[0,0,.22+.10*q*q+.02*g.normal()] for q in np.linspace(.05,1,7)]; t.add(P,np.linspace(.045,.022,7))
        for q in range(1,7):
            for _ in range(5): e=g.normal(size=3)*[.6,.6,.2]; e[2]=1; t.add([P[q],P[q]+e*.028+[0,0,.01],P[q]+e*.055+g.normal(size=3)*.006],[.016,.013,.008])
    return t.mesh('table',CO['table'])
def ico(n): 
    import bmesh; b=bmesh.new(); bmesh.ops.create_icosphere(b,subdivisions=n,radius=1.); V=np.array([v.co[:] for v in b.verts]); F=[[v.index for v in f.verts] for f in b.faces]; b.free(); return V,F
def sinN(V,seed,f,o=4):
    g=np.random.default_rng(seed); s=0
    for i in range(o): 
        for _ in range(3): s=s+np.sin(V@(g.normal(size=3)*f*2**i)+g.uniform(0,6.28))/2**i
    return s/3
def brain(seed):
    V,F=ico(6); w=sinN(V,seed,1.6,2); r=np.abs(np.sin((sinN(V+.35*np.stack([sinN(V,seed+k,3.,2) for k in(1,2,3)],1),seed+5,4.,1))*9)); V=V*(1+.10*w+.050*r**.6)[:,None]*[1,1,.72]; return mesh('brain',V,F,CO['brain'])
def tubes_(seed,mat='tube',n=9,h=.55,r=.055):
    g=np.random.default_rng(seed); t=Tubes(12)
    for _ in range(n):
        d=vec(g,2.); b=np.r_[g.normal(size=2)*.13,0]; H=h*g.uniform(.5,1.2); q=r*g.uniform(.7,1.2); P=[b+d*H*k+np.r_[g.normal(size=2)*.012,0] for k in np.linspace(0,1,7)]; rr=q*np.array([.75,.9,1,1.05,1.0,1.05,1.12]); t.add(P,rr,False); t.add([P[-1],P[-1]-d*.01,P[-1]-d*H*.3],[q*1.12,q*.82,q*.7],True)
    return t.mesh('tubes',CO[mat])
def anem(seed,mat='pink'):
    g=np.random.default_rng(seed); t=Tubes(5)
    for _ in range(170):
        d=vec(g,.35); p=np.r_[d[:2]*.10,.05]; P=[p]
        for i in range(5): d=d+g.normal(size=3)*.16; d/=np.linalg.norm(d); P.append(P[-1]+d*.045)
        t.add(P,[.011,.011,.010,.010,.010,.012])
    return t.mesh('anem',CO[mat])
def blades(seed,mat,n,h,w,wave=.25):
    g=np.random.default_rng(seed); V=[];F=[]
    for _ in range(n):
        b=np.r_[g.normal(size=2)*.16*(1 if n>1 else 0),0]; a=g.uniform(0,6.28); L=h*g.uniform(.55,1.15); s=len(V); K=9; ph=g.uniform(0,6.28); ln=g.normal(size=2)*.18
        for i in range(K+1): q=i/K; ww=w*(1-q**3)*(.6+.4*math.sin(q*3)); c=b+[ln[0]*q*L+wave*L*.3*q*math.sin(3*q+ph),ln[1]*q*L,L*q]; e=np.array([math.cos(a+q),math.sin(a+q),0])*ww; V+=[c-e,c+e]
        F+=[(s+2*i,s+2*i+1,s+2*i+3,s+2*i+2) for i in range(K)]
    return mesh('blade',V,F,CO[mat])
def kelp(seed,H=7.):
    g=np.random.default_rng(seed); t=Tubes(6); V=[];F=[]; n=int(H*6); P=[]; 
    for i in range(n+1): q=i/n; P.append(np.array([.35*math.sin(q*4+seed),.25*math.sin(q*3+2*seed),H*q]))
    t.add(P,np.linspace(.022,.010,n+1))
    for i in range(3,n):
        for sd in(-1,1):
            a=g.uniform(0,6.28); L=g.uniform(.5,.95); s=len(V); d=np.array([math.cos(a)*sd,math.sin(a)*sd,.35]); sidev=np.array([-math.sin(a),math.cos(a),0]); K=7
            for j in range(K+1): q=j/K; c=P[i]+d*L*q+[0,0,-.30*L*q*q+.02*math.sin(9*q+a)]; w=.085*math.sin(min(1,q*1.15+.08)*np.pi)**.7; V+=[c-sidev*w,c+sidev*w+[0,0,.02*math.sin(8*q)]]
            F+=[(s+2*j,s+2*j+1,s+2*j+3,s+2*j+2) for j in range(K)]
    a=t.mesh('stem',CO['kelp']); b=mesh('kelpb',V,F,CO['kelp']); return a,b
def floor(name,ox,mat,fn,w=60,d=46,n=420):
    x=np.linspace(-1,1,n); x=np.sign(x)*np.abs(x)**1.7*w/2+ox; y=-5+np.linspace(0,1,n)**1.8*d; X,Y=np.meshgrid(x,y); Z=fn(X-ox,Y); V=np.stack([X,Y,Z],-1).reshape(-1,3); i=np.arange(n*n).reshape(n,n); F=np.stack([i[:-1,:-1],i[:-1,1:],i[1:,1:],i[1:,:-1]],-1).reshape(-1,4); col.objects.link(bpy.data.objects.new(name,mesh(name,V,F,mat)))
def sn(X,Y,seed,f,o=4): return sinN(np.stack([X.ravel(),Y.ravel(),0*X.ravel()],1),seed,f,o).reshape(np.shape(X))
def rip(X,Y): return .016*np.sin(Y*9+1.6*sn(X,Y,3,.5,2)+X*1.2)**2
FL=dict(lib=lambda X,Y:.16*sn(X,Y,1,.22,3)+rip(X,Y)+.05*np.maximum(np.abs(X)-3,0)**1.2,game=lambda X,Y:.22*sn(X,Y,2,.4,4)+.03*np.maximum(np.abs(X)-1.5,0)**1.7+.035*np.maximum(Y-5,0)**1.3,match=lambda X,Y:.18*sn(X,Y,4,.25,4),crew=lambda X,Y:.16*sn(X,Y,5,.8,5)+.05*np.maximum(Y-5,0)**1.3+.10*np.maximum(np.abs(X)-3,0)**1.3,set=lambda X,Y:-1.2+.15*sn(X,Y,6,.2,3)+rip(X,Y)-.02*Y)
for k,m in(('lib',SAND),('game',SAND),('match',SILT),('crew',LAVA),('set',SAND)): floor('floor_'+k,OX[k],m,FL[k])
def at(k,x,y): return float(FL[k](np.array([[x]]),np.array([[y]]))[0,0])
# ---------- scanned models ----------
def load(n):
    with bpy.data.libraries.load(f'{R}/assets/{n}/{n}.blend') as(a,b): b.objects=list(a.objects)
    o=[x for x in b.objects if x and x.type=='MESH' and '_LOD' not in x.name or x and x.type=='MESH' and 'LOD0' in x.name]; return o
def inst(o,x,y,z,s=1.,rz=0.,rx=0.,ry=0.,mat=None,base=None):
    A=Matrix.Translation((x,y,z))@Euler((rx,ry,rz)).to_matrix().to_4x4()@Matrix.Diagonal((s,s,s,1)); q=bpy.data.objects.new(o.name,o.data); q.matrix_world=A@(base if base is not None else Matrix()); col.objects.link(q); return q
RK=[]
for n in('namaqualand_boulder_02','namaqualand_boulder_05','rock_07','rock_09'):
    o=load(n)[0]; b=np.array(o.bound_box); s=(b.max(0)-b.min(0)).max(); c=(b.max(0)+b.min(0))/2; c[2]=b[:,2].min()+.15*(b[:,2].max()-b[:,2].min()); RK.append((o,Matrix.Diagonal((1/s,1/s,1/s,1))@Matrix.Translation(-Vector(c)))); print(n,b.max(0)-b.min(0))
def over(mat,name,tint,blend):      # algae / encrusting growth: tint the scanned rock
    m=mat.copy(); m.name=name; t=m.node_tree; p=[n for n in t.nodes if n.type=='BSDF_PRINCIPLED'][0]; i=p.inputs['Base Color']; q=t.nodes.new('ShaderNodeMix'); q.data_type='RGBA'; q.blend_type='MULTIPLY'; q.inputs[0].default_value=1.
    if i.is_linked: t.links.new(i.links[0].from_socket,q.inputs[6])
    else: q.inputs[6].default_value=i.default_value
    g=t.nodes.new('ShaderNodeNewGeometry'); z=t.nodes.new('ShaderNodeTexNoise'); z.inputs['Scale'].default_value=2.2; z.inputs['Detail'].default_value=6; t.links.new(g.outputs[0],z.inputs[0]); r=t.nodes.new('ShaderNodeValToRGB'); r.color_ramp.elements[0].position=.38; r.color_ramp.elements[1].position=.62; r.color_ramp.elements[0].color=c4(tint); r.color_ramp.elements[1].color=c4(blend); t.links.new(z.outputs[0],r.inputs[0]); t.links.new(r.outputs[0],q.inputs[7]); t.links.new(q.outputs[2],i); return m
RM={k:[] for k in('reef','dark','vent')}
for o,_ in RK:
    s=o.data.materials[0]; RM['reef'].append(over(s,'reef',(.75,.42,.62),(.62,.74,.40))); RM['dark'].append(over(s,'dark',(.30,.36,.34),(.45,.48,.42))); RM['vent'].append(over(s,'vent',(.10,.09,.09),(.22,.19,.18)))
def rock(k,kind,x,y,s,rz=None,sink=0.,j=None):
    j=int(G.integers(len(RK))) if j is None else j; o,b=RK[j]; q=inst(o,OX[k]+x,y,at(k,x,y)-sink,s,G.uniform(0,6.28) if rz is None else rz,G.normal()*.12,G.normal()*.12,base=b); q.material_slots[0].link='OBJECT'; q.material_slots[0].material=RM[kind][j]; return q
ST=[staghorn(s,m) for s,m in((1,'stag'),(2,'stag2'),(3,'stag'),(4,'stag2'))]; FA=[fan(5),fan(6)]; TA=[table(7),table(8)]; BR=[brain(9),brain(10)]; TU=[tubes_(11),tubes_(12)]; AN=[anem(13),anem(14)]; GR=[blades(s,'grass',26,.45,.010) for s in(15,16)]; KE=[kelp(1),kelp(2),kelp(3)]
# rays onto the ground+rocks so growth sits on real surfaces
def drop(k,x,y):
    bpy.context.view_layer.update(); ok,loc,nrm,_,_,_=sc.ray_cast(bpy.context.evaluated_depsgraph_get(),Vector((OX[k]+x,y,9)),Vector((0,0,-1))); return (loc,nrm) if ok else (Vector((OX[k]+x,y,0)),Vector((0,0,1)))
def grow(k,L,x,y,s,sink=.03,tilt=.6):
    p,n=drop(k,x,y); o=put(L[int(G.integers(len(L)))],0,0,0); q=Vector((0,0,1)).lerp(n,tilt).normalized().rotation_difference(Vector((0,0,1))).inverted(); o.matrix_world=Matrix.Translation(p-n*sink*s)@q.to_matrix().to_4x4()@Euler((0,0,G.uniform(0,6.28))).to_matrix().to_4x4()@Matrix.Scale(s*G.uniform(.8,1.2),4); return o
def facefan(o): o.matrix_world=Matrix.Translation(o.matrix_world.translation)@Euler((0,G.normal()*.1,G.normal()*.5)).to_matrix().to_4x4()@Matrix.Scale(o.matrix_world.median_scale,4)
# 1 Library: bright shallows. Sand, a few coral heads, seagrass
for x,y,s in((-4.6,7.5,3.2),(5.0,8.2,3.0),(3.1,5.2,1.3),(-2.6,11.5,3.),(8.5,14,5.),(-9,15,5.5),(1.6,15,2.6),(2.0,3.4,.55)): rock('lib','reef',x,y,s,sink=.1*s)
for x,y in((-4.6,7.2),(5.0,7.9),(3.1,5.1),(-2.6,11.2),(8.3,13.5),(1.6,14.8)):
    for _ in range(9): a,r=G.uniform(0,6.28),G.uniform(0,1.); K=[ST,TA,BR,AN,TU][int(G.integers(5))]; grow('lib',K,x+math.cos(a)*r*1.25,y+math.sin(a)*r,G.uniform(.45,.9)*(.32 if K is BR else 1))
for _ in range(70): x,y=G.uniform(-8,8),G.uniform(3.4,13); grow('lib',GR,x+1.5*math.sin(y),y,G.uniform(.5,1.),tilt=.2) if sn(np.array([[x]]),np.array([[y]]),8,.5,2)[0,0]>.25 else 0
# 2 Game: dense reef on both sides with a sandy gap
for x,y,s in((-3.4,5.4,2.6),(3.6,5.0,2.8),(-5.6,8.,4.4),(6.2,8.4,4.6),(-2.2,9.6,2.6),(2.8,10.5,3.2),(-8.,13,6.),(8.5,14,6.5),(.4,14.5,4.),(1.5,3.6,.8),(-1.5,3.3,.6)): rock('game','reef',x,y,s,sink=.08*s)
for _ in range(330):
    x=G.uniform(-7,7); y=G.uniform(3.0,13.5)
    if abs(x-.2)<.55+.03*y and G.random()<.8: continue
    K=[ST,ST,TA,BR,AN,TU,ST][int(G.integers(7))]; grow('game',K,x,y,G.uniform(.55,1.15)*(.34 if K is BR else 1))
for _ in range(26): x=G.choice([-1,1])*G.uniform(1.6,6); facefan(grow('game',FA,x,G.uniform(4,11),G.uniform(.55,1.0),tilt=0))
# 3 Match: the wreck
S=load('dutch_ship_large_01'); bb=np.vstack([[ (o.matrix_basis@Vector(c))[:] for c in o.bound_box] for o in S]); print('ship',len(S),bb.min(0),bb.max(0)); L=(bb.max(0)-bb.min(0)); k=22/max(L); 
for o in S: inst(o,OX['match']+3.2,14.5,-1.6,k,math.radians(62),math.radians(0),math.radians(21),base=o.matrix_basis.copy())
for n,P in(('cannon_01',[(-1.6,5.0,1.,.5,.35),(2.9,6.3,1.,2.4,-.25)]),('wine_barrel_01',[(1.35,4.4,1.,1.1,1.45),(-3.0,6.6,1.,.4,1.5),(.5,7.4,1.,2.,.2)]),('treasure_chest',[(-.35,5.6,1.1,.5,.12)])):
    for x,y,s,rz,rx in P:
        for o in load(n): inst(o,OX['match']+x,y,at('match',x,y)-.03,s,rz,rx if n!='wine_barrel_01' else rx,0,base=o.matrix_basis.copy())
for x,y,s in((-4.4,7.5,2.),(5.2,6.,1.5),(-7,12,3.5),(-2.2,3.6,.5),(2.2,3.3,.45)): rock('match','dark',x,y,s,sink=.1*s)
for _ in range(26): grow('match',GR,G.uniform(-6,6),G.uniform(3.4,9),G.uniform(.4,.9),tilt=.2)
# 4 Crew: the vent. chimneys + rocks to sit around, tube worms
def chimney(seed,H,r0):
    n=150; k=72; z=np.linspace(0,1,n); a=np.linspace(0,2*np.pi,k,endpoint=False); Z,A=np.meshgrid(z,a,indexing='ij'); V=np.stack([np.cos(A),np.sin(A),Z*H*1.4],-1).reshape(-1,3); w=sinN(V,seed,2.2,5).reshape(n,k); r=r0*(1-.62*Z**.7)*(1+.30*w)+r0*.9*np.exp(-Z*9); ox=.10*H*np.sin(Z*3+seed); return mesh('chim',np.stack([np.cos(A)*r+ox,np.sin(A)*r,Z*H+.06*w],-1).reshape(-1,3),[(i*k+j,i*k+(j+1)%k,(i+1)*k+(j+1)%k,(i+1)*k+j) for i in range(n-1) for j in range(k)],LAVA)
VX,VY=-1.75,4.4
for i,(dx,dy,H,r) in enumerate(((0,0,.95,.26),(.42,.28,.62,.17),(-.40,.22,.74,.19),(.12,.62,1.25,.24))): put(chimney(20+i,H,r),OX['crew']+VX+dx,VY+dy,at('crew',VX+dx,VY+dy)-.05,rz=i*1.7)
for x,y,s,j in((-3.6,4.9,1.3,0),(.35,5.3,1.5,1),(-.2,3.7,.7,2),(-3.0,3.3,.6,3),(3.4,5.4,2.4,0),(5.2,8,4.2,1),(-6.5,8.5,4.6,0),(-1.4,9.5,4.4,1),(2.2,11,4.,0),(2.3,3.7,.55,2)): rock('crew','vent',x,y,s,sink=.12*s,j=j)
np.save('tops.npy',np.array([[OX['crew']+VX+dx+.10*H*math.sin(3+20+i)*math.cos(i*1.7),VY+dy+.10*H*math.sin(3+20+i)*math.sin(i*1.7),at('crew',VX+dx,VY+dy)+H-.08,H] for i,(dx,dy,H,r) in enumerate(((0,0,.95,.26),(.42,.28,.62,.17),(-.40,.22,.74,.19),(.12,.62,1.25,.24)))]))
W_=[tubes_(31,'worm',16,.42,.016),tubes_(32,'worm',16,.50,.016)]
def plumes(seed): 
    g=np.random.default_rng(seed); t=Tubes(5)
    for _ in range(60): d=vec(g,1.2); t.add([[0,0,0],d*.05,d*.10+[0,0,.01]],[.006,.009,.004])
    return t.mesh('plume',CO['plume'])
PL=plumes(33)
for x,y in((-2.75,4.35),(-.85,4.5),(-2.5,5.2),(1.5,4.6),(2.9,4.6),(-4.4,5.6)):
    p,n=drop('crew',x,y); g=np.random.default_rng(int(abs(x)*100)); t=Tubes(8)
    for _ in range(22): d=vec(g,2.2); b=np.r_[g.normal(size=2)*.13,-.04]; H=g.uniform(.18,.55); e=b+d*H; t.add([b,b+d*H*.5+np.r_[g.normal(size=2)*.02,0],e],[.013,.014,.016]); put(PL,p[0]+e[0],p[1]+e[1],p[2]+e[2],G.uniform(.6,.95),G.uniform(0,6))
    put(t.mesh('worms',CO['worm']),*p)
# 5 Settings: open water at the edge of a kelp stand
for x,y,i in((-3.9,6.4,0),(-5.2,8.5,1),(-4.5,10.5,2),(-6.8,9.8,0),(4.9,7.4,1),(5.4,8.2,0),(-3.2,8.0,2),(-4.4,7.4,1),(6.2,9.6,2),(5.6,11.5,0),(7.6,12.5,1),(-7.5,13.5,2),(3.9,14.,0),(-3.4,14.5,1),(8.6,9.,2)):
    r=G.uniform(0,6.28); s=G.uniform(.9,1.25); z=at('set',x,y)-.1
    for m in KE[i]: put(m,OX['set']+x,y,z,s,r)
for x,y,s in((-4.2,6.6,1.6),(5.2,7.8,1.9),(6.3,10.5,2.5),(-6.5,10,2.6)): rock('set','reef',x,y,s,sink=.15*s)
# ---------- light + camera ----------
sl=bpy.data.lights.new('sun','SUN'); sl.energy=4; sl.angle=.06; so=bpy.data.objects.new('sun',sl); so.matrix_world=Euler((math.radians(-24),math.radians(14),0)).to_matrix().to_4x4(); col.objects.link(so)
for i,(x,y,z,e,r,c) in enumerate(((VX,VY-.15,1.25,330,.25,(1.,.32,.07)),(VX+.35,VY-.95,.35,95,.18,(1.,.26,.05)))):
    l=bpy.data.lights.new(f'vent{i}','POINT'); l.energy=e; l.shadow_soft_size=r; l.color=c; o=bpy.data.objects.new(f'vent{i}',l); o.location=(OX['crew']+x,y,z); col.objects.link(o)
w=bpy.data.worlds.new('w'); sc.world=w; w.use_nodes=True; w.node_tree.nodes['Background'].inputs[0].default_value=(.10,.34,.46,1); w.node_tree.nodes['Background'].inputs[1].default_value=1.
c=bpy.data.objects.new('cam',bpy.data.cameras.new('cam')); c.data.lens=26; c.data.sensor_width=36; col.objects.link(c); sc.camera=c
bpy.ops.wm.save_as_mainfile(filepath=R+'/sea.blend',compress=False); print('objects',len(sc.objects))
