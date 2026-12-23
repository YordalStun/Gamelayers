# The hut in the glade: logs, shingles, porch, stone fireplace, furniture. forest2.blend -> forest3.blend     run from ../forest
import bpy,sys,os,json,math; sys.path.insert(0,'.')
import numpy as np,cv2; from mathutils import Vector,Matrix,Euler
bpy.ops.wm.open_mainfile(filepath='forest2.blend'); D=bpy.data; sc=bpy.context.scene; R=os.path.abspath('.')+'/'; rng=np.random.default_rng(11)
OX,OY,HD=3.6,19.6,math.radians(-13.)      # where the door is, and which way the hut points
def hgt(x,y):
    x=np.asarray(x,float); y=np.asarray(y,float); px=.9*np.sin(y*.16+.4)+.05*y-.1; dd=np.abs(x-px); h=.22*np.sin(x*.31+1)*np.cos(y*.27)+.10*np.sin(x*.9+y*.6)+.05*np.sin(x*2.1-y*1.7); b=np.clip((dd-.7)/3.2,0,1); b=b*b*(3-2*b); return h*(.25+.75*b)+.42*b+.05*np.clip(np.abs(x)-7,0,30)
def W2(x,y): return OX+x*math.cos(HD)+y*math.sin(HD),OY-x*math.sin(HD)+y*math.cos(HD)      # hut -> world
def L2(X,Y): X=np.asarray(X)-OX; Y=np.asarray(Y)-OY; return X*math.cos(HD)-Y*math.sin(HD),X*math.sin(HD)+Y*math.cos(HD)
gx,gy=np.meshgrid(np.linspace(-2.8,2.8,30),np.linspace(-1.2,6.9,36)); G=hgt(*W2(gx,gy)); FZ=float(G.max()+.05); print('ground',G.min().round(2),G.max().round(2),'floor',round(FZ,2))
np.save('../hut/hut.npy',np.array([OX,OY,HD,FZ]))
# ---- what has to go: everything standing where the hut goes, and the glade's own list
J=set(json.load(open('../setup/hide.json'))); gone=0; pts={}
def P(o):
    me=o.data
    if me.name not in pts: a=np.empty(len(me.vertices)*3,np.float32); me.vertices.foreach_get('co',a); pts[me.name]=a.reshape(-1,3)[::max(1,len(a)//1500)]
    M=np.array(o.matrix_world); return pts[me.name]@M[:3,:3].T+M[:3,3]
for o in list(sc.objects):
    if o.type!='MESH' or o.name.startswith(('ground','gobo')): continue
    if o.name in J: D.objects.remove(o); gone+=1; continue
    p=P(o); x,y=L2(p[:,0],p[:,1]); tall=o.name.startswith(('trunk','br','sapstem','fir')); m=.35 if not tall else .5
    inside=(np.abs(x)<3.3+m)&(y>-1.5-m*.3)&(y<7.5+m)&(p[:,2]<FZ+5.4)
    path=(np.abs(x-np.interp(-y,[1.2,2.1,3.3,4.7,6.3,8.2],[0,-.1,-.75,-1.9,-3.3,-4.6]))<.80)&(y<-1.2)&(y>-8.6)&(p[:,2]<2.6)&(p[:,2]>.0)
    if inside.any() or (path.mean()>.12 and not o.name.startswith('lit')): D.objects.remove(o); gone+=1
print('removed',gone)
# ---- helpers
col=D.collections.new('hut'); sc.collection.children.link(col); root=D.objects.new('hut',None); root.matrix_world=Matrix.Translation((OX,OY,FZ))@Matrix.Rotation(-HD,4,'Z'); col.objects.link(root)
def img(p,data=False):
    i=D.images.load(R+p,check_existing=True)
    if data: i.colorspace_settings.name='Non-Color'
    return i
def T(k,n):
    for e in('jpg','png'):
        if os.path.exists(f'assets/tex/{k}_{n}.{e}'): return f'assets/tex/{k}_{n}.{e}'
class M:
    def __init__(s,name): s.m=D.materials.new(name); s.m.use_nodes=True; s.t=s.m.node_tree; s.t.nodes.clear()
    def n(s,k,**p):
        q=s.t.nodes.new('ShaderNode'+k)
        for a,v in p.items():
            if a.startswith('i_'):
                key=a[2:]; key=int(key) if key.isdigit() else key.replace('_',' ')
                if isinstance(v,tuple) and hasattr(v[0],'outputs'): s.t.links.new(v[0].outputs[v[1]],q.inputs[key])
                else: q.inputs[key].default_value=v
            else: setattr(q,a,v)
        return q
def mix(m,f,a,b,mode='MIX'):
    q=m.n('Mix',data_type='RGBA',blend_type=mode); L=m.t.links
    for idx,v in((0,f),(6,a),(7,b)):
        if isinstance(v,tuple) and hasattr(v[0],'outputs'): L.new(v[0].outputs[v[1]],q.inputs[idx])
        else: q.inputs[idx].default_value=v
    return (q,2)
def mat(name,k,tint=(1,1,1),sat=1.,val=1.,sc_=1.,nor=1.,moss=0.,rough=None,var=.25,upmoss=False):      # a scanned surface, with moss where it's damp
    m=M(name); uv=(m.n('TexCoord'),'UV'); mp=m.n('Mapping',i_Vector=uv); mp.inputs['Scale'].default_value=(sc_,)*3; v=(mp,0); c=(m.n('TexImage',image=img(T(k,'diff')),i_Vector=v),0); oi=m.n('ObjectInfo'); r=m.n('MapRange',i_Value=(oi,'Random'),i_3=1-var,i_4=1+var)
    h=m.n('HueSaturation',i_Saturation=sat,i_Value=val,i_Color=c); c=mix(m,1.,(h,0),(*tint,1),'MULTIPLY'); hv=m.n('HueSaturation',i_Value=(r,0),i_Color=c); c=(hv,0)
    if moss>0:
        ge=m.n('NewGeometry'); no=m.n('TexNoise',i_Scale=1.6,i_Detail=7,i_Vector=(ge,'Position')); sx=m.n('SeparateXYZ',i_Vector=(ge,'Normal')); up=m.n('MapRange',i_Value=(sx,2),i_1=-.2,i_2=.8,i_3=.0 if upmoss else 1.,i_4=1.); f=m.n('MapRange',i_Value=(no,0),i_1=.62-.30*moss,i_2=.72-.25*moss); f2=m.n('Math',operation='MULTIPLY',i_0=(f,0),i_1=(up,0)); no2=m.n('TexNoise',i_Scale=55.,i_Detail=4,i_Vector=(ge,'Position')); g=mix(m,(no2,0),(.030,.050,.010,1),(.115,.150,.030,1)); c=mix(m,(f2,0),c,g)
    b=m.n('BsdfPrincipled',i_Base_Color=c)
    if rough is None: rr=(m.n('TexImage',image=img(T(k,'rough'),True),i_Vector=v),0); m.t.links.new(rr[0].outputs[0],b.inputs['Roughness'])
    else: b.inputs['Roughness'].default_value=rough
    nm=m.n('NormalMap',i_Color=(m.n('TexImage',image=img(T(k,'nor'),True),i_Vector=v),0),i_Strength=nor); m.t.links.new(nm.outputs[0],b.inputs['Normal']); b.inputs['Specular IOR Level'].default_value=.35; m.n('OutputMaterial',i_Surface=(b,0)); return m.m
def flat(name,c,rough=.8,e=0,ec=(1,.42,.12)):
    m=M(name); b=m.n('BsdfPrincipled',i_Base_Color=(*c,1),i_Roughness=rough)
    if e: b.inputs['Emission Color'].default_value=(*ec,1); b.inputs['Emission Strength'].default_value=e
    m.n('OutputMaterial',i_Surface=(b,0)); return m.m
LOG=mat('hutlog','rough_wood',(1.0,.70,.46),1.35,.95,.9,1.3,.18,var=.22); LOGE=mat('hutend','rough_wood',(1.15,.90,.62),1.1,1.15,2.,.6); BEAM=mat('hutbeam','rough_wood',(.86,.58,.38),1.3,.85,.8,1.2,var=.12); PLK=mat('hutplank','weathered_brown_planks',(1.0,.78,.58),1.05,.95,.55,1.,var=.1); FLR=mat('hutfloor','weathered_brown_planks',(1.05,.80,.58),1.1,1.0,.5,.8,var=.05)
DECK=mat('hutdeck','brown_planks_03',(.80,.62,.46),1.,.75,.6,1.,.12); DOOR=mat('hutdoor','wood_trunk_wall',(1.25,.92,.68),1.25,1.45,.55,1.2,var=.05); SHG=mat('hutshingle','rough_wood',(.60,.50,.42),.9,.80,.8,1.2,.62,var=.0,upmoss=True); STN=mat('hutstone','rustic_stone_wall',(.80,.76,.74),.62,.80,.42,1.0,.0); STO=mat('hutstoneout','mossy_stone_wall',(.9,.9,.9),.9,.75,.5,1.,.35); SLAB=mat('hutslab','stone_floor',(.8,.78,.75),.9,.75,.5,1.,.3); SOOT=flat('hutsoot',(.012,.010,.009),.95); CLAY=flat('hutclay',(.075,.060,.043),.95); RUG=mat('hutrug','wool_boucle',(.95,.62,.50),1.25,.62,.9,.8,rough=.95,var=0.); FRINGE=flat('hutfringe',(.32,.25,.17),.95); WICK=flat('hutflame',(1,.6,.2),.5,60.,(1,.50,.16)); WAX=flat('hutwax',(.75,.66,.48),.5,.5,(1,.5,.15))
def link(n,me,loc=(0,0,0),rot=(0,0,0),s=(1,1,1),mats=(),smooth=False,bev=0):
    o=D.objects.new(n,me); o.parent=root; o.location=loc; o.rotation_euler=rot; o.scale=s if hasattr(s,'__len__') else (s,)*3; col.objects.link(o)
    for m in mats: me.materials.append(m)
    if smooth: me.polygons.foreach_set('use_smooth',[True]*len(me.polygons))
    if bev: b=o.modifiers.new('b','BEVEL'); b.width=bev; b.segments=2; b.limit_method='ANGLE'
    return o
def pym(n,V,F,U): 
    me=D.meshes.new(n); me.from_pydata([tuple(v) for v in V],[],[tuple(f) for f in F]); l=me.uv_layers.new(); k=0
    for f in U:
        for q in f: l.data[k].uv=q; k+=1
    me.update(); return me
def box(n,lo,hi,m,grain=2,bev=.008,rot=(0,0,0),piv=None):      # a beam, board or block: the grain runs along one axis
    lo,hi=np.array(lo,float),np.array(hi,float); c=(lo+hi)/2 if piv is None else np.array(piv,float); a,b=lo-c,hi-c; V=[(x,y,z) for x in(a[0],b[0]) for y in(a[1],b[1]) for z in(a[2],b[2])]; F=[(0,1,3,2),(4,6,7,5),(0,4,5,1),(2,3,7,6),(0,2,6,4),(1,5,7,3)]; N=[0,0,1,1,2,2]; off=rng.random(2)*5; U=[]
    for f,ax in zip(F,N):
        g=grain if grain!=ax else (ax+1)%3; o_=3-ax-g; U.append([(V[i][o_]+off[0]+ax*.31,V[i][g]+off[1]) for i in f])
    return link(n,pym(n,V,F,U),tuple(c),rot,mats=[m],bev=bev)
def log(p,q,r=.115,m=LOG,seg=18,bend=.012,taper=.0,ends=True):
    p,q=Vector(p),Vector(q); L=(q-p).length; n=max(3,int(L/.22)); V=[];F=[];U=[]; ph=rng.random(6)*6.28; o0=rng.random(2)*4; b1,b2=rng.normal(0,bend,2)
    for i in range(n+1):
        t=i/n; cx,cy=b1*math.sin(math.pi*t),b2*math.sin(math.pi*t)
        for j in range(seg): a=2*math.pi*j/seg; rr=r*(1-taper*t)*(1+.030*math.sin(3*a+ph[0]+t*2)+.022*math.sin(5*a+ph[1]+t*5)+.018*math.sin(2*a+9*t+ph[2])); V.append((cx+rr*math.cos(a),cy+rr*math.sin(a),L*t))
    for i in range(n):
        for j in range(seg): k=(j+1)%seg; F.append((i*seg+j,i*seg+k,(i+1)*seg+k,(i+1)*seg+j)); u=2*math.pi*r; U.append([(j/seg*u+o0[0],L*i/n+o0[1]),((j+1)/seg*u+o0[0],L*i/n+o0[1]),((j+1)/seg*u+o0[0],L*(i+1)/n+o0[1]),(j/seg*u+o0[0],L*(i+1)/n+o0[1])])
    ne=len(F)
    for f in(tuple(range(seg))[::-1],tuple(range(n*seg,(n+1)*seg))): F.append(f); U.append([(V[i][0]*1.4+.3,V[i][1]*1.4+.3) for i in f])
    me=pym('log',V,F,U); o=link('log',me,p,mats=[m,LOGE],smooth=True); o.rotation_mode='QUATERNION'; o.rotation_quaternion=(q-p).to_track_quat('Z','Y'); 
    for f in me.polygons[ne:]: f.material_index=1; f.use_smooth=False
    return o
def stone(n,lo,hi,m,k,amp=.05,res=.022,uvs=.42,faces='xXyYzZ'):      # stonework with real depth, taken from the scan's height map
    H_=cv2.imread(T(k,'disp'),0).astype(np.float32)/255; h,w=H_.shape; lo,hi=np.array(lo,float),np.array(hi,float)
    for f in faces:
        ax='xyz'.index(f.lower()); s=1 if f.isupper() else -1; a,b=[i for i in range(3) if i!=ax]
        if ax==1 or ax==0: a,b=(1-ax,2)
        nu,nv=max(2,int((hi[a]-lo[a])/res)),max(2,int((hi[b]-lo[b])/res)); uu,vv=np.meshgrid(np.linspace(lo[a],hi[a],nu),np.linspace(lo[b],hi[b],nv)); su,sv=(uu+(ax*1.37 if s>0 else ax*.6))*uvs,vv*uvs; d=H_[((1-sv%1)*(h-1)).astype(int),((su%1)*(w-1)).astype(int)]; e=np.minimum(np.minimum(uu-lo[a],hi[a]-uu),np.minimum(vv-lo[b],hi[b]-vv)); d=(d-.62)*amp*np.clip(e/.05,0,1)-.012*np.clip(1-e/.03,0,1)
        X=np.zeros((*uu.shape,3)); X[...,a]=uu; X[...,b]=vv; X[...,ax]=(hi if s>0 else lo)[ax]+s*d; ii=np.arange(nu*nv).reshape(nv,nu); q=np.stack([ii[:-1,:-1],ii[:-1,1:],ii[1:,1:],ii[1:,:-1]],-1).reshape(-1,4); flip=(s>0)==(ax==1); q=q[:,::-1] if flip else q; uv=np.stack([su,sv],-1).reshape(-1,2); me=D.meshes.new(n); me.from_pydata(X.reshape(-1,3).tolist(),[],q.tolist()); l=me.uv_layers.new(); idx=np.empty(len(me.loops),int); me.loops.foreach_get('vertex_index',idx); l.data.foreach_set('uv',(uv[idx]/uvs).astype(np.float32).ravel()); link(n,me,mats=[m],smooth=True)
def put(k,loc,rot=0.,s=1.,names=None,tilt=(0,0)):      # one of the scanned models
    f=f'assets/{k}/{k}.blend'
    with D.libraries.load(R+f) as (a,b): b.objects=[n for n in a.objects if not n.startswith(('wdg','Sphere')) and (names is None or n in names)]
    e=D.objects.new(k,None); e.parent=root; e.location=loc; e.rotation_euler=(tilt[0],tilt[1],rot); e.scale=(s,)*3; col.objects.link(e); O=[o for o in b.objects if o]
    for o in O:
        if o.type!='MESH' or ('LOD' in o.name and 'LOD0' not in o.name): D.objects.remove(o); continue
        if o.parent is None: o.parent=e
        col.objects.link(o)
    return [o for o in O if o.name in D.objects] if 0 else e
# ---- walls: logs, clay between them, openings cut out
HW,DP,HT=2.7,6.8,2.2; FX=-.75; r=.115; st=.205; OPEN=dict(front=[(-.52,.52,-.1,2.02),(1.15,2.10,.92,1.72),(-2.10,-1.15,.92,1.72)],back=[(1.05,2.05,.95,1.80),(FX-.75,FX+.75,-.1,1.2)],left=[(2.2,3.2,.95,1.75)],right=[(2.6,3.6,.95,1.75)])
def wall(side):
    n=int(HT/st)+1
    for i in range(n):
        z=.02+i*st+(st/2 if side in('left','right') else 0); half=HW+.32 if side in('front','back') else None; a,b=(-HW-.32,HW+.32) if half else (-.32,DP+.32)
        cuts=[(c[0],c[1]) for c in OPEN[side] if c[2]-r*.6<z<c[3]+r*.6]; segs=[(a,b)]
        for c0,c1 in cuts: segs=[q for s0,s1 in segs for q in((s0,min(s1,c0)),(max(s0,c1),s1)) if q[1]-q[0]>.05]
        for s0,s1 in segs:
            if side=='front': log((s0,0,z),(s1,0,z),r)
            elif side=='back': log((s0,DP,z),(s1,DP,z),r)
            elif side=='left': log((-HW,s0,z),(-HW,s1,z),r)
            else: log((HW,s0,z),(HW,s1,z),r)
    # clay core with the same holes
    O=sorted(OPEN[side]); a,b=(-HW,HW) if side in('front','back') else (0,DP); at={'front':0,'back':DP,'left':-HW,'right':HW}[side]; x=a
    def core(x0,x1,z0,z1):
        if x1-x0<.01 or z1-z0<.01: return
        if side in('front','back'): box('clay',(x0,at-.05,z0),(x1,at+.05,z1),CLAY,bev=0)
        else: box('clay',(at-.05,x0,z0),(at+.05,x1,z1),CLAY,bev=0)
    for c in O: core(x,c[0],-.3,HT+.1); core(c[0],c[1],-.3,c[2]); core(c[0],c[1],c[3],HT+.1); x=c[1]
    core(x,b,-.3,HT+.1)
for s in OPEN: wall(s)
# window and door frames
def frame(side,c,win=True):
    x0,x1,z0,z1=c; f=.07; d=.17
    def b(xa,xb,za,zb,dd=d,g=2):
        if side in('front','back'): y=0 if side=='front' else DP; box('frame',(xa,y-dd,za),(xb,y+dd,zb),BEAM,g)
        else: y=HW if side=='right' else -HW; box('frame',(y-dd,xa,za),(y+dd,xb,zb),BEAM,g)
    b(x0-f,x0,z0-.02,z1+f); b(x1,x1+f,z0-.02,z1+f); b(x0-f*1.5,x1+f*1.5,z1,z1+f*1.4,d+.02,0 if side in('front','back') else 1)
    if win: b(x0-f*1.6,x1+f*1.6,z0-f,z0,d+.05,0 if side in('front','back') else 1); b((x0+x1)/2-.018,(x0+x1)/2+.018,z0,z1,.03); b(x0,x1,(z0+z1)/2-.016,(z0+z1)/2+.016,.025,0 if side in('front','back') else 1)
frame('front',OPEN['front'][0],False); frame('front',OPEN['front'][1]); frame('front',OPEN['front'][2]); frame('back',OPEN['back'][0]); frame('right',OPEN['right'][0]); frame('left',OPEN['left'][0])
# ---- floor, deck, foundation, steps
box('floor',(-HW,0,-.06),(HW,DP,0),FLR,0,0); box('deck',(-HW-.1,-1.25,-.09),(HW+.1,-.02,-.03),DECK,0,.01); box('deckbeam',(-HW-.1,-1.30,-.26),(HW+.1,-1.18,-.07),BEAM,0)
stone('found',(-HW-.06,-.02,-.75),(HW+.06,DP+.08,-.06),STO,'mossy_stone_wall',.05,.04,.5,'xXyY')
for x in(-2.5,-1.,1.,2.5): log((x,-1.15,-.8),(x,-1.15,-.1),.10)
box('step1',(-.75,-1.72,-.40),(.75,-1.26,-.20),SLAB,0,.03,(.01,.012,.02)); box('step2',(-.68,-2.12,-.62),(.80,-1.68,-.36),SLAB,0,.03,(.0,-.015,-.03))
for k_,(x,y,rr) in enumerate(((-.02,-2.62,.36),(-.55,-3.20,.33),(-.98,-3.88,.35),(-1.62,-4.42,.31),(-2.05,-5.12,.36),(-2.72,-5.70,.32),(-3.15,-6.42,.33))):
    X,Y=W2(x,y); z=float(hgt(X,Y))-FZ; q=rng.random(4)*6.28; seg=30; V=[]; 
    for l_,(f_,h_) in enumerate(((1.,-.10),(1.,.018),(.93,.042),(.5,.047))): V+=[(rr*f_*(1+.10*math.sin(2*a+q[0])+.06*math.sin(3*a+q[1])+.03*math.sin(7*a+q[2]))*math.cos(a)*1.15,rr*f_*(1+.10*math.sin(2*a+q[0])+.06*math.sin(3*a+q[1])+.03*math.sin(7*a+q[2]))*math.sin(a)*.86,h_+.006*math.sin(4*a+l_)) for a in np.linspace(0,2*math.pi,seg,endpoint=False)]
    F_=[(l_*seg+j,l_*seg+(j+1)%seg,(l_+1)*seg+(j+1)%seg,(l_+1)*seg+j) for l_ in range(3) for j in range(seg)]+[tuple(range(3*seg,4*seg))]; link('stepstone',pym('stepstone',V,F_,[[(V[i][0]+k_*.7,V[i][1]+V[i][2]) for i in f] for f in F_]),(x,y,z),(rng.normal(0,.03),rng.normal(0,.03),rng.normal(0,.4)),mats=[SLAB],smooth=True)
# ---- gables and roof
A=math.radians(43); TZ=HT+.12; RZ=TZ+(HW+.0)*math.tan(A); EV=.62; F0,B0=-1.45,DP+.55
for y,yy in((0,.0),(DP,.0)): me=pym('gablecore',[(-HW,y,TZ-.1),(HW,y,TZ-.1),(0,y,RZ-.04)],[(0,1,2)],[[(0,0),(1,0),(.5,1)]]); link('gablecore',me,mats=[CLAY])
for y,nm in((0,'gf'),(DP,'gb')):
    n=int(2*HW/.17)
    for i in range(n):
        x0,x1=-HW+i*.17,-HW+(i+1)*.17-.006; h=min(RZ-abs(x0)*math.tan(A),RZ-abs(x1)*math.tan(A))-TZ-.03
        if h>.04: box(nm,(x0,y-.03+rng.normal(0,.004),TZ-.06),(x1,y+.03,TZ+h),PLK if 0 else BEAM,2,.006)
sl=(HW+EV)/math.cos(A); ey=B0-F0
for s in(-1,1):
    M_=Matrix.Translation((0,0,RZ+.02))@Matrix.Rotation(s*(math.pi/2+A) if 0 else 0,4,'Y')
    ux,uz=s*math.cos(A),-math.sin(A)      # down the slope
    nx,nz=s*math.sin(A),math.cos(A)
    # boards seen from inside, across the rafters
    k=int(sl/.19)
    for i in range(k):
        a,b=i*.19,(i+1)*.19-.005; V=[]
        for yy in(F0+.05,B0-.05):
            for q,t in((a,0),(b,0),(b,.03),(a,.03)): V.append((ux*q+nx*t,yy,RZ+uz*q+nz*t))
        off=rng.random(2)*4; Fc=[(0,1,5,4),(3,7,6,2),(0,4,7,3),(1,2,6,5),(0,3,2,1),(4,5,6,7)]; Uc=[[(off[0]+(0,.18,.18,0)[j%4] if 0 else off[0]+(j%4 in(1,2))*.18,off[1]+(j>3)*ey) for j in f] for f in Fc]; link('board',pym('board',V,Fc,Uc),mats=[BEAM])
    for y in np.linspace(.35,DP-.35,6): 
        a=Vector((ux*.02-nx*.07,y,RZ+uz*.02-nz*.07)); b=Vector((ux*(sl-.1)-nx*.07,y,RZ+uz*(sl-.1)-nz*.07)); log(a,b,.062,BEAM,12)
    for y in(F0+.12,): a=Vector((ux*.02-nx*.08,y,RZ+uz*.02-nz*.08)); b=Vector((ux*(sl-.03)-nx*.08,y,RZ+uz*(sl-.03)-nz*.08)); log(a,b,.085,BEAM,14)
    # shingles, a real one at a time
    V=[];F=[];U=[]; rows=int(sl/.155); 
    for i in range(rows+1):
        y=F0-.04+rng.random()*.05
        while y<B0+.02:
            w=rng.uniform(.10,.21); l_=.36+rng.normal(0,.018); q1=sl+.05-i*.155+rng.normal(0,.010); q0=q1-l_; t0,t1=.035,.075+rng.normal(0,.008); th=.016+rng.random()*.010; tw=rng.normal(0,.007); k=len(V)
            for yy,tt in((y,-tw),(min(y+w-.007,B0+.03),tw)):
                for q,t in((q0,t0),(q1,t1+tt),(q1,t1+tt+th),(q0,t0+th)): V.append((ux*q+nx*t,yy,RZ+uz*q+nz*t))
            F+=[(k+a_ for a_ in f) for f in((3,2,6,7),(1,2,6,5),(0,1,2,3),(4,5,6,7))]; F[-4:]=[tuple(f) for f in F[-4:]]; o_=rng.random(2)*6; U+=[[(o_[0],o_[1]),(o_[0],o_[1]+l_),(o_[0]+w,o_[1]+l_),(o_[0]+w,o_[1])]]+[[(o_[0],o_[1]),(o_[0]+.03,o_[1]),(o_[0]+.03,o_[1]+w),(o_[0],o_[1]+w)]]*3; y+=w
    link('shingles',pym('shingles',V,F,U),mats=[SHG])
log((0,F0-.05,RZ-.02),(0,B0+.05,RZ-.02),.085,BEAM); box('ridgeL',(-.17,F0-.03,RZ+.10),(-.005,B0+.03,RZ+.135),SHG,1,.004,(0,-A*.9,0)); box('ridgeR',(.005,F0-.03,RZ+.10),(.17,B0+.03,RZ+.135),SHG,1,.004,(0,A*.9,0))
for y in(1.25,2.95,4.65,6.0): log((-HW-.1,y,HT+.10),(HW+.1,y,HT+.10),.088,BEAM)
for x in(-HW,HW): log((x,F0+.1,HT+.12),(x,DP+.4,HT+.12),.10,BEAM)
for x in(-HW,-.95,.95,HW): log((x,-1.12,-.05),(x,-1.12,HT+.05),.075,BEAM,16)
log((-HW-.35,-1.12,HT+.12),(HW+.35,-1.12,HT+.12),.09,BEAM)
for s,x in((1,-HW),(-1,HW)): log((x+s*.03,-1.12,HT-.42),(x+s*.42,-1.12,HT+.05),.045,BEAM,12)
# ---- the door, on its hinge
dr=D.objects.new('doorhinge',None); dr.parent=root; dr.location=(-.50,.02,0); col.objects.link(dr)
def dbox(*a,**k): o=box(*a,**k); o.parent=dr; o.location=Vector(o.location)-Vector((-.50,.02,0)); return o
for i in range(6): dbox('door',(-.50+i*.1667,-.012+rng.normal(0,.0015),.01),(-.50+(i+1)*.1667-.004,.034,1.99),DOOR,2,.006)
for z in(.28,1.0,1.70): dbox('doorbar',(-.47,.034,z-.07),(.47,.066,z+.07),DOOR,0,.006)
IRON=flat('hutiron',(.02,.019,.018),.45); 
for z in(.30,1.68): dbox('strap',(-.50,-.022,z-.022),(.26,-.010,z+.022),IRON,0,.003)
dbox('handle',(.36,-.055,.93),(.385,-.035,1.13),IRON,2,.006); dbox('h1',(.355,-.05,.93),(.39,-.01,.955),IRON,2,.004); dbox('h2',(.355,-.05,1.105),(.39,-.01,1.13),IRON,2,.004)
# ---- fireplace
fd=.62; yb=DP-.10
stone('jl',(FX-.88,yb-fd,.0),(FX-.46,yb,1.22),STN,'rustic_stone_wall',.045,.016,.42,'xXy'); stone('jr',(FX+.46,yb-fd,.0),(FX+.88,yb,1.22),STN,'rustic_stone_wall',.045,.016,.42,'xXy'); stone('lint',(FX-.88,yb-fd,.80),(FX+.88,yb,1.22),STN,'rustic_stone_wall',.045,.016,.42,'yz')
stone('breast',(FX-.66,yb-.46,1.30),(FX+.66,yb,HT+2.3),STN,'rustic_stone_wall',.045,.020,.42,'xXy'); box('soot',(FX-.50,yb-.06,.0),(FX+.50,yb,.95),SOOT,bev=0); box('sootl',(FX-.475,yb-fd+.06,.0),(FX-.455,yb,.9),SOOT,bev=0); box('sootr',(FX+.455,yb-fd+.06,.0),(FX+.475,yb,.9),SOOT,bev=0); box('soott',(FX-.47,yb-fd+.06,.80),(FX+.47,yb,.83),SOOT,bev=0)
box('mantel',(FX-1.02,yb-fd-.14,1.22),(FX+1.02,yb+.02,1.33),BEAM,0,.014); box('hearth',(FX-1.0,yb-fd-.48,0),(FX+1.0,yb,.055),SLAB,0,.012); stone('chim',(FX-.62,DP+.12,-.8),(FX+.62,DP+.78,RZ+.75),STO,'mossy_stone_wall',.05,.035,.5,'xXyYZ')
fy=yb-.33; char=flat('hutchar',(.022,.017,.014),.9); EMB=flat('hutember',(.1,.02,.01),.9,16.,(1,.20,.03))
for (a,b,rr,m) in(((-.34,-.02,.13),(.33,.05,.14),.062,char),((-.30,.12,.12),(.34,.10,.13),.058,char),((-.22,-.06,.24),(.30,.12,.27),.052,char),((-.33,.10,.22),(.10,-.07,.33),.048,LOG)): log((FX+a[0],fy+a[1],a[2]),(FX+b[0],fy+b[1],b[2]),rr,m,14)
for _ in range(120): a,b=rng.uniform(-.34,.34),rng.uniform(-.13,.15); s=rng.uniform(.012,.03); box('ember',(FX+a,fy+b,.055),(FX+a+s*1.6,fy+b+s,.055+s*rng.uniform(.6,1.7)),EMB if rng.random()<.62 else char,0,0,tuple(rng.normal(0,.4,3)))
np.save('../hut/fire.npy',np.array([*W2(FX,fy),FZ+.10]))
# logs beside the fire and outside under the window
def pile(x0,x1,y,z,L,rows,r0=.058):
    for i in range(rows):
        x=x0+(i%2)*r0
        while x<x1-r0: rr=r0*rng.uniform(.82,1.08); log((x+rr,y+rng.normal(0,.015),z+rr+i*r0*1.72),(x+rr,y+L+rng.normal(0,.015),z+rr+i*r0*1.72),rr,LOG,12,.004); x+=2*rr*1.02
pile(FX-1.62,FX-.98,yb-.42,.0,.36,5); pile(1.0,2.55,-.52,-.03,.38,4,.062)
# ---- candles, lanterns, furniture
LT=[]
def lamp(n,loc,e,c=(1,.50,.18),s=.02): l=D.lights.new(n,'POINT'); l.energy=e; l.color=c; l.shadow_soft_size=s; o=D.objects.new(n,l); o.parent=root; o.location=loc; col.objects.link(o); return o
def candle(x,y,z,h=.11,rr=.022):
    log((x,y,z),(x,y,z+h),rr,WAX,12,0); bpy.ops.mesh.primitive_uv_sphere_add(segments=10,ring_count=8,radius=1); o=bpy.context.object; o.name='candleflame'; [c.objects.unlink(o) for c in list(o.users_collection)]; col.objects.link(o); o.parent=root; o.location=(x,y,z+h+.022); o.scale=(.006,.006,.018); o.data.materials.append(WICK); lamp('candle',(x,y,z+h+.05),1.6,s=.012)
mz=1.33; candle(FX-.86,yb-.52,mz,.16); candle(FX-.76,yb-.45,mz,.10); candle(FX+.88,yb-.50,mz,.13); put('mantel_clock_01',(FX-.02,yb-.60,mz),0,1.0); put('wooden_candlestick',(FX+.62,yb-.58,mz)); candle(FX+.62,yb-.58,mz+.21,.09,.014); put('decorative_book_set_01',(FX-.52,yb-.52,mz),0,.9,['magazine_01_cover10','magazine_01_cover11']) if 0 else None
CX,CY=-.62,4.10      # everything faces this point, and the fire behind it
def face(x,y,tx=CX,ty=CY): return math.atan2(tx-x,-(ty-y))
def seat(k,x,y,s=1.,turn=0.,fire=.35,names=None): return put(k,(x,y,0),face(x,y,CX+(FX-CX)*fire,CY+(DP-1.-CY)*fire)+turn,s,names)
seat('sofa_03',-2.02,4.15,.86,fire=.0); seat('ArmChair_01',-1.98,5.62,.98,fire=.0); seat('modern_arm_chair_01',.66,5.02,1.0,fire=.10); seat('Rockingchair_01',.50,3.62,1.05,fire=.30); put('wooden_stool_02',(-.62,3.22,0),.12,.95); put('wooden_stool_01',(-1.62,2.72,0),.3)
put('throw_pillows_01',(.63,5.00,.45),face(.66,5.02),.60,['throw_pillows_01_pillow02']); put('throw_pillows_01',(-1.94,5.58,.47),face(-1.98,5.62),.62,['throw_pillows_01_pillow01'])
log((CX,CY,.0),(CX,CY,.37),.40,BEAM,40,.0); log((CX,CY,.355),(CX,CY,.375),.395,LOGE,40,.0); put('tea_set_01',(CX+.02,CY+.02,.375),2.2,.80); candle(CX+.24,CY-.16,.375,.07,.03); put('wooden_lantern_01',(CX-.20,CY+.20,.375),.7,.72); lamp('tablelamp',(CX-.20,CY+.20,.54),8,s=.03)
put('wooden_bookshelf_worn',(HW-.46,5.35,0),math.radians(-90),.93); put('book_encyclopedia_set_01',(HW-.50,5.05,1.24),math.radians(-90),1.); put('Ukulele_01',(.32,DP-.26,.03),0.,1.25,tilt=(-.20,0)); put('wicker_basket_01',(1.95,DP-.50,0),.2,1.1); put('potted_plant_02',(1.05,DP-.55,0),0.,.72); put('potted_plant_02',(-2.25,1.35,0),1.4,.80)
put('wooden_lantern_01',(-HW+.42,-.98,HT-.62),-.3,.95); lamp('porch2',(-HW+.42,-.98,HT-.45),42,(1,.55,.22),s=.05); put('wooden_lantern_01',(.66,-1.02,HT-.62),.35,.95); lamp('porch',(.66,-1.02,HT-.45),75,(1,.55,.22),s=.05); box('hook',(.655,-1.025,HT-.17),(.665,-1.015,HT+.05),IRON,bev=0); bpy.ops.mesh.primitive_uv_sphere_add(segments=10,ring_count=8,radius=1)
for k,(o,l) in enumerate((((.66,-1.02,HT-.50),1),((CX-.20,CY+.20,.50),1),((-HW+.42,-.98,HT-.50),1))):
    if k: bpy.ops.mesh.primitive_uv_sphere_add(segments=10,ring_count=8,radius=1)
    q=bpy.context.object; q.name='candleflame'; [c.objects.unlink(q) for c in list(q.users_collection)]; col.objects.link(q); q.parent=root; q.location=o; q.scale=(.012,.012,.034); q.data.materials.append(WICK)
for lx,ly in((1.35,1.95),(-1.75,4.65)): put('wooden_lantern_01',(lx,ly,HT-.72),-.4,.95); lamp('room',(lx,ly,HT-.55),20,(1,.55,.22),s=.05); box('hook2',(lx-.005,ly-.005,HT-.28),(lx+.005,ly+.005,HT+.05),IRON,bev=0)
put('painted_wooden_bench',(-1.75,-.42,-.03),0,1.0); put('wooden_bucket_01',(2.35,-.75,-.03),.4,.9); put('wooden_axe',(HW+.05,-1.55,-.05),.5,1.1,tilt=(.25,.1))
# rug: thick, a little uneven, with a fringe
nx_,ny_=60,44; V=[];F=[];U=[]
for j in range(ny_+1):
    for i in range(nx_+1): x,y=(i/nx_-.5)*2.9,(j/ny_-.5)*2.3; V.append((x+.012*math.sin(y*9),y+.012*math.sin(x*7),.014+.004*math.sin(x*5+1)*math.sin(y*6)+.0015*rng.normal())); 
for j in range(ny_):
    for i in range(nx_): q=j*(nx_+1)+i; f=(q,q+1,q+nx_+2,q+nx_+1); F.append(f); U.append([(V[a][0],V[a][1]) for a in f])
link('rug',pym('rug',V,F,U),(CX,CY+.02,.0),(0,0,.06),mats=[RUG],smooth=True)
for s in(-1,1):
    for y in np.arange(-1.12,1.13,.022): q=.92; a=.06; x=s*1.45; X=lambda x,y:(CX+x*math.cos(a)-y*math.sin(a),CY+.02+x*math.sin(a)+y*math.cos(a)); p=X(x,y); e=X(x+s*rng.uniform(.05,.08),y+rng.normal(0,.012)); log((*p,.012),(*e,.006),.005,FRINGE,5,0)
# the fire's own light, and a soft bounce so the room isn't black
lamp('hutfire',(FX,yb-fd-.30,.40),62,(1,.37,.105),.20); lamp('hutfire2',(FX,fy-.02,.34),2.6,(1,.28,.05),.12)
def area(n,loc,rot,e,c,sx,sy): l=D.lights.new(n,'AREA'); l.energy=e; l.color=c; l.shape='RECTANGLE'; l.size=sx; l.size_y=sy; o=D.objects.new(n,l); o.parent=root; o.location=loc; o.rotation_euler=rot; o.visible_camera=False; o.visible_glossy=False; col.objects.link(o)
area('hutfront',(FX,yb-fd-.10,.46),(math.radians(-90),0,0),150,(1,.40,.13),.85,.6); area('hutfill',(0,3.2,2.05),(0,0,0),58,(1,.60,.35),3.6,5.0); area('hutsky',(1.55,DP-.22,1.4),(math.radians(-90),0,0),16,(.70,.88,1.),.9,.8)
# ---- plants close round the hut, moss on the roof
kind={}
for o in sc.objects:
    if o.type=='MESH' and o.data.materials and o.data.materials[0] and o.name.startswith('s.') or o.name=='s': kind.setdefault(o.data.materials[0].name.split('.')[0],{}).setdefault(o.data.name,o)
print({k:len(v) for k,v in kind.items()})
def md(o): a=np.empty(len(o.data.vertices)*3,np.float32); o.data.vertices.foreach_get('co',a); return a.reshape(-1,3)
meshes={o.data.name:o for v in kind.values() for o in v.values()}; big=lambda n:np.ptp(md(meshes[n])[:,0])*meshes[n].scale[0]; ferns=[n for n in kind['fern_02'] if big(n)>.5]; other=list(kind['nettle_plant'])+list(kind['shrub_sorrel_01']); grs=list(kind['grass_medium_01']); moss=[]; n=0
with D.libraries.load(R+'assets/moss_01/moss_01.blend') as (a,b): b.objects=a.objects
MO=[o for o in b.objects if o and o.type=='MESH' and ('LOD' not in o.name or 'LOD0' in o.name)]; print('moss',[(o.name,[round(v,2) for v in o.dimensions],len(o.data.vertices)) for o in MO][:8])
def edge(t):      # round the walls, not in front of the door
    p=[(-HW-.45,-1.3),(-HW-.45,DP+.4),(HW+.45,-1.3),(HW+.45,DP+.4)]
    return
def plant(x,y,m0,s,sink=.02): X,Y=W2(x,y); o=D.objects.new('hutplant',m0.data); s=np.mean(m0.scale)*s; o.scale=(s,)*3; o.rotation_euler=(rng.normal(0,.08),rng.normal(0,.08),rng.uniform(0,6.28)); o.location=(X,Y,float(hgt(X,Y))-sink); col.objects.link(o)
for _ in range(330):
    side=rng.integers(0,4)
    if side==0: x,y=-HW-.22-rng.random()**2*1.3,rng.uniform(-1.9,DP)
    elif side==1: x,y=HW+.22+rng.random()**2*1.3,rng.uniform(-1.9,DP)
    else: x=rng.uniform(.95,3.6)*(1 if side==2 else -1); y=-1.42-rng.random()**2*1.3
    k=rng.random(); pool=ferns if k<.26 else other if k<.62 else grs; plant(x,y,meshes[pool[rng.integers(len(pool))]],rng.uniform(.5,.95) if k<.26 else rng.uniform(.9,1.7)); n+=1
for k_,(x,y) in enumerate(((-.02,-2.62),(-.55,-3.20),(-.98,-3.88),(-1.62,-4.42),(-2.05,-5.12),(-2.72,-5.70),(-3.15,-6.42))):
    for _ in range(9): a=rng.uniform(0,6.28); plant(x+.44*math.cos(a),y+.36*math.sin(a),meshes[grs[rng.integers(len(grs))]],rng.uniform(.5,.9))
sz=[max(np.ptp(md(o),0)[:2]) for o in MO]
for _ in range(330):
    if not MO: break
    s_=rng.choice([-1,1]); q=sl*rng.random()**.6; y=rng.uniform(F0+.05,B0-.05); i=rng.integers(len(MO)); s=rng.uniform(.14,.42)/sz[i]; o=D.objects.new('roofmoss',MO[i].data); o.parent=root; o.scale=(s,s,s*.75); o.rotation_mode='QUATERNION'; o.rotation_quaternion=Matrix.Rotation(s_*A,4,'Y').to_quaternion()@Euler((0,0,rng.uniform(0,6.28))).to_quaternion(); o.location=(s_*math.cos(A)*q+s_*math.sin(A)*.072,y,RZ-math.sin(A)*q+math.cos(A)*.072); col.objects.link(o)
for _ in range(60):
    s_=rng.choice([-1,1]); q=sl*rng.random()**.5; y=rng.uniform(F0+.1,B0-.1); m0=meshes[grs[rng.integers(len(grs))]]; o=D.objects.new('roofgrass',m0.data); o.parent=root; o.scale=(np.mean(m0.scale)*rng.uniform(.35,.7),)*3; o.rotation_euler=(rng.normal(0,.15),s_*A*.5,rng.uniform(0,6.28)); o.location=(s_*math.cos(A)*q+s_*math.sin(A)*.075,y,RZ-math.sin(A)*q+math.cos(A)*.075); col.objects.link(o)
print('plants',n); bpy.ops.wm.save_as_mainfile(filepath='forest3.blend'); print('SAVED')
