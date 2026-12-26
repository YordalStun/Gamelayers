# Builds the Deep Sea world: five spots, 80 m apart along X, each looking along +Y. Saves sea.blend
import bpy,numpy as np,math,os,cv2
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
def coral(name,a,b,tip=None,ns=9.,bump=.5,tr=.0,rough=.75,pat=None,ps=4.,dust=.45):
    m=M(name); g=m.n('TexCoord'); geo=m.n('NewGeometry'); oi=m.n('ObjectInfo'); T=(m.n('Attribute',attribute_name='t'),2); nz=m.n('TexNoise',i_Vector=(g,'Object'),i_Scale=ns,i_Detail=7.,i_Roughness=.65); h=m.n('Math',operation='MULTIPLY_ADD',i_0=(nz,0),i_1=.5,i_2=-.25); h=m.n('Math',operation='ADD',i_0=T,i_1=(h,0)); q=m.n('ValToRGB',i_Fac=(h,0)); e=q.color_ramp.elements; tip=tip or b
    e[0].position=.0; e[0].color=c4(a); e[1].position=1.; e[1].color=c4(tip); w=e.new(.55); w.color=c4(b); w=e.new(.86); w.color=c4(b,1.12); c=(q,0)
    if pat: 
        P=m.n('TexImage',image=img(f'assets/tex/{pat}.png',True),i_Vector=(m.n('Mapping',i_Vector=(g,'UV'),i_Scale=(ps,ps,ps)),0)); c=m.mix((m.n('MapRange',i_Value=(P,0),i_1=.25,i_2=.7),0),m.mix(1.,c,c4((.38,.36,.30)),'MULTIPLY'),c)
    f2=m.n('TexNoise',i_Vector=(geo,0),i_Scale=38.,i_Detail=4.); c=m.mix(.75,c,m.mix((m.n('MapRange',i_Value=(f2,0),i_1=.3,i_2=.7),0),c4((.62,.62,.6)),c4((1.3,1.28,1.22))),'MULTIPLY')
    c=(m.n('HueSaturation',i_Color=c,i_Saturation=(m.n('MapRange',i_Value=(oi,'Random'),i_3=.65,i_4=1.05),0),i_Value=(m.n('MapRange',i_Value=(oi,'Random'),i_3=.6,i_4=1.25),0),i_Hue=(m.n('MapRange',i_Value=(oi,'Random'),i_3=.475,i_4=.525),0)),0)
    if dust: up=m.n('SeparateXYZ',i_Vector=(geo,'Normal')); f3=m.n('TexNoise',i_Vector=(geo,0),i_Scale=6.,i_Detail=6.); k=m.n('Math',operation='MULTIPLY',i_0=(m.n('MapRange',i_Value=(up,2),i_1=.35,i_2=1.),0),i_1=(m.n('MapRange',i_Value=(f3,0),i_1=.42,i_2=.68,i_4=dust),0)); c=m.mix((k,0),c,c4((.36,.32,.25)))
    v=m.n('TexVoronoi',i_Vector=(g,'Object'),i_Scale=95.); bp=m.n('Bump',i_Strength=bump,i_Distance=.006,i_Height=(v,0)); bp=m.n('Bump',i_Strength=bump*.8,i_Distance=.02,i_Height=(nz,0),i_Normal=(bp,0))
    if pat: bp=m.n('Bump',i_Strength=.9,i_Distance=.018,i_Height=(P,0),i_Normal=(bp,0))
    p=m.n('BsdfPrincipled',i_Base_Color=c,i_Roughness=rough,i_Normal=(bp,0))
    return m.out(p) if not tr else m.out(m.n('MixShader',i_0=tr,i_1=(p,0),i_2=(m.n('BsdfTranslucent',i_Color=c),0)))
CO=dict(stag=coral('stag',(.09,.06,.035),(.26,.18,.095),(.66,.58,.46)),stag2=coral('stag2',(.07,.07,.065),(.19,.20,.24),(.50,.55,.70)),stag3=coral('stag3',(.08,.07,.03),(.25,.24,.10),(.62,.60,.36)),table=coral('table',(.06,.05,.03),(.24,.20,.12),(.56,.50,.38)),brain=coral('brain',(.13,.13,.06),(.33,.32,.15),pat='laby',ps=2.6,dust=.3),star=coral('star',(.16,.10,.045),(.36,.25,.11),pat='cups',ps=3.4,dust=.35),lump=coral('lump',(.14,.10,.10),(.30,.22,.23),pat='cups',ps=5.,dust=.4),fan=coral('fan',(.10,.03,.06),(.30,.11,.20),(.40,.18,.29),ns=30.,bump=.3,tr=.3,dust=0),tube=coral('tube',(.14,.08,.045),(.42,.25,.12),(.58,.42,.24),ns=16.,bump=.9),pink=coral('pink',(.16,.10,.07),(.36,.25,.18),(.74,.62,.54),tr=.25,rough=.4,dust=0),
 kelp=coral('kelp',(.10,.085,.02),(.24,.17,.035),(.30,.22,.05),ns=3.,bump=.25,tr=.6,rough=.38,dust=.12),grass=coral('grass',(.03,.05,.02),(.10,.15,.05),(.20,.22,.09),ns=3.,bump=.1,tr=.45,rough=.5,dust=.2),turf=coral('turf',(.05,.045,.02),(.13,.12,.05),(.20,.17,.08),ns=5.,bump=0.,tr=.25,rough=.8,dust=0),worm=coral('worm',(.34,.31,.26),(.62,.58,.50),(.72,.68,.60),ns=22.,bump=.5,rough=.45,dust=.2),plume=coral('plume',(.22,.008,.008),(.50,.022,.018),(.62,.05,.04),ns=16.,bump=.4,tr=.35,rough=.35,dust=0))
def ground(name,tx,sc_,tint=(1,1,1),bump=.03,dark=None):
    m=M(name); g=m.n('NewGeometry'); mp=m.n('Mapping',i_Vector=(g,0),i_Scale=(sc_,)*3); im=lambda k,d:m.n('TexImage',image=img(f'assets/tex/{tx}_{k}.jpg' if os.path.exists(f'assets/tex/{tx}_{k}.jpg') else f'assets/tex/{tx}_{k}.png',d),i_Vector=(mp,0))
    c=m.mix(1.,(im('diff',False),0),c4(tint),'MULTIPLY'); nz=m.n('TexNoise',i_Vector=(g,0),i_Scale=.6,i_Detail=5.); c=m.mix((m.n('MapRange',i_Value=(nz,0),i_1=.4,i_2=.7),0),c,m.mix(1.,c,c4((.62,.66,.6)),'MULTIPLY')); b=m.n('Bump',i_Strength=.8,i_Distance=bump,i_Height=(im('disp',True),0))
    return m,m.n('BsdfPrincipled',i_Base_Color=c,i_Roughness=.85,i_Normal=(b,0))
_m,_b=ground('sand','coast_sand_02',.35,(1.05,1.,.9)); SAND=_m.out(_b); _m,_b=ground('silt','aerial_beach_01',.25,(.42,.42,.42)); SILT=_m.out(_b)
def lava(name='lava',glow=1.):
    m,b=ground(name,'rock_pitted_mossy',.55,(.105,.095,.095),.05); g=m.n('NewGeometry'); src=b.inputs['Base Color'].links[0].from_socket; hs=m.n('HueSaturation',i_Saturation=.25); m.t.links.new(src,hs.inputs['Color']); z=m.n('TexNoise',i_Vector=(g,0),i_Scale=3.2,i_Detail=8.,i_Roughness=.7); rp=m.n('ValToRGB',i_Fac=(z,0)); e=rp.color_ramp.elements; e[0].position=.40; e[0].color=(1,1,1,1); e[1].position=.80; e[1].color=(5.2,4.9,4.3,1); q=e.new(.60); q.color=(2.6,1.35,.55,1); q=e.new(.52); q.color=(1.1,.95,.85,1); c=m.mix(1.,(hs,0),(rp,0),'MULTIPLY'); m.t.links.new(c[0].outputs[c[1]],b.inputs['Base Color'])
    if not glow: return m.out(b)
    w=m.n('TexNoise',i_Vector=(g,0),i_Scale=1.6,i_Detail=6.); ad=m.n('VectorMath',operation='MULTIPLY_ADD'); m.t.links.new(w.outputs[1],ad.inputs[0]); ad.inputs[1].default_value=(.7,.7,.7); m.t.links.new(g.outputs[0],ad.inputs[2]); v=m.n('TexVoronoi',feature='DISTANCE_TO_EDGE',i_Vector=(ad,0),i_Scale=1.7); cr=m.n('MapRange',i_Value=(v,0),i_1=.0,i_2=.013,i_3=1.,i_4=0.); d=m.n('VectorMath',operation='DISTANCE',i_0=(g,0)); d.inputs[1].default_value=(OX['crew']-1.75,4.4,.0); fa=m.n('MapRange',i_Value=(d,1),i_1=.2,i_2=1.25,i_3=1.,i_4=0.); br=m.n('MapRange',i_Value=(m.n('TexNoise',i_Vector=(g,0),i_Scale=2.3,i_Detail=3.),0),i_1=.50,i_2=.62)
    k=m.n('Math',operation='MULTIPLY',i_0=(cr,0),i_1=(fa,0)); k=m.n('Math',operation='MULTIPLY',i_0=(k,0),i_1=(br,0)); s_=m.n('Math',operation='MULTIPLY',i_0=(k,0),i_1=3.4*glow); e=m.n('Emission',i_Color=(1.,.13,.012,1),i_Strength=(s_,0)); return m.out(m.n('AddShader',i_0=(b,0),i_1=(e,0)))
CHIM=lava('chim',.8)
LAVA=lava()
# ---------- meshes ----------
def mesh(name,V,F,mat,smooth=True,t=None):
    me=bpy.data.meshes.new(name); me.from_pydata([tuple(v) for v in V],[],[tuple(f) for f in F]); me.materials.append(mat); me.polygons.foreach_set('use_smooth',[smooth]*len(me.polygons)); me.update(); V=np.asarray(V,float); z=V[:,2]; t=(z-z.min())/max(1e-6,z.max()-z.min()) if t is None else np.asarray(t,float); me.attributes.new('t','FLOAT','POINT').data.foreach_set('value',t.astype(np.float32)); return me
def put(me,x,y,z,s=1.,rz=0.,rx=0.,ry=0.,sz=None): o=bpy.data.objects.new(me.name,me); o.matrix_world=Matrix.Translation((x,y,z))@Euler((rx,ry,rz)).to_matrix().to_4x4()@Matrix.Diagonal((s,s,sz or s,1)); col.objects.link(o); return o
class Tubes:
    def __init__(s,k=7): s.V=[];s.F=[];s.T=[];s.k=k;s.n=0
    def add(s,P,r,cap=True,t=(0.,1.)):
        P=np.asarray(P,float); r=np.broadcast_to(np.asarray(r,float),(len(P),)); k=s.k; T=np.gradient(P,axis=0); T/=np.linalg.norm(T,axis=1,keepdims=True)+1e-9; u=np.cross(T[0],[.31,.52,.79]); u/=np.linalg.norm(u); a=np.arange(k)*2*np.pi/k
        for i in range(len(P)):
            u=u-T[i]*(u@T[i]); u/=np.linalg.norm(u)+1e-9; v=np.cross(T[i],u); s.V.append(P[i]+r[i]*(np.cos(a)[:,None]*u+np.sin(a)[:,None]*v))
        s.T.append(np.repeat(np.linspace(t[0],t[1],len(P)),k)); b=s.n
        for i in range(len(P)-1):
            for j in range(k): q=(j+1)%k; s.F.append((b+i*k+j,b+i*k+q,b+i*k+k+q,b+i*k+k+j))
        s.n+=k*len(P)
        if cap: s.V.append((P[-1]+T[-1]*r[-1]*.8)[None]); s.T.append(np.array([t[1]])); s.F+=[(b+(len(P)-1)*k+j,b+(len(P)-1)*k+(j+1)%k,s.n) for j in range(k)]; s.n+=1
    def mesh(s,name,mat): return mesh(name,np.vstack(s.V),s.F,mat,t=np.concatenate(s.T))
def vec(g,up=.6): d=g.normal(size=3); d[2]=abs(d[2])+up; return d/np.linalg.norm(d)
def staghorn(seed,mat,n0=8,spread=1.,th=.021,depth=5,L0=.21):
    g=np.random.default_rng(seed); t=Tubes(7)
    def br(p,d,r,L,k):
        P=[p]; D=d
        for i in range(5): D=D+g.normal(size=3)*.12+np.array([0,0,.09]); D/=np.linalg.norm(D); P.append(P[-1]+D*L/5)
        last=k==0; t.add(P,np.linspace(r,r*(.78 if not last else .55),6)*(1+.09*g.normal(size=6)),t=(.72*(1-(k+1)/depth),.72*(1-k/depth)) if not last else (.55,1.))
        if k:
            for _ in range(g.integers(2,4)): i=g.integers(1,6); e=D+g.normal(size=3)*.70*spread; e[2]+=.12; br(P[i],e/np.linalg.norm(e),max(r*.80,.0085),L*g.uniform(.60,.95),k-1)
    for _ in range(n0): d=g.normal(size=3)*spread; d[2]=abs(d[2])+.55; br(np.r_[g.normal(size=2)*.09,0],d/np.linalg.norm(d),th,g.uniform(.8,1.3)*L0,depth-1)
    return t.mesh('stag',CO[mat])
def fan(seed):
    g=np.random.default_rng(seed); t=Tubes(5)
    def br(p,a,r,L,k):
        P=[p]; b=a
        for i in range(4): b+=g.normal()*.10; P.append(P[-1]+np.array([math.sin(b),.06*g.normal(),math.cos(b)])*L/4)
        t.add(P,np.linspace(r,r*.7,5),k==0,t=(1-(k+1)/9,1-k/9))
        if k: 
            for q in(-1,1): br(P[-1],a+q*g.uniform(.18,.42),r*.72,L*g.uniform(.78,.95),k-1)
            if g.random()<.8: br(P[2],a+g.choice([-1,1])*g.uniform(.5,.8),r*.55,L*.7,max(0,k-2))
    br(np.zeros(3),0.,.020,.19,8); return t.mesh('fan',CO['fan'])
def table(seed):       # plate coral: a low stem and a broad plate crowded with little upright fingers
    g=np.random.default_rng(seed); t=Tubes(6); t.add([[0,0,-.05],[.02,0,.10],[0,.02,.20]],[.11,.07,.12],t=(0,.1)); ph=g.uniform(0,6.28,3); R=lambda a:.72*(1+.13*np.sin(a*2+ph[0])+.09*np.sin(a*5+ph[1])+.05*np.sin(a*11+ph[2])); Z=lambda x,y:.21+.11*(x*x+y*y)+.05*np.sin(3*x+ph[0])*np.cos(3*y+ph[1])
    for a in np.linspace(0,2*np.pi,70,endpoint=False): P=[np.array([math.cos(a+.2*q),math.sin(a+.2*q),0])*R(a)*q for q in np.linspace(.05,1,8)]; t.add([p+[0,0,Z(p[0],p[1])] for p in P],np.linspace(.034,.014,8),t=(.1,.75))
    for i in range(1500):
        q=math.sqrt((i+.5)/1500); a=i*2.39996; p=np.array([math.cos(a),math.sin(a)])*q*R(a%6.2832)+g.normal(size=2)*.008; b=np.r_[p,Z(*p)]; o=np.r_[p*.55*q,0]+g.normal(size=3)*.22; o[2]=1; h=g.uniform(.03,.062); t.add([b,b+o*h*.55,b+o*h],[.0105,.0095,.006],t=(.35,1.))
    return t.mesh('table',CO['table'])
def ico(n): 
    import bmesh; b=bmesh.new(); bmesh.ops.create_icosphere(b,subdivisions=n,radius=1.); V=np.array([v.co[:] for v in b.verts]); F=[[v.index for v in f.verts] for f in b.faces]; b.free(); return V,F
def sinN(V,seed,f,o=4):
    g=np.random.default_rng(seed); s=0
    for i in range(o): 
        for _ in range(3): s=s+np.sin(V@(g.normal(size=3)*f*2**i)+g.uniform(0,6.28))/2**i
    return s/3
def dome(seed,kind,lobes=0,flat=.74):       # massive corals; the skin pattern is mapped from the top down
    V,F=ico(6 if kind!='brain' else 7); w=sinN(V,seed,1.4,2); 
    if lobes: g=np.random.default_rng(seed); D=g.normal(size=(lobes,3)); D[:,2]=abs(D[:,2])*.8; D/=np.linalg.norm(D,axis=1,keepdims=True); c=(V@D.T); w=w*.4+3.2*(np.max(np.clip((c-.80)/.20,0,1)**.5,1))-1.2
    uv=np.stack([V[:,0]/(1.02+V[:,2]),V[:,1]/(1.02+V[:,2])],1)*.5; uv=uv+.018*np.stack([sinN(V,seed+7,3.,2),sinN(V,seed+8,3.,2)],1); I=cv2.imread('assets/tex/'+('laby' if kind=='brain' else 'cups')+'.png',-1).astype(np.float32)/65535; ps={'brain':2.6,'star':3.4,'lump':5.}[kind]; q=(uv*ps*1024)%1024; q=np.nan_to_num(q).astype(int)%1024; h=cv2.GaussianBlur(I[::-1],(0,0),2)[q[:,1],q[:,0]]*(V[:,2]>-.2)
    V=V*(1+.11*w+(.020*h if kind=='brain' else 0))[:,None]*[1,1,flat]; me=mesh(kind,V,F,CO[kind],t=np.clip(.35+.5*V[:,2],0,1)); ul=me.uv_layers.new(name='uv'); li=np.zeros(len(me.loops),int); me.loops.foreach_get('vertex_index',li); ul.data.foreach_set('uv',np.nan_to_num(uv[li]).ravel().astype(np.float32)); return me
def tubes_(seed,mat='tube',n=9,h=.55,r=.055):
    g=np.random.default_rng(seed); t=Tubes(20)
    for _ in range(n):
        d=vec(g,2.4); b=np.r_[g.normal(size=2)*.15,-.03]; H=h*g.uniform(.35,1.25); q=r*g.uniform(.6,1.25); K=16; P=[b+d*H*k+np.r_[.03*math.sin(k*4+b[0]*20),.03*math.sin(k*3+b[1]*20),0]*k for k in np.linspace(0,1,K)]; rr=q*(.72+.42*np.linspace(0,1,K)**.7+.06*g.normal(size=K)); t.add(P,rr,False,t=(0,1)); t.add([P[-1],P[-1]-d*.008,P[-1]-d*H*.35],[rr[-1],rr[-1]*.76,rr[-1]*.6],True,t=(.95,.0))
    return t.mesh('tubes',CO[mat])
def anem(seed,mat='pink'):
    g=np.random.default_rng(seed); t=Tubes(5)
    for _ in range(330):
        d=vec(g,.35); p=np.r_[d[:2]*.10,.05]; P=[p]
        for i in range(5): d=d+g.normal(size=3)*.16; d/=np.linalg.norm(d); P.append(P[-1]+d*.045)
        t.add(P,[.0085,.0085,.008,.0075,.007,.008],t=(0,1))
    return t.mesh('anem',CO[mat])
def blades(seed,mat,n,h,w,wave=.25,sp=.16):
    g=np.random.default_rng(seed); V=[];F=[]
    for _ in range(n):
        b=np.r_[g.normal(size=2)*sp,0]; a=g.uniform(0,6.28); L=h*g.uniform(.55,1.15); s=len(V); K=9; ph=g.uniform(0,6.28); ln=g.normal(size=2)*.18
        for i in range(K+1): q=i/K; ww=w*(1-q**3)*(.6+.4*math.sin(q*3)); c=b+[ln[0]*q*L+wave*L*.3*q*math.sin(3*q+ph),ln[1]*q*L,L*q]; e=np.array([math.cos(a+q),math.sin(a+q),0])*ww; V+=[c-e,c+e]
        F+=[(s+2*i,s+2*i+1,s+2*i+3,s+2*i+2) for i in range(K)]
    return mesh('blade',V,F,CO[mat])
def kelp(seed,H=8.):      # giant kelp: several stems, long ruffled blades each on its own float, all trailing with the current
    g=np.random.default_rng(seed); t=Tubes(6); fl=Tubes(7); V=[];F=[];TT=[]
    for st in range(3):
        n=int(H*8); a0=g.uniform(0,6.28); hh=H*g.uniform(.75,1.05); b=g.normal(size=2)*.16; P=np.array([[b[0]*(1+q*2)+.55*q**1.5+.22*math.sin(q*5+a0),b[1]*(1+2*q)+.16*math.sin(q*4+2*a0),hh*q] for q in np.linspace(0,1,n+1)]); t.add(P,np.linspace(.013,.007,n+1),t=(.2,.6))
        for i in range(4,n):
            a=a0+i*2.2+g.normal()*.3; L=g.uniform(.55,1.0)*(1.1-.35*i/n); d=np.array([math.cos(a)*.75+.62,math.sin(a)*.75,.22+.25*g.random()]); d/=np.linalg.norm(d); f=P[i]+d*.05; fl.add([P[i],P[i]+d*.02,f,f+d*.03,f+d*.045],[.003,.006,.013,.010,.004],t=(.8,1.)); f=f+d*.045; sd=np.cross(d,[0,0,1.]); sd/=np.linalg.norm(sd); up=np.cross(sd,d); K=16; s=len(V); w0=g.uniform(.062,.092); ph=g.uniform(0,6.28); cu=g.uniform(.25,.6)
            for j in range(K+1):
                q=j/K; c=f+d*L*q-[0,0,cu*L*q*q]+up*.018*math.sin(6*q+ph)+sd*.05*L*math.sin(3*q+ph); w=w0*max(.03,math.sin(min(1,q*.93+.07)*np.pi)**.55*(1-.25*q)); r1=.020*math.sin(26*q+ph); r2=.020*math.sin(26*q+ph+2.1); V+=[c-sd*w+up*r1,c+up*.004,c+sd*w+up*r2]; TT+=[.45+.4*q]*3
            for j in range(K): a_=s+3*j; F+=[(a_,a_+1,a_+4,a_+3),(a_+1,a_+2,a_+5,a_+4)]
    return t.mesh('stem',CO['kelp']),mesh('kelpb',V,F,CO['kelp'],t=TT),fl.mesh('float',CO['kelp'])
def floor(name,ox,mat,fn,w=60,d=46,n=420):
    x=np.linspace(-1,1,n); x=np.sign(x)*np.abs(x)**1.7*w/2+ox; y=-5+np.linspace(0,1,n)**1.8*d; X,Y=np.meshgrid(x,y); Z=fn(X-ox,Y); V=np.stack([X,Y,Z],-1).reshape(-1,3); i=np.arange(n*n).reshape(n,n); F=np.stack([i[:-1,:-1],i[:-1,1:],i[1:,1:],i[1:,:-1]],-1).reshape(-1,4); col.objects.link(bpy.data.objects.new(name,mesh(name,V,F,mat)))
def sn(X,Y,seed,f,o=4): return sinN(np.stack([X.ravel(),Y.ravel(),0*X.ravel()],1),seed,f,o).reshape(np.shape(X))
def rip(X,Y): return .016*np.sin(Y*9+1.6*sn(X,Y,3,.5,2)+X*1.2)**2
FL=dict(lib=lambda X,Y:.16*sn(X,Y,1,.22,3)+rip(X,Y)+.05*np.maximum(np.abs(X)-3,0)**1.2,game=lambda X,Y:.22*sn(X,Y,2,.4,4)+rip(X,Y)+.03*np.maximum(np.abs(X)-3,0)**1.25+.012*np.maximum(Y-5,0)**1.2,match=lambda X,Y:.18*sn(X,Y,4,.25,4),crew=lambda X,Y:.16*sn(X,Y,5,.8,5)+.05*np.maximum(Y-5,0)**1.3+.10*np.maximum(np.abs(X)-3,0)**1.3,set=lambda X,Y:-1.2+.15*sn(X,Y,6,.2,3)+rip(X,Y)-.02*Y)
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
SCN={}
for n in('coast_rocks_05','coast_land_rocks_02','coast_land_rocks_04'):
    with bpy.data.libraries.load(f'{R}/assets/{n}/{n}.blend') as(a,b): b.objects=[x for x in a.objects if x.endswith('LOD2')]
    SCN[n]=b.objects[0]
def over(mat,name,tint,blend):      # algae / encrusting growth: tint the scanned rock
    m=mat.copy(); m.name=name; t=m.node_tree; p=[n for n in t.nodes if n.type=='BSDF_PRINCIPLED'][0]; i=p.inputs['Base Color']; q=t.nodes.new('ShaderNodeMix'); q.data_type='RGBA'; q.blend_type='MULTIPLY'; q.inputs[0].default_value=1.
    if i.is_linked: t.links.new(i.links[0].from_socket,q.inputs[6])
    else: q.inputs[6].default_value=i.default_value
    g=t.nodes.new('ShaderNodeNewGeometry'); z=t.nodes.new('ShaderNodeTexNoise'); z.inputs['Scale'].default_value=2.2; z.inputs['Detail'].default_value=6; t.links.new(g.outputs[0],z.inputs[0]); r=t.nodes.new('ShaderNodeValToRGB'); r.color_ramp.elements[0].position=.38; r.color_ramp.elements[1].position=.62; r.color_ramp.elements[0].color=c4(tint); r.color_ramp.elements[1].color=c4(blend); t.links.new(z.outputs[0],r.inputs[0]); t.links.new(r.outputs[0],q.inputs[7]); t.links.new(q.outputs[2],i); return m
RM={k:[] for k in('reef','dark','vent')}
for o,_ in RK:
    s=o.data.materials[0]; RM['reef'].append(over(s,'reef',(.50,.36,.38),(.44,.45,.30))); RM['dark'].append(over(s,'dark',(.30,.36,.34),(.45,.48,.42))); RM['vent'].append(over(s,'vent',(.10,.09,.09),(.22,.19,.18)))
def rock(k,kind,x,y,s,rz=None,sink=0.,j=None):
    j=int(G.integers(len(RK))) if j is None else j; o,b=RK[j]; q=inst(o,OX[k]+x,y,at(k,x,y)-sink,s,G.uniform(0,6.28) if rz is None else rz,G.normal()*.12,G.normal()*.12,base=b); q.material_slots[0].link='OBJECT'; q.material_slots[0].material=RM[kind][j]; return q
def scan(k,n,x,y,z,s,rz,kind='reef',rx=0.,ry=0.):
    o=SCN[n]; q=inst(o,OX[k]+x,y,z,s,rz,rx,ry); c=dict(reef=((.50,.36,.38),(.44,.45,.30)),vent=((.10,.095,.095),(.20,.18,.17)),dark=((.30,.36,.34),(.45,.48,.42)))[kind]
    if (n,kind) not in SM: SM[n,kind]=over(o.data.materials[0],n+kind,*c)
    q.material_slots[0].link='OBJECT'; q.material_slots[0].material=SM[n,kind]; return q
SM={}
ST=[staghorn(s,m) for s,m in((1,'stag'),(2,'stag2'),(3,'stag'),(4,'stag3'))]; FA=[fan(5),fan(6)]; TA=[table(7),table(8)]; BR=[dome(9,'brain'),dome(10,'brain',flat=.62),dome(21,'star'),dome(22,'star',9,.8),dome(23,'lump',14,.9),dome(24,'lump',8,.7)]; TF=[blades(s,'turf',46,.085,.0035,.4,.055) for s in(41,42,43)]; TU=[tubes_(11),tubes_(12)]; AN=[anem(13),anem(14)]; GR=[blades(s,'grass',26,.45,.010) for s in(15,16)]; KE=[kelp(1),kelp(2),kelp(3)]
# rays onto the ground+rocks so growth sits on real surfaces
_fresh=[0]; _last=['']
def drop(k,x,y,new=True):
    _fresh[0]+=1
    if _fresh[0]%60==1 or new is None or _last[0]!=k: bpy.context.view_layer.update(); _last[0]=k
    ok,loc,nrm,_,_,_=sc.ray_cast(bpy.context.evaluated_depsgraph_get(),Vector((OX[k]+x,y,9)),Vector((0,0,-1))); return (loc,nrm) if ok else (Vector((OX[k]+x,y,0)),Vector((0,0,1)))
def grow(k,L,x,y,s,sink=.03,tilt=.6):
    p,n=drop(k,x,y); o=put(L[int(G.integers(len(L)))],0,0,0); q=Vector((0,0,1)).lerp(n,tilt).normalized().rotation_difference(Vector((0,0,1))).inverted(); o.matrix_world=Matrix.Translation(p-n*sink*s)@q.to_matrix().to_4x4()@Euler((0,0,G.uniform(0,6.28))).to_matrix().to_4x4()@Matrix.Scale(s*G.uniform(.8,1.2),4); return o
def turf(k,n,x0,x1,y0,y1,s=1.,zmin=-9,keep=lambda x,y:True):       # short algae over everything solid
    bpy.context.view_layer.update(); d=bpy.context.evaluated_depsgraph_get(); hit=[]
    for _ in range(n):
        x,y=G.uniform(x0,x1),G.uniform(y0,y1); ok,p,nr,_i,ob,_m=sc.ray_cast(d,Vector((OX[k]+x,y,9)),Vector((0,0,-1)))
        if ok and not ob.name.startswith('floor') and p.z>zmin and nr.z>.15 and ob.data.name.split('.')[0] not in('stag','fan','table','anem','blade','tubes','kelpb','stem','float') and keep(x,y): hit.append((p.copy(),nr.copy()))
    for p,nr in hit: o=put(TF[int(G.integers(3))],0,0,0); q=Vector((0,0,1)).rotation_difference(nr); o.matrix_world=Matrix.Translation(p-nr*.008)@q.to_matrix().to_4x4()@Euler((0,0,G.uniform(0,6.28))).to_matrix().to_4x4()@Matrix.Scale(s*G.uniform(.5,1.25),4)
    print('turf',k,len(hit))
def facefan(o): o.matrix_world=Matrix.Translation(o.matrix_world.translation)@Euler((0,G.normal()*.1,G.normal()*.5)).to_matrix().to_4x4()@Matrix.Scale(o.matrix_world.median_scale,4)
# 1 Library: bright shallows. Rippled sand, a few living coral heads, seagrass
scan('lib','coast_rocks_05',-4.4,7.4,at('lib',-4.4,7.4)-.10,1.15,.6); scan('lib','coast_rocks_05',5.1,8.4,at('lib',5.1,8.4)-.1,1.25,2.6); scan('lib','coast_land_rocks_02',-7.5,15.5,at('lib',-7.5,15.5)-.1,.9,.25); scan('lib','coast_land_rocks_02',8.5,16.5,at('lib',8.5,16.5)-.1,1.,2.9); scan('lib','coast_rocks_05',1.2,13.5,at('lib',1.2,13.5)-.1,.9,4.2)
for x,y,s in((3.1,5.2,.9),(2.0,3.4,.35),(-1.9,4.0,.28),(-3.0,5.6,.6)): rock('lib','reef',x,y,s,sink=.18*s)
for x,y,n,q in((-4.4,7.4,34,1.5),(5.1,8.4,36,1.6),(3.1,5.2,7,.42),(1.2,13.5,24,1.3),(-7.5,15.5,26,4.),(8.5,16.5,26,4.)):
    for _ in range(n): a,rr=G.uniform(0,6.28),G.uniform(0,1.)**.6; K=[ST,ST,TA,BR,AN,TU,BR][int(G.integers(7))]; grow('lib',K,x+math.cos(a)*rr*q,y+math.sin(a)*rr*min(q,1.6),G.uniform(.45,1.)*(.27 if K is BR else .85))
turf('lib',2600,-9,9.5,3,17)
for _ in range(210): 
    x,y=G.uniform(-9,9),G.uniform(3.4,15)
    if sn(np.array([[x]]),np.array([[y]]),8,.5,2)[0,0]>.30: grow('lib',GR,x,y,G.uniform(.4,.95),tilt=.2)
# 2 Game: a crowded reef on scanned rock, either side of a sandy gully
for n,x,y,z,s,rz in(('coast_land_rocks_02',-4.6,6.6,-.05,.62,1.25),('coast_land_rocks_02',4.9,6.4,-.05,.64,-1.15),('coast_rocks_05',-2.9,4.7,-.12,.78,.4),('coast_rocks_05',3.2,4.5,-.12,.82,3.6),('coast_rocks_05',.5,9.6,-.10,1.35,1.1),('coast_rocks_05',-2.4,8.6,-.1,1.25,5.2),('coast_rocks_05',3.9,9.2,-.1,1.4,2.2),('coast_land_rocks_02',-3.8,13.2,.1,1.15,.15),('coast_land_rocks_02',5.6,13.8,.1,1.25,3.0),('coast_land_rocks_02',0.5,17.5,.3,1.6,.1)): scan('game',n,x,y,at('game',x,y)+z,s,rz)
for x,y,s in((-4.9,5.2,1.7),(5.0,5.3,1.8),(-6.6,8.4,3.2),(7.0,8.6,3.4),(1.45,3.55,.42),(-1.35,3.35,.34),(-8.,13,4.4),(9.,14,5.)): rock('game','reef',x,y,s,sink=.14*s)
turf('game',5200,-8,8.5,2.8,15)
for i in range(620):
    x=G.uniform(-7.5,8); y=G.uniform(2.9,1+13*G.uniform(.4,1))
    if abs(x-.15)<.50+.035*y and G.random()<.93: continue
    K=[ST,ST,TA,BR,BR,AN,TU,ST][int(G.integers(8))]; grow('game',K,x,y,G.uniform(.45,1.1)*(.27 if K is BR else .62 if K is TU else .8))
for _ in range(34): x=G.choice([-1,1])*G.uniform(1.7,6.5); facefan(grow('game',FA,x,G.uniform(4,11),G.uniform(.45,.85),tilt=0))
# 3 Match: the wreck
S=load('dutch_ship_large_01'); bb=np.vstack([[ (o.matrix_basis@Vector(c))[:] for c in o.bound_box] for o in S]); print('ship',len(S),bb.min(0),bb.max(0)); L=(bb.max(0)-bb.min(0)); k=22/max(L); 
for o in S: inst(o,OX['match']+3.2,14.5,-1.6,k,math.radians(62),math.radians(0),math.radians(21),base=o.matrix_basis.copy())
for n,P in(('cannon_01',[(-1.6,5.0,1.,.5,.35),(2.9,6.3,1.,2.4,-.25)]),('wine_barrel_01',[(1.35,4.4,1.,1.1,1.45),(-3.0,6.6,1.,.4,1.5),(.5,7.4,1.,2.,.2)]),('treasure_chest',[(-.35,5.6,1.1,.5,.12)])):
    for x,y,s,rz,rx in P:
        for o in load(n): inst(o,OX['match']+x,y,at('match',x,y)-.03,s,rz,rx if n!='wine_barrel_01' else rx,0,base=o.matrix_basis.copy())
for x,y,s in((-4.4,7.5,2.),(5.2,6.,1.5),(-7,12,3.5),(-2.2,3.6,.5),(2.2,3.3,.45)): rock('match','dark',x,y,s,sink=.1*s)
scan('match','coast_land_rocks_04',0.,8.5,at('match',0,8.5)-.10,1.15,.4,'dark'); scan('match','coast_rocks_05',-5.4,8.2,at('match',-5.4,8.2)-.1,1.1,1.,'dark')
turf('match',3600,-9,12,3,17,1.5)
for i in range(330):
    x,y=G.uniform(-8,12),G.uniform(3.4,17); p,nr=drop('match',x,y,i%40==0)
    if y<8.5 and G.random()<.72: continue
    K=[FA,TU,AN,FA,ST,BR][int(G.integers(6))]; o=grow('match',K,x,y,G.uniform(.4,1.0)*(.22 if K is BR else .8)); facefan(o) if K is FA else 0
for _ in range(34): grow('match',GR,G.uniform(-6,6),G.uniform(3.4,9),G.uniform(.4,.9),tilt=.2)
# 4 Crew: the vent. chimneys + rocks to sit around, tube worms
def chimney(seed,H,r0):      # sulphide spires: lumpy, terraced, crusted
    n=230; k=110; z=np.linspace(0,1,n); a=np.linspace(0,2*np.pi,k,endpoint=False); Z,A=np.meshgrid(z,a,indexing='ij'); V=np.stack([np.cos(A),np.sin(A),Z*H*1.8],-1).reshape(-1,3); w=sinN(V,seed,2.0,6).reshape(n,k); f=sinN(V*[1,1,3],seed+3,5.,4).reshape(n,k); led=np.abs(np.sin(Z*H*9+1.2*w+seed))**6
    r=r0*(1-.60*Z**.8)*(1+.34*w+.13*f)+r0*.10*led+r0*1.5*np.exp(-Z*7)*(1+.3*w); r=np.maximum(r,.03); ox=.10*H*np.sin(Z*3+seed); return mesh('chim',np.stack([np.cos(A)*r+ox,np.sin(A)*r,Z*H+.05*w*(Z>.02)],-1).reshape(-1,3),[(i*k+j,i*k+(j+1)%k,(i+1)*k+(j+1)%k,(i+1)*k+j) for i in range(n-1) for j in range(k)],CHIM)
VX,VY=-1.75,4.4; CH=((0,.1,1.75,.34),(.72,.40,1.05,.22),(-.70,.35,1.35,.25),(.18,1.0,2.55,.36),(-1.15,.95,.85,.20),(1.25,1.05,1.5,.24))
for i,(dx,dy,H,r) in enumerate(CH): put(chimney(20+i,H,r),OX['crew']+VX+dx,VY+dy,at('crew',VX+dx,VY+dy)-.06,rz=i*1.7)
scan('crew','coast_land_rocks_02',-2.2,6.4,at('crew',-2.2,6.4)-.22,.62,.2,'vent'); scan('crew','coast_rocks_05',1.0,6.0,at('crew',1.,6.)-.16,.85,2.,'vent'); scan('crew','coast_land_rocks_02',4.4,8.6,at('crew',4.4,8.6)-.1,.8,2.7,'vent'); scan('crew','coast_rocks_05',-4.2,4.8,at('crew',-4.2,4.8)-.15,.7,4.,'vent')
for x,y,s,j in((.55,3.75,.5,1),(-.2,3.5,.3,2),(-3.0,3.3,.45,3),(3.4,5.6,1.7,0),(5.6,8.4,3.6,1),(-6.5,8.5,4.,0),(-1.4,10.5,4.4,1),(2.6,12,4.,0),(2.5,3.9,.4,2)): rock('crew','vent',x,y,s,sink=.16*s,j=j)
def pillow(seed): V,F=ico(5); w=sinN(V,seed,1.3,3); return mesh('pillow',V*(1+.16*w)[:,None]*[1.25,.9,.52],F,LAVA)
PW=[pillow(s) for s in(51,52,53,54)]
for _ in range(420): x,y=G.uniform(-7,7),3+11*G.random()**1.4; q=.10+.20*G.random()**2; put(PW[int(G.integers(4))],OX['crew']+x,y,at('crew',x,y)-.02*q,q*(1+.06*y),G.uniform(0,6.28),G.normal()*.15,G.normal()*.15)
np.save('tops.npy',np.array([[OX['crew']+VX+dx+.10*H*math.sin(3+20+i)*math.cos(i*1.7),VY+dy+.10*H*math.sin(3+20+i)*math.sin(i*1.7),at('crew',VX+dx,VY+dy)+H-.08,H] for i,(dx,dy,H,r) in enumerate(CH[:4])]))
def plume(seed):      # the red feather at the top of a giant tube worm: hundreds of fine leaves pressed together
    g=np.random.default_rng(seed); t=Tubes(4)
    for i in range(130): a=i*2.4; q=(i+.5)/130; o=np.array([math.cos(a),math.sin(a),0]); b=o*.012; h=.20*g.uniform(.75,1.1)*(1-.35*q); t.add([b,b+o*.016*(.3+q)+[0,0,h*.35],b+o*.019*(.3+q)+[0,0,h*.75],b+o*.006+[0,0,h]],[.0026,.0044,.0036,.0010],t=(.1,1.))
    return t.mesh('plume',CO['plume'])
PL=[plume(s) for s in(33,34)]
for x,y,n,sp in((-2.95,4.15,34,.17),(-.72,3.95,26,.15),(.75,4.9,42,.22),(1.75,4.5,20,.14),(3.3,5.0,44,.24),(-4.4,5.6,40,.25),(2.3,7.0,46,.32),(-.25,3.55,9,.07)):
    p,nr=drop('crew',x,y); g=np.random.default_rng(int(abs(x)*100)); t=Tubes(9)
    for _ in range(n):
        b=np.r_[g.normal(size=2)*sp,-.10]; d=np.r_[b[:2]*.9/sp*.35+g.normal(size=2)*.16,1.]; d/=np.linalg.norm(d); H=g.uniform(.18,.80)*(1.15-.35*np.hypot(*b[:2])/sp*.6); c=np.r_[g.normal(size=2)*.09,0]; P=[b+d*H*q+c*math.sin(q*np.pi) for q in np.linspace(0,1,9)]; w=g.uniform(.0085,.0135); t.add(P,w*np.linspace(.85,1.12,9)*(1+.05*g.normal(size=9)),t=(0,1)); e=P[-1]; dd=(P[-1]-P[-2]); dd/=np.linalg.norm(dd)
        if g.random()<.62: o=put(PL[int(g.integers(2))],0,0,0); o.matrix_world=Matrix.Translation(p+Vector(e))@Vector((0,0,1)).rotation_difference(Vector(dd)).to_matrix().to_4x4()@Euler((0,0,g.uniform(0,6))).to_matrix().to_4x4()@Matrix.Scale(w/.014*g.uniform(.55,1.0),4)
    put(t.mesh('worms',CO['worm']),*p)
# 5 Settings: open water at the edge of a kelp stand
for x,y,i in((-2.7,4.6,0),(-3.5,5.6,1),(-4.6,6.6,2),(-3.4,8.0,2),(-5.6,8.8,1),(-4.6,11.,0),(-7.6,11.8,2),(3.5,5.2,1),(4.6,6.2,0),(5.6,8.0,2),(4.3,9.6,1),(7.2,10.4,0),(5.2,13.,2),(8.6,14.,1),(-6.6,15.,0),(2.9,16.,0),(-2.6,17.,1)):
    rz=G.uniform(-.5,.5); s=G.uniform(.85,1.2); z=at('set',x,y)-.1
    for m in KE[i]: put(m,OX['set']+x,y,z,s,rz)
for x,y,s in((-3.4,5.2,.8),(4.2,5.8,.9)): scan('set','coast_rocks_05',x,y,at('set',x,y)-.1,s,G.uniform(0,6))
scan('set','coast_land_rocks_02',5.5,11.,at('set',5.5,11.)-.1,.8,2.8); scan('set','coast_land_rocks_02',-6.,12.,at('set',-6.,12.)-.1,.8,.3); turf('set',1500,-9,9,4,15,1.4)
# ---------- light + camera ----------
sl=bpy.data.lights.new('sun','SUN'); sl.energy=4; sl.angle=.06; so=bpy.data.objects.new('sun',sl); so.matrix_world=Euler((math.radians(-24),math.radians(14),0)).to_matrix().to_4x4(); col.objects.link(so)
for i,(x,y,z,e,r,c) in enumerate(((VX+.1,VY+.1,2.1,120,.30,(1.,.30,.06)),(VX+.35,VY-.75,.25,30,.22,(1.,.22,.04)),(1.5,.2,3.1,620,.5,(.80,.92,1.)))):
    l=bpy.data.lights.new(f'vent{i}','POINT'); l.energy=e; l.shadow_soft_size=r; l.color=c; o=bpy.data.objects.new(f'vent{i}',l); o.location=(OX['crew']+x,y,z); col.objects.link(o)
w=bpy.data.worlds.new('w'); sc.world=w; w.use_nodes=True; w.node_tree.nodes['Background'].inputs[0].default_value=(.10,.34,.46,1); w.node_tree.nodes['Background'].inputs[1].default_value=1.
c=bpy.data.objects.new('cam',bpy.data.cameras.new('cam')); c.data.lens=26; c.data.sensor_width=36; col.objects.link(c); sc.camera=c
bpy.ops.wm.save_as_mainfile(filepath=R+'/sea.blend',compress=False); print('objects',len(sc.objects))
