# Builds the forest: scanned plants + real-leaf foliage + displaced trunks. Saves forest.blend
import bpy, numpy as np, math, random, os
from mathutils import Vector, Matrix, Euler
from PIL import Image
R=os.path.abspath('.'); rng=np.random.default_rng(7); random.seed(7)
bpy.ops.wm.read_factory_settings(use_empty=True)
sc=bpy.context.scene; col=sc.collection
def img(p,data=False):
    i=bpy.data.images.load(R+'/'+p,check_existing=True)
    if data: i.colorspace_settings.name='Non-Color'
    return i
class M:   # tiny node helper
    def __init__(s,name):
        s.m=bpy.data.materials.new(name); s.m.use_nodes=True; s.t=s.m.node_tree; s.t.nodes.clear()
    def n(s,k,**p):
        q=s.t.nodes.new('ShaderNode'+k)
        for a,v in p.items():
            if a.startswith('i_'):
                key=a[2:]; key=int(key) if key.isdigit() else key.replace('_',' ')
                if isinstance(v,tuple) and hasattr(v[0],'outputs'): s.t.links.new(v[0].outputs[v[1]],q.inputs[key])
                else: q.inputs[key].default_value=v
            else: setattr(q,a,v)
        return q
def tex(m,p,uv,data=False): return m.n('TexImage',image=img(p,data),i_Vector=uv)
def mix(m,f,a,b,mode='MIX'):
    q=m.n('Mix',data_type='RGBA',blend_type=mode); L=m.t.links
    for idx,v in((0,f),(6,a),(7,b)):
        if isinstance(v,tuple) and hasattr(v[0],'outputs'): L.new(v[0].outputs[v[1]],q.inputs[idx])
        else: q.inputs[idx].default_value=v
    return (q,2)
def ramp(m,f,a,b): return (m.n('MapRange',i_Value=f,i_1=a,i_2=b),0)
T='assets/tex/'
# ---------- leaf material (backlit = glows, veins show) ----------
def leafmat(name,setn,glow,gain,hsv=(.5,1,1),trans=.55):
    m=M(name); uv=(m.n('TexCoord'),'UV'); p=f'assets/leaf/{setn}/{setn}_2K-PNG_'
    c=tex(m,p+'Color.png',uv); oi=m.n('ObjectInfo')
    rnd=m.n('MapRange',i_Value=(oi,'Random'),i_3=.75,i_4=1.2)
    h=m.n('HueSaturation',i_Hue=hsv[0],i_Saturation=hsv[1],i_Value=(rnd,0),i_Color=(c,0))
    nm=m.n('NormalMap',i_Color=(tex(m,p+'NormalGL.png',uv,True),0),i_Strength=1.0)
    d=mix(m,1.0,(h,0),(gain*.55,gain*.6,gain*.5,1),'MULTIPLY')
    t=mix(m,1.0,(h,0),(glow[0],glow[1],glow[2],1),'MULTIPLY')
    b=m.n('BsdfPrincipled',i_Base_Color=d,i_Roughness=.5,i_Normal=(nm,0)); b.inputs['Specular IOR Level'].default_value=.35
    tr=m.n('BsdfTranslucent',i_Color=t,i_Normal=(nm,0))
    s=m.n('MixShader',i_0=trans,i_1=(b,0),i_2=(tr,0)); m.n('OutputMaterial',i_Surface=(s,0)); return m.m
beech=leafmat('beech','LeafSet014',(1.0,1.1,.35),1.0)
litter=leafmat('litter','LeafSet008',(.6,.4,.2),.55,trans=.2)
litter2=leafmat('litter2','LeafSet015',(.6,.3,.2),.45,trans=.2)
# leaf outlines measured from the scan's opacity map, so foliage is real geometry (no transparent cards)
def outlines(setn,rows=9):
    a=np.asarray(Image.open(f'assets/leaf/{setn}/{setn}_2K-PNG_Opacity.png').convert('L').resize((512,512)))>100
    from scipy import ndimage as nd
    lab,n=nd.label(a); out=[]
    for k,sl in enumerate(nd.find_objects(lab)):
        if (lab[sl]==k+1).sum()<2500: continue
        ys,xs=sl; msk=lab[sl]==k+1; H,W=msk.shape
        if W>H: continue
        r=[]
        for q in np.linspace(.02,.97,rows):
            xx=np.where(msk[int(q*(H-1))])[0]; r.append((xx.min()+xs.start,xx.max()+1+xs.start,int(q*(H-1))+ys.start))
        out.append((np.array(r,float),H))
    return out
OUT={s:outlines(s) for s in('LeafSet014','LeafSet008','LeafSet015')}
# the 008/015 scans lie sideways or are odd: fall back to 014 shape when nothing matched
print({k:len(v) for k,v in OUT.items()})
def leaf_geo(setn,size,fold=.18,curl=.25,k=None):
    o=OUT[setn]; r,H=o[k if k is not None else rng.integers(len(o))]; L=size; V=[];U=[];F=[]
    cx=(r[:,0]+r[:,1]).mean()/2
    for i,(a,b,y) in enumerate(r):
        t=1-(y-r[0,2])/(r[-1,2]-r[0,2])          # 0 at stem, 1 at tip
        mid=(a+b)/2
        for x in(a,mid,b):
            dx=(x-cx)/H*L; V.append((dx,t*L,abs(x-mid)/H*L*fold*2-curl*L*(t**2)*.5)); U.append((x/512,1-y/512))
    for i in range(len(r)-1):
        for j in(0,1): q=i*3+j; F.append((q,q+3,q+4,q+1))
    return np.array(V),np.array(U),F
def mesh(name,V,F,U=None,mats=(),mi=None,smooth=True):
    me=bpy.data.meshes.new(name); me.from_pydata([tuple(v) for v in V],[],F)
    if U is not None:
        l=me.uv_layers.new(); idx=np.empty(len(me.loops),int); me.loops.foreach_get('vertex_index',idx)
        l.data.foreach_set('uv',np.asarray(U,np.float32)[idx].ravel())
    for m in mats: me.materials.append(m)
    if mi is not None: me.polygons.foreach_set('material_index',mi)
    if smooth: me.polygons.foreach_set('use_smooth',[True]*len(me.polygons))
    me.update(); return me
def obj(name,me,loc=(0,0,0),rot=(0,0,0),s=1,c=None):
    o=bpy.data.objects.new(name,me); o.location=loc; o.rotation_euler=rot; o.scale=(s,)*3 if np.isscalar(s) else s; (c or col).objects.link(o); return o
# ---------- bark ----------
def barkmat(name,t,tint,mossy):
    m=M(name); tc=m.n('TexCoord'); uv=(tc,'UV'); g=m.n('NewGeometry')
    c=tex(m,T+t+'_diff.jpg',uv); oi=m.n('ObjectInfo'); br=m.n('MapRange',i_Value=(oi,'Random'),i_3=.6,i_4=1.1)
    base=mix(m,1.0,(c,0),tint,'MULTIPLY'); h=m.n('HueSaturation',i_Value=(br,0),i_Color=base)
    mp=m.n('Mapping',i_Vector=uv,i_Scale=(1.7,1.7,1)); mt=tex(m,T+'forest_leaves_02_diff.jpg',(mp,0))
    mg=mix(m,1.0,(mt,0),(.55,.85,.28,1),'MULTIPLY')
    sep=m.n('SeparateXYZ',i_Vector=(g,'Position')); no=m.n('TexNoise',i_Scale=2.2,i_Detail=6,i_Vector=(g,'Position'))
    ht=m.n('MapRange',i_Value=(sep,2),i_1=0,i_2=3.2,i_3=.34+mossy,i_4=-.12+mossy*.6)
    ad=m.n('Math',operation='ADD',i_0=(no,0),i_1=(ht,0)); f=ramp(m,(ad,0),.62,.74)
    colr=mix(m,f,(h,0),mg)
    ro=tex(m,T+t+'_rough.'+('jpg' if os.path.exists(T+t+'_rough.jpg') else 'png'),uv,True)
    nm=m.n('NormalMap',i_Color=(tex(m,T+t+'_nor.'+('jpg' if os.path.exists(T+t+'_nor.jpg') else 'png'),uv,True),0),i_Strength=1.2)
    b=m.n('BsdfPrincipled',i_Base_Color=colr,i_Roughness=(ro,0),i_Normal=(nm,0)); m.n('OutputMaterial',i_Surface=(b,0)); return m.m
barks=[barkmat('barkA','tree_bark_03',(.5,.47,.42,1),.10),barkmat('barkB','jolcham_oak_bark_01',(.8,.75,.7,1),.04),barkmat('barkC','bark_brown_02',(.5,.46,.42,1),.08)]
DISP=[]
for t in('tree_bark_03','jolcham_oak_bark_01','bark_brown_02'):
    p=T+t+'_disp.'; p+='jpg' if os.path.exists(p+'jpg') else 'png'
    a=np.asarray(Image.open(p)).astype(np.float32); a=a if a.ndim==2 else a[...,0]
    a=(a-a.min())/(np.ptp(a)+1e-6); DISP.append(np.asarray(Image.fromarray(a).resize((1024,1024))))
def trunk(name,r0,H,k,nu,nv,seed):
    g=np.random.default_rng(seed); u=np.linspace(0,1,nu,endpoint=False); v=np.linspace(0,1,nv)**1.5
    U,Vv=np.meshgrid(np.r_[u,1.0],v); z=Vv*H-.25; th=U*2*np.pi
    lob=sum(g.uniform(.3,1)*np.cos(n*th+g.uniform(0,6)) for n in(3,4,5,7))/2.2
    fl=np.exp(-np.clip(z,0,None)/.38)
    r=r0*(1-.55*Vv)*(1+fl*(.75+.55*lob))+r0*.05*np.sin(2*th+z*.6+g.uniform(0,6))
    rep=max(1,round(2*np.pi*r0/1.1)); uu=U*rep; vv=z/1.1
    d=DISP[k]; ii=((1-vv%1)*1023).astype(int); jj=((uu%1)*1023).astype(int)
    r=r+(d[ii,jj]-.5)*.05*min(1,r0/.3)
    b1,b2,p1,p2=g.uniform(-.25,.25),g.uniform(-.25,.25),g.uniform(0,6),g.uniform(0,6)
    X=r*np.cos(th)+b1*(np.sin(z*.35+p1)-np.sin(p1))+z*g.uniform(-.03,.03); Y=r*np.sin(th)+b2*(np.sin(z*.3+p2)-np.sin(p2))
    V=np.stack([X,Y,z],-1).reshape(-1,3); UV=np.stack([uu,vv],-1).reshape(-1,2); w=nu+1
    i=(np.arange(nv-1)[:,None]*w+np.arange(nu)[None]).ravel(); F=np.stack([i,i+1,i+w+1,i+w],1).tolist()
    return mesh(name,V,F,UV,[barks[k]])
print('trunks')
near=[trunk(f'tn{i}',1.0*[.34,.42,.28][i],15,i%3,220,900,i) for i in range(3)]
far=[trunk(f'tf{i}',[.2,.26,.32,.16,.22][i],16,i%3,72,260,50+i) for i in range(5)]
# ---------- foliage: branches carrying real leaves ----------
twig=M('twig'); b=twig.n('BsdfPrincipled',i_Base_Color=(.035,.026,.018,1),i_Roughness=.8); twig.n('OutputMaterial',i_Surface=(b,0)); twig=twig.m
def tube(P,r0,r1,V,F,UV,mi,n=5):
    b0=len(V); P=np.asarray(P)
    for i,p in enumerate(P):
        t=P[min(i+1,len(P)-1)]-P[max(i-1,0)]; t=t/np.linalg.norm(t); a=np.cross(t,(0,0,1.0)); a/=np.linalg.norm(a)+1e-9; c=np.cross(t,a); r=r0+(r1-r0)*i/(len(P)-1)
        for q in range(n): w=2*np.pi*q/n; V.append(p+r*(a*np.cos(w)+c*np.sin(w))); UV.append((0,0))
    for i in range(len(P)-1):
        for q in range(n): F.append((b0+i*n+q,b0+i*n+(q+1)%n,b0+(i+1)*n+(q+1)%n,b0+(i+1)*n+q)); mi.append(1)
def branch(name,L,droop,seed,dens=1.0,ls=.085):
    g=np.random.default_rng(seed); V=[];F=[];UV=[];mi=[]
    s=np.linspace(0,1,14); wob=g.normal(0,.03,(14,3)).cumsum(0)*L*.35
    main=np.stack([s*L,0*s,.18*L*s-droop*L*s**2],1)+wob*s[:,None]; tube(main,.012*L,.002*L,V,F,UV,mi)
    subs=[]
    for i in range(2,14):
        for sd in((1,-1) if g.random()<.8 else (g.choice([1,-1]),)):
            l=L*(.42-.28*abs(s[i]-.35))*g.uniform(.6,1.1); a=math.radians(g.uniform(35,62))*sd; q=np.linspace(0,1,9)
            subs.append(np.stack([main[i][0]+q*l*math.cos(a),main[i][1]+q*l*math.sin(a),main[i][2]+q*l*.05-q**2*l*g.uniform(.1,.35)],1))
    subs.append(main[6:])
    for P in subs:
        tube(P,.0035*L,.001*L,V,F,UV,mi,3); ln=np.linalg.norm(P[-1]-P[0]); n=max(3,int(ln/.038*dens))
        for j in range(n):
            t=(j+.6)/n; f=t*(len(P)-1); i0=min(int(f),len(P)-2); p=P[i0]+(P[i0+1]-P[i0])*(f-i0); d=P[i0+1]-P[i0]; az=math.atan2(d[1],d[0])+(1 if j%2 else -1)*g.uniform(.5,1.05)
            if j>=n-1: az=math.atan2(d[1],d[0])
            v,u,f_=leaf_geo('LeafSet014',ls*g.uniform(.65,1.15),curl=g.uniform(0,.5))
            m=np.array(Euler((g.normal(-.15,.3),g.normal(0,.35),az-math.pi/2)).to_matrix()); b0=len(V)
            V.extend(v@m.T+p); UV.extend(u); F.extend([tuple(x+b0 for x in ff) for ff in f_]); mi.extend([0]*len(f_))
    return mesh(name,V,F,UV,[beech,twig],mi)
print('branches')
br=[branch(f'br{i}',2.6,[.35,.5,.25,.6][i],100+i) for i in range(4)]
sp=[branch(f'sp{i}',1.3,.25,200+i,ls=.075) for i in range(3)]
# ---------- terrain ----------
def path_x(y): return .9*np.sin(y*.16+.4)+.05*y-.1
def hgt(x,y):
    x=np.asarray(x,float); y=np.asarray(y,float); d=np.abs(x-path_x(y))
    h=.22*np.sin(x*.31+1)*np.cos(y*.27)+.10*np.sin(x*.9+y*.6)+.05*np.sin(x*2.1-y*1.7)
    bank=np.clip((d-.7)/3.2,0,1); bank=bank*bank*(3-2*bank)
    return h*(.25+.75*bank)+.42*bank+.05*np.clip(np.abs(x)-7,0,30)
xs=np.linspace(-26,26,420); ys=np.linspace(-13,50,500); X,Y=np.meshgrid(xs,ys); Z=hgt(X,Y)+rng.normal(0,.006,X.shape)
w=len(xs); i=(np.arange(len(ys)-1)[:,None]*w+np.arange(w-1)[None]).ravel()
gm=M('ground'); uv=(gm.n('TexCoord'),'UV'); ge=gm.n('NewGeometry')
a=tex(gm,T+'leaves_forest_ground_diff.jpg',uv); b_=tex(gm,T+'forest_leaves_02_diff.jpg',uv); no=gm.n('TexNoise',i_Scale=.7,i_Detail=8,i_Vector=(ge,'Position'))
f=ramp(gm,(no,0),.47,.6); c=mix(gm,f,mix(gm,1.0,(a,0),(.42,.36,.3,1),'MULTIPLY'),mix(gm,1.0,(b_,0),(.34,.5,.2,1),'MULTIPLY'))
nx='jpg' if os.path.exists(T+'leaves_forest_ground_nor.jpg') else 'png'
nm=gm.n('NormalMap',i_Color=(tex(gm,T+'leaves_forest_ground_nor.'+nx,uv,True),0),i_Strength=1.5)
b=gm.n('BsdfPrincipled',i_Base_Color=c,i_Roughness=.72,i_Normal=(nm,0)); gm.n('OutputMaterial',i_Surface=(b,0))
obj('ground',mesh('ground',np.stack([X,Y,Z],-1).reshape(-1,3),np.stack([i,i+1,i+w+1,i+w],1).tolist(),np.stack([X/1.6,Y/1.6],-1).reshape(-1,2),[gm.m]))
# ---------- trees ----------
print('trees'); SUN=Vector((.30,1.0,.72)).normalized()
trees=[(-2.05,-3.9,near[1],1.0),(2.75,-1.2,near[0],1.0),(-4.6,1.6,near[2],1.1),(4.9,3.4,near[1],.95),(-2.9,6.2,near[0],.9),(-7.4,-1.5,near[0],1.1),(-8.6,4.5,near[1],1.0)]
pts=[(t[0],t[1]) for t in trees]; n=0
while n<135:
    x,y=rng.uniform(-30,24),rng.uniform(1,46)
    if abs(x-path_x(y))<1.3+y*.035 or abs(x+(3 if x<0 else 0))>(9 if x<0 else 6)+y*.75 or min((x-a)**2+(y-b)**2 for a,b in pts)<(1.6)**2: continue
    pts.append((x,y)); trees.append((x,y,far[rng.integers(5)],rng.uniform(.8,1.35))); n+=1
def br_at(x,y,z,az,s,m): obj('br',m,(x,y,z),(rng.normal(0,.15),rng.normal(.05,.15),az),s)
for q,(x,y,me,s) in enumerate(trees):
    z0=float(hgt(x,y)); obj('trunk',me,(x,y,z0),(rng.normal(0,.02),rng.normal(0,.02),rng.uniform(0,6.28)),(s,s,1))
    lo=3.0 if y>3 else 3.6
    for _ in range(9 if y<20 else 6):
        z=z0+rng.uniform(lo,10.5); az=rng.uniform(0,6.28); br_at(x+.12*math.cos(az),y+.12*math.sin(az),z,az,rng.uniform(.8,1.45),br[rng.integers(4)])
# young beeches: layered sprays that catch the light
sap=[(-3.4,-.6,2.6),(1.75,3.2,2.3),(3.9,.9,3.0),(-1.7,3.6,1.7),(-6.1,2.8,3.4),(-7.6,-2.6,2.2),(-9.5,1.0,3.2),(-5.2,-4.6,1.3),(-11,4,3.2),(-2.9,-4.6,.9),(5.6,-.8,2.6),(2.9,8.5,3.2),(-3.6,10,3.4),(-5.7,-3.2,2.4),(.9,13,2.6)]
for _ in range(16):
    y=rng.uniform(8,28); x=path_x(y)+rng.choice([-1,1])*rng.uniform(1.8,9); sap.append((x,y,rng.uniform(1.8,4)))
for x,y,h in sap:
    z0=float(hgt(x,y)); V=[];F=[];UV=[];mi=[]; q=np.linspace(0,1,10); P=np.stack([x+.12*np.sin(q*3+x)*h*.3,y+.1*np.cos(q*2.5)*h*.3,z0-.05+q*h],1); tube(P,.016+.004*h,.004,V,F,UV,mi,6); obj('sapstem',mesh('sapstem',V,F,UV,[beech,twig],mi))
    k=int(h*6)
    for j in range(k):
        t=.28+.72*j/k; p=P[min(9,int(t*9))]; br_at(p[0],p[1],p[2],j*2.4+rng.normal(0,.3),rng.uniform(.7,1.1)*(1.25-.75*t),sp[rng.integers(3)])
# ---------- scanned plants ----------
print('scans')
def load(k,names):
    f=f'{R}/assets/{k}/{k}.blend'
    with bpy.data.libraries.load(f) as (a,b): b.objects=[n for n in a.objects if n in names]
    return [o.data for o in b.objects]
def tune(me,dark=1.0,trans=0):   # tint scanned plants down and let light through their leaves
    for m in me.materials:
        if not m or m.get('tuned'): continue
        m['tuned']=1; t=m.node_tree
        for b in [n for n in t.nodes if n.type=='BSDF_PRINCIPLED']:
            s=b.inputs['Base Color']
            if s.is_linked:
                src=s.links[0].from_socket; h=t.nodes.new('ShaderNodeHueSaturation'); h.inputs['Value'].default_value=dark; t.links.new(src,h.inputs['Color']); t.links.new(h.outputs[0],s)
                if trans:
                    tr=t.nodes.new('ShaderNodeBsdfTranslucent'); g=t.nodes.new('ShaderNodeMix'); g.data_type='RGBA'; g.blend_type='MULTIPLY'; g.inputs[0].default_value=1; t.links.new(src,g.inputs[6]); g.inputs[7].default_value=(1.5,1.7,.6,1); t.links.new(g.outputs[2],tr.inputs[0])
                    mx=t.nodes.new('ShaderNodeMixShader'); mx.inputs[0].default_value=trans
                    outs=[l.to_socket for l in b.outputs[0].links]; al=b.inputs['Alpha']; tb=t.nodes.new('ShaderNodeBsdfTransparent'); ma=t.nodes.new('ShaderNodeMixShader')
                    t.links.new(b.outputs[0],mx.inputs[1]); t.links.new(tr.outputs[0],ma.inputs[2]); t.links.new(tb.outputs[0],ma.inputs[1])
                    if al.is_linked: t.links.new(al.links[0].from_socket,ma.inputs[0])
                    else: ma.inputs[0].default_value=1
                    t.links.new(ma.outputs[0],mx.inputs[2])
                    for o in outs: t.links.new(mx.outputs[0],o)
fern=load('fern_02',['fern_02_a','fern_02_b','fern_02_c','fern_02_d']); [tune(m,.9,.42) for m in fern]
grass=load('grass_medium_01',[f'grass_medium_01_{a}_LOD1' for a in('large_a','large_b','large_c','mid_a','mid_b','tall_a','tall_b')]); [tune(m,.8,.4) for m in grass]
sorrel=load('shrub_sorrel_01',['shrub_sorrel_01_e','shrub_sorrel_01_f','shrub_sorrel_01_a','shrub_sorrel_01_b']); [tune(m,.9,.4) for m in sorrel]
nett=load('nettle_plant',['nettle_plant_tall_a_LOD1','nettle_plant_tall_b_LOD1']); [tune(m,.8,.4) for m in nett]
rock=load('rock_moss_set_01',[f'rock_moss_set_01_rock0{i}' for i in range(1,7)]); [tune(m,.45) for m in rock]
log=load('dead_tree_trunk_02',['dead_tree_trunk_02_LOD0']); [tune(m,.45) for m in log]
stump=load('tree_stump_01',['tree_stump_01']); [tune(m,.5) for m in stump]
root=load('pine_roots',['pine_roots_a','pine_roots_b']); [tune(m,.5) for m in root]
dry=load('dry_branches_medium_01',[f'dry_branches_medium_01_{c}' for c in 'abc']); [tune(m,.5) for m in dry]
fir=load('fir_tree_01',['fir_tree_01_a_LOD1','fir_tree_01_b_LOD1','fir_tree_01_c_LOD1']); [tune(m,.7,.25) for m in fir]
firs=load('fir_sapling_medium',['fir_sapling_medium_b_LOD0','fir_sapling_medium_c_LOD0']); [tune(m,.75,.3) for m in firs]
print(len(fern),len(grass),len(sorrel),len(nett),len(rock),len(log),len(stump),len(root),len(dry),len(fir),len(firs))
def nrm(x,y):
    e=.08; return Vector((-(hgt(x+e,y)-hgt(x-e,y))/(2*e),-(hgt(x,y+e)-hgt(x,y-e))/(2*e),1)).normalized()
def drop(me,x,y,s,sink=0,tilt=.1,al=.7):
    q=Vector((0,0,1)).lerp(nrm(x,y),al).to_track_quat('Z','Y')@Euler((rng.normal(0,tilt),rng.normal(0,tilt),rng.uniform(0,6.28))).to_quaternion()
    o=obj('s',me,(x,y,float(hgt(x,y))-sink),(0,0,0),s); o.rotation_mode='QUATERNION'; o.rotation_quaternion=q; return o
def clear(x,y,r=0): return all((x-a)**2+(y-b)**2>(.45+r)**2 for a,b in pts[:7])
cl=[(rng.uniform(-11,11),rng.uniform(-5,24)) for _ in range(70)]
def dens(x,y): return max(math.exp(-((x-a)**2+(y-b)**2)/2.6) for a,b in cl)
n=0
while n<2300:
    y=rng.uniform(-6.5,26)*1.0; x=rng.uniform(-6-abs(y)*.55,6+abs(y)*.55); d=abs(x-path_x(y))
    if d<.75 or rng.random()>.22+dens(x,y)*np.clip((d-.6)/1.2,0,1) or not clear(x,y): continue
    drop(fern[rng.choice(4,p=[.2,.35,.35,.1])],x,y,rng.uniform(.75,1.5),.02); n+=1
n=0
while n<5200:
    y=rng.uniform(-6.5,18); x=rng.uniform(-6-abs(y)*.5,6+abs(y)*.5); d=abs(x-path_x(y))
    if d<.45 or rng.random()>np.clip((d-.3)/1.5,.03,1): continue
    drop(grass[rng.integers(len(grass))],x,y,rng.uniform(.6,1.25)); n+=1
for me,k,r,s in((sorrel,2600,9,(1.4,2.6)),(nett,320,14,(1.2,2.2))):
    for _ in range(k):
        y=rng.uniform(-6.5,r); x=rng.uniform(-7,7)
        if abs(x-path_x(y))>.5 and clear(x,y): drop(me[rng.integers(len(me))],x,y,rng.uniform(*s))
# fallen leaves, thicker along the path
lit=[]
for k in range(7):
    v,u,f_=leaf_geo('LeafSet014',.085,fold=rng.uniform(-.2,.5),curl=rng.uniform(-.6,.9)); lit.append(mesh('lit',v,f_,u,[[litter_:=None,0][0] or bpy.data.materials['beech']]))
dead=bpy.data.materials['beech'].copy(); dead.name='deadleaf'
for q in dead.node_tree.nodes:
    if q.type=='HUE_SAT': q.inputs['Hue'].default_value=.36; q.inputs['Saturation'].default_value=.85
    if q.type=='MIX_SHADER': q.inputs[0].default_value=.2
    if q.type=='MIX' and q.blend_type=='MULTIPLY' and abs(q.inputs[7].default_value[1]-.6)<.01: q.inputs[7].default_value=(.42,.26,.13,1)
for m in lit: m.materials[0]=dead
for _ in range(9000):
    y=rng.uniform(-6.8,13); x=path_x(y)+rng.normal(0,2.2); drop(lit[rng.integers(7)],x,y,rng.uniform(.6,1.15),-.012,.35)
for x,y,k,s in((3.6,-2.9,0,.5),(-3.3,-2.2,1,.42),(1.9,1.2,2,.38),(-2.4,1.8,3,.5),(6.2,2.4,4,.8),(-6.4,.5,5,.7),(2.6,7,0,.6),(-3.8,8.4,4,.7),(1.75,-3.3,5,.2),(-1.35,-1.9,2,.16)): drop(rock[k],x,y,s,.12*s)
o=drop(log[0],-3.6,3.6,1.0,-.12,.02); o=drop(stump[0],2.3,4.9,1.0,.08,.02)
for x,y,k in((-1.5,-3.2,0),(2.2,-.7,1),(-4.0,1.1,0)): drop(root[k],x,y,1,-.0,.03,1)
for _ in range(45): y=rng.uniform(-5.5,12); drop(dry[rng.integers(len(dry))],path_x(y)+rng.normal(0,3),y,rng.uniform(.35,.9),-.03,.1)
for _ in range(34):
    y=rng.uniform(22,46); x=rng.uniform(-24,24)
    if abs(x-path_x(y))>2.5: obj('fir',fir[rng.integers(3)],(x,y,float(hgt(x,y))),(0,0,rng.uniform(0,6.28)),rng.uniform(.8,1.3))
for x,y,s in((-9,11,.7),(8.5,10,.8),(6.5,15,.6),(-6.5,17,.7),(10,20,.9),(-12,20,.9)): obj('firs',firs[rng.integers(2)],(x,y,float(hgt(x,y))),(0,0,rng.uniform(0,6.28)),s)
# ---------- canopy gaps: one mask drives both the sun patches and the god rays ----------
from scipy import ndimage as nd
N=1024; g=np.random.default_rng(11)
def nz(s): a=nd.gaussian_filter(g.normal(size=(N,N)),s,mode='wrap'); return a/a.std()
k=nz(24)*.9+nz(9)*.8+nz(4)*.45; mask=np.clip((k-1.0)/.16,0,1)
np.save('gobo.npy',mask.astype(np.float32)); Image.fromarray((mask*255).astype(np.uint8)).save('gobo.png')
S=44.0; ZC=13.0; gb=M('gobo'); t=tex(gb,'gobo.png',(gb.n('TexCoord'),'UV'),True); t.extension='REPEAT'
s=gb.n('MixShader',i_0=(t,0),i_1=(gb.n('BsdfDiffuse',i_Color=(0,0,0,1)),0),i_2=(gb.n('BsdfTransparent'),0)); gb.n('OutputMaterial',i_Surface=(s,0))
E=66; me=mesh('gobo',[(-E,-E,0),(E,-E,0),(E,E,0),(-E,E,0)],[(0,1,2,3)],[(-E/S,-E/S),(E/S,-E/S),(E/S,E/S),(-E/S,E/S)],[gb.m],smooth=False)
o=obj('gobo',me,(0,0,ZC))
for a in('camera','diffuse','glossy','transmission','volume_scatter'): setattr(o,'visible_'+a,False)
# ---------- light ----------
l=bpy.data.lights.new('sun','SUN'); l.energy=26; l.angle=math.radians(.6); l.color=(1,.80,.52); o=obj('sun',l); o.rotation_mode='QUATERNION'; o.rotation_quaternion=SUN.to_track_quat('Z','Y')
W=bpy.data.worlds.new('w'); sc.world=W; W.use_nodes=True; bg=W.node_tree.nodes['Background'] if 'Background' in W.node_tree.nodes else W.node_tree.nodes.new('ShaderNodeBackground')
bg.inputs[0].default_value=(.46,.60,.62,1); bg.inputs[1].default_value=.95
ca=bpy.data.cameras.new('cam'); ca.lens=26; ca.sensor_width=36; ca.clip_end=300; c=obj('cam',ca); sc.camera=c
bpy.ops.wm.save_as_mainfile(filepath=R+'/forest.blend'); print('objects',len(bpy.data.objects))
