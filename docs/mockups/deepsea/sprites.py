# little moving creatures as see-through pictures: fish (8 tail beats) and jellyfish (24 pulses)
import bpy,numpy as np,math,os
from mathutils import Matrix,Euler
bpy.ops.wm.read_factory_settings(use_empty=True); s=bpy.context.scene; s.render.engine='CYCLES'; cy=s.cycles; cy.samples=24; cy.use_denoising=True; cy.max_bounces=5; cy.transparent_max_bounces=16; s.render.film_transparent=True; s.view_settings.view_transform='Standard'; s.render.image_settings.file_format='PNG'; s.render.image_settings.color_mode='RGBA'; s.render.image_settings.color_depth='16'
w=bpy.data.worlds.new('w'); s.world=w; w.use_nodes=True; w.node_tree.nodes['Background'].inputs[0].default_value=(.35,.62,.72,1); w.node_tree.nodes['Background'].inputs[1].default_value=.75
l=bpy.data.lights.new('s','SUN'); l.energy=3.2; o=bpy.data.objects.new('s',l); o.matrix_world=Euler((math.radians(-28),.2,0)).to_matrix().to_4x4(); s.collection.objects.link(o)
c=bpy.data.objects.new('c',bpy.data.cameras.new('c')); c.data.type='ORTHO'; c.matrix_world=Matrix.Translation((0,-6,0))@Euler((math.pi/2,0,0)).to_matrix().to_4x4(); s.collection.objects.link(c); s.camera=c
def mat(name,f):
    m=bpy.data.materials.new(name); m.use_nodes=True; t=m.node_tree; t.nodes.clear(); o=t.nodes.new('ShaderNodeOutputMaterial'); t.links.new(f(t).outputs[0],o.inputs[0]); return m
def vcol(t):
    a=t.nodes.new('ShaderNodeVertexColor'); a.layer_name='c'; p=t.nodes.new('ShaderNodeBsdfPrincipled'); p.inputs['Roughness'].default_value=.32; t.links.new(a.outputs[0],p.inputs['Base Color']); return p
FM=mat('fish',vcol)
def obj(V,F,C,m,name='x'):
    me=bpy.data.meshes.new(name); me.from_pydata([tuple(v) for v in V],[],F); me.materials.append(m); me.polygons.foreach_set('use_smooth',[True]*len(me.polygons))
    if C is not None: a=me.color_attributes.new('c','FLOAT_COLOR','POINT'); a.data.foreach_set('color',np.c_[C,np.ones(len(C))].ravel().astype(np.float32))
    ob=bpy.data.objects.new(name,me); s.collection.objects.link(ob); return ob
def fish(kind,ph):
    n,k=40,20; x=np.linspace(0,1,n); prof=dict(tang=lambda x:.30*np.sin(np.pi*x**.62)**.75*(1-x**6)+.012,shoal=lambda x:.135*np.sin(np.pi*x**.55)**.8*(1-x**5)+.010)[kind](x); V=[];C=[];F=[]
    bend=lambda X:.060*np.clip(X-.25,0,2)**1.6*2.2*math.sin(ph-3.2*X) if np.ndim(X)==0 else .060*np.clip(X-.25,0,2)**1.6*2.2*np.sin(ph-3.2*X)
    def colr(X,z,h):
        q=z/max(h,1e-3)
        if kind=='tang': c=np.array([.98,.66,.04]) if X<.86 else np.array([.98,.80,.25]); st=1 if (.17<X<.23) or (.40<X<.47) else 0; c=c*(1-st)+np.array([.02,.03,.08])*st; return c*(.62+.38*(q*.5+.5))+(np.array([.25,.22,.10]) if q<-.6 else 0)
        return np.array([.10,.24,.32])*max(0,q)+np.array([.72,.82,.84])*(1-max(0,q))+(np.array([.35,.30,.0]) if abs(q-.12)<.12 else 0)
    for i in range(n):
        for j in range(k): a=2*np.pi*j/k; z=prof[i]*math.sin(a); V.append((x[i]-.5,prof[i]*.36*math.cos(a)+bend(x[i]),z)); C.append(colr(x[i],z,prof[i]))
    F=[(i*k+j,i*k+(j+1)%k,(i+1)*k+(j+1)%k,(i+1)*k+j) for i in range(n-1) for j in range(k)]; obs=[obj(V,F,np.array(C),FM)]
    def fin(P,col): 
        P=np.array(P,float); V=[(p[0]-.5,bend(p[0])+p[2] if len(p)>2 else bend(p[0]),p[1]) for p in P]; obs.append(obj(V,[tuple(range(len(P)))],np.tile(col,(len(P),1)),FM))
    H=.30 if kind=='tang' else .15; col=(.98,.74,.12) if kind=='tang' else (.55,.66,.62)
    for sg in(1,-1): fin([(.95,0),(1.04,sg*H*.42),(1.20,sg*H*.92),(1.15,sg*H*.40),(1.09,0)],col); fin([(.34 if sg>0 else .55,sg*H*.86),(.48 if sg>0 else .62,sg*H*1.28),(.74,sg*H*1.05),(.86,sg*H*.45),(.70,sg*H*.60)],col)
    e=obj([( .085+.020*math.cos(a)-.5,-.36*H*.92,H*.16+.020*math.sin(a)) for a in np.linspace(0,2*np.pi,16,endpoint=False)],[tuple(range(16))],np.zeros((16,3))+.005,FM); obs.append(e); return obs
def clear(L):
    for o in L: bpy.data.objects.remove(o)
def go(d,i,w,h,sc_): c.data.ortho_scale=sc_; s.render.resolution_x=w; s.render.resolution_y=h; s.render.filepath=os.path.abspath(f'sp/{d}/{i:02d}.png'); bpy.ops.render.render(write_still=True)
for k in('tang','shoal'):
    for i in range(8): L=fish(k,2*np.pi*i/8); [setattr(o,'matrix_world',Euler((0,0,.42)).to_matrix().to_4x4()) for o in L]; go(k,i,224,128 if k=='tang' else 96,1.5); clear(L)
def jm(t):
    lw=t.nodes.new('ShaderNodeLayerWeight'); lw.inputs[0].default_value=.35; e=t.nodes.new('ShaderNodeEmission'); r=t.nodes.new('ShaderNodeValToRGB'); r.color_ramp.elements[0].color=(.12,.26,.62,1); r.color_ramp.elements[1].color=(.80,.72,1.,1); t.links.new(lw.outputs[1],r.inputs[0]); t.links.new(r.outputs[0],e.inputs[0]); m=t.nodes.new('ShaderNodeMath'); m.operation='MULTIPLY_ADD'; m.inputs[1].default_value=.80; m.inputs[2].default_value=.12; t.links.new(lw.outputs[1],m.inputs[0]); tr=t.nodes.new('ShaderNodeBsdfTransparent'); x=t.nodes.new('ShaderNodeMixShader'); t.links.new(m.outputs[0],x.inputs[0]); t.links.new(tr.outputs[0],x.inputs[1]); t.links.new(e.outputs[0],x.inputs[2]); return x
def tm(t):
    e=t.nodes.new('ShaderNodeEmission'); e.inputs[0].default_value=(.72,.55,1.,1); e.inputs[1].default_value=.8; tr=t.nodes.new('ShaderNodeBsdfTransparent'); x=t.nodes.new('ShaderNodeMixShader'); x.inputs[0].default_value=.42; t.links.new(tr.outputs[0],x.inputs[1]); t.links.new(e.outputs[0],x.inputs[2]); return x
JM,TM=mat('jm',jm),mat('tm',tm); g=np.random.default_rng(4); TT=[(a,g.uniform(.75,1.25),g.uniform(0,6)) for a in np.linspace(0,2*np.pi,22,endpoint=False)]; OA=[(a,g.uniform(.8,1.1),g.uniform(0,6)) for a in(.4,2.,3.6,5.2)]
def jelly(ph):
    q=.5+.5*math.cos(ph); q=q**1.6; R=.46-.11*q; H=.40+.09*q; n,k=26,48; V=[];F=[]
    for i in range(n):
        u=i/(n-1)*1.72; rr=R*math.sin(min(u,1.72))**.85*(1-.16*q*max(0,u-1.2)); z=H*math.cos(u)
        for j in range(k): a=2*np.pi*j/k; w=1+.035*math.cos(a*8)*(u/1.7)**4; V.append((rr*w*math.cos(a),rr*w*math.sin(a),z+.02*math.cos(a*16)*(u/1.72)**8))
    F=[(i*k+j,i*k+(j+1)%k,(i+1)*k+(j+1)%k,(i+1)*k+j) for i in range(n-1) for j in range(k)]; L=[obj(V,F,None,JM)]
    V=[(v[0]*.55,v[1]*.55,v[2]*.62-.03) for v in V]; L.append(obj(V,F,None,JM))
    def rib(a,ln,p,r0,wd,wob,m,frill=0):
        N=34; V=[]
        for i in range(N+1): u=i/N; lag=ph-u*3.4+p*0; x=(r0*(1-.25*u)+wob*u*math.sin(lag+p))*math.cos(a)+.05*u*math.sin(2*np.pi*u+ph+p); y=(r0*(1-.25*u)+wob*u*math.sin(lag+p))*math.sin(a); z=-.06-ln*u; w=wd*(1-.75*u)*(1+frill*math.sin(u*46+p)); V+=[(x-w,y,z),(x+w,y,z)]
        L.append(obj(V,[(2*i,2*i+1,2*i+3,2*i+2) for i in range(N)],None,m))
    for a,ln,p in TT: rib(a,1.05*ln,p,R*.93,.0045,.07,TM)
    for a,ln,p in OA: rib(a,.72*ln,p,.07,.034,.05,TM,.5)
    return L
for i in(range(24) if not os.path.exists('sp/jelly/23.png') else []): L=jelly(2*np.pi*i/24); [setattr(o,'location',(0,0,.52)) for o in L]; go('jelly',i,240,400,2.2); clear(L)
