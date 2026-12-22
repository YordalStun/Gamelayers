# Animals from real species, as see-through pictures.  creatures.py fish | jelly <part>/<parts> | test
import bpy,numpy as np,math,os,sys
from mathutils import Matrix,Euler
bpy.ops.wm.read_factory_settings(use_empty=True); s=bpy.context.scene; s.render.engine='CYCLES'; cy=s.cycles; cy.samples=32; cy.use_denoising=True; cy.max_bounces=8; cy.transparent_max_bounces=24; s.render.film_transparent=True; s.view_settings.view_transform='Standard'; s.render.image_settings.file_format='PNG'; s.render.image_settings.color_mode='RGBA'; s.render.image_settings.color_depth='16'; s.render.use_persistent_data=False; s.render.threads_mode='FIXED'; s.render.threads=2
w=bpy.data.worlds.new('w'); s.world=w; w.use_nodes=True; BG=w.node_tree.nodes['Background'].inputs; BG[0].default_value=(.42,.60,.68,1); BG[1].default_value=.55
l=bpy.data.lights.new('s','SUN'); l.energy=3.6; l.angle=.3; o=bpy.data.objects.new('s',l); o.matrix_world=Euler((math.radians(-20),.25,0)).to_matrix().to_4x4(); s.collection.objects.link(o)
c=bpy.data.objects.new('c',bpy.data.cameras.new('c')); c.data.type='ORTHO'; c.matrix_world=Matrix.Translation((0,-8,0))@Euler((math.pi/2,0,0)).to_matrix().to_4x4(); s.collection.objects.link(c); s.camera=c
def mat(name,kind):
    m=bpy.data.materials.new(name); m.use_nodes=True; t=m.node_tree; t.nodes.clear(); N=lambda k,**p:(lambda q:[setattr(q,a,b) for a,b in p.items()] and q or q)(t.nodes.new('ShaderNode'+k)); L=t.links.new; o=N('OutputMaterial'); a=N('VertexColor',layer_name='c'); tr=N('BsdfTransparent'); mx=N('MixShader')
    if kind=='fish': b=N('BsdfPrincipled'); b.inputs['Roughness'].default_value=.36; b.inputs['Specular IOR Level'].default_value=.5; L(a.outputs[0],b.inputs['Base Color']); L(a.outputs[1],mx.inputs[0])
    else:
        d=N('BsdfTranslucent'); e=N('BsdfDiffuse'); g=N('BsdfGlossy'); g.inputs['Roughness'].default_value=.22; g.inputs[0].default_value=(.8,.9,1,1); L(a.outputs[0],d.inputs[0]); L(a.outputs[0],e.inputs[0]); m1=N('MixShader'); m1.inputs[0].default_value=.35; L(d.outputs[0],m1.inputs[1]); L(e.outputs[0],m1.inputs[2]); b=N('MixShader'); fr=N('LayerWeight'); fr.inputs[0].default_value=.25; h=N('Math',operation='MULTIPLY'); h.inputs[1].default_value=.25 if kind=='bell' else .05; L(fr.outputs[0],h.inputs[0]); L(h.outputs[0],b.inputs[0]); L(m1.outputs[0],b.inputs[1]); L(g.outputs[0],b.inputs[2])
        lw=N('LayerWeight'); lw.inputs[0].default_value=.5; p=N('Math',operation='POWER'); L(lw.outputs[1],p.inputs[0]); p.inputs[1].default_value=2.2; q=N('Math',operation='MULTIPLY_ADD'); L(p.outputs[0],q.inputs[0]); q.inputs[1].default_value=1.1 if kind=='bell' else .5; q.inputs[2].default_value=.62; al=N('Math',operation='MULTIPLY',use_clamp=True); L(q.outputs[0],al.inputs[0]); L(a.outputs[1],al.inputs[1]); L(al.outputs[0],mx.inputs[0])
    L(tr.outputs[0],mx.inputs[1]); L(b.outputs[0],mx.inputs[2]); L(mx.outputs[0],o.inputs[0]); return m
def obj(V,F,C,m):
    me=bpy.data.meshes.new('x'); me.from_pydata([tuple(v) for v in V],[],F); me.materials.append(m); me.polygons.foreach_set('use_smooth',[True]*len(me.polygons)); a=me.color_attributes.new('c','FLOAT_COLOR','POINT'); C=np.asarray(C,np.float32); a.data.foreach_set('color',(C if C.shape[1]==4 else np.c_[C,np.ones(len(C))]).ravel().astype(np.float32)); ob=bpy.data.objects.new('x',me); s.collection.objects.link(ob); return ob
grid=lambda n,k,wrap:[(i*k+j,i*k+(j+1)%k,(i+1)*k+(j+1)%k,(i+1)*k+j) for i in range(n-1) for j in range(k if wrap else k-1)]
def clear(L):
    for o in L: me=o.data; bpy.data.objects.remove(o); bpy.data.meshes.remove(me)
def go(f,w,h,sc_): c.data.ortho_scale=sc_; s.render.resolution_x=w; s.render.resolution_y=h; s.render.filepath=os.path.abspath(f); bpy.ops.render.render(write_still=True)
sm=lambda x,a,b:(lambda t:t*t*(3-2*t))(np.clip((x-a)/(b-a),0,1)); FM,BM,AM=mat('fish','fish'),mat('bell','bell'),mat('arm','arm'); RN=np.random.default_rng(3)
# --- fish: outline of back and belly from nose (0) to tail root (1), as in field-guide side views
SP=dict(tang=dict(top=[.034,.086,.132,.158,.165,.150,.120,.085,.056,.048],bot=[.030,.066,.104,.132,.148,.142,.115,.080,.054,.046],wid=.40,tail=(.19,.52),dors=(.27,.86,.085),back=(.62,.13,.03),side=(.88,.30,.07),bel=(.86,.50,.38),fin=(.86,.36,.20)),
 chro=dict(top=[.036,.098,.150,.178,.185,.168,.135,.095,.060,.048],bot=[.030,.074,.120,.155,.172,.162,.130,.090,.056,.046],wid=.38,tail=(.17,.45),dors=(.27,.84,.065),back=(.05,.27,.30),side=(.20,.55,.50),bel=(.68,.82,.74),fin=(.40,.66,.62)),
 shoal=dict(top=[.020,.046,.070,.084,.090,.086,.074,.056,.036,.026],bot=[.018,.050,.080,.100,.108,.102,.084,.058,.034,.024],wid=.46,tail=(.15,.42),dors=(.44,.60,.060),back=(.03,.075,.10),side=(.46,.55,.56),bel=(.80,.82,.80),fin=(.40,.45,.42)))
def fish(kind,ph):
    P=SP[kind]; n,k=72,40; x=np.linspace(0,1,n); u=np.linspace(0,1,10); sp=lambda a:np.convolve(np.pad(np.interp(np.linspace(0,1,n),u,a),4,'edge'),np.ones(9)/9,'valid')*np.minimum(1,(x/.035+.004))**.5; T,B=sp(P['top']),sp(P['bot']); bend=lambda X:.085*np.clip(X-.20,0,2)**1.7*np.sin(ph-3.0*X); Bk,Sd,Be=[np.array(P[a]) for a in('back','side','bel')]; V=[];C=[]
    for i in range(n):
        for j in range(k):
            a=2*np.pi*j/k; q=math.sin(a); z=(T[i] if q>0 else B[i])*np.sign(q)*abs(q)**.92; V.append((x[i]-.5,(T[i]+B[i])/2*P['wid']*math.cos(a)+bend(x[i]),z)); h=q; co=Sd+(Bk-Sd)*sm(h,.15,.85)+(Be-Sd)*sm(-h,.05,.75)
            sc_=.86+.20*(math.sin(x[i]*150)*math.sin(a*22+(int(x[i]*48)%2)*1.57)>-.2); co=co*(sc_ if x[i]>.24 else .95)
            if .225<x[i]<.25 and abs(q)<.8: co=co*.62
            if kind=='shoal' and .12<h<.30: co=co*.7+np.array([.30,.30,.10])*.5
            C.append(co)
    L=[obj(V,grid(n,k,1),np.clip(C,0,1),FM)]; fc=np.array(P['fin'])
    def fin(A,B_,rays,al):      # skin stretched between two edges, with fine rays
        A,B_=np.asarray(A,float),np.asarray(B_,float); m=len(A); K=6; V=[];C=[]
        for i in range(m):
            for j in range(K): q=j/(K-1); p=A[i]*(1-q)+B_[i]*q; V.append((p[0]-.5,bend(p[0])+(p[2] if len(p)>2 else 0),p[1])); C.append([*(fc*(.75+.35*(math.sin(i/m*rays*6.28)>0))),al*(1-.45*q)])
        L.append(obj(V,grid(m,K,0),C,FM))
    m=26; q=np.linspace(0,1,m); tl,th=P['tail']; X=lambda a:np.interp(a,x,x)
    for sg,E in((1,T),(-1,B)): fin(np.stack([np.full(m,.975),sg*E[-1]*(1-q)],1),np.stack([1+tl*(.42+.58*(1-q)**1.4),sg*th*.5*(1-q)**.85*.95],1),11,.85)
    a,b,h=P['dors']; xs=a+(b-a)*q; fin(np.stack([xs,np.interp(xs,x,T)*.96],1),np.stack([xs+.05,np.interp(xs,x,T)+h*np.sin(np.pi*np.clip(q*.92+.08,0,1))**.45*(1.1-.35*q)],1),16,.75)
    a,b=.62,.86; xs=a+(b-a)*q; fin(np.stack([xs,-np.interp(xs,x,B)*.96],1),np.stack([xs+.06,-np.interp(xs,x,B)-h*1.1*np.sin(np.pi*np.clip(q*.9+.1,0,1))**.5],1),10,.7)
    yw=-np.interp(.30,x,(T+B)/2)*P['wid']; fl=.05*math.sin(ph*1+1); fin(np.stack([.285+.02*q,-.035+.05*(q-.5),np.full(m,yw)],1),np.stack([.42+.02*np.sin(q*3),-.075+.12*(q-.5)-fl*.3,np.full(m,yw-.05-fl)],1),7,.5); xs=.34+.06*q; fin(np.stack([xs,-np.interp(xs,x,B)*.95],1),np.stack([xs+.10,-np.interp(xs,x,B)-.075*(1-q*.6)],1),5,.6)
    ex,ez=.105,.030; ey=-np.interp(ex,x,(T+B)/2)*P['wid']*.97; r=.026 if kind!='shoal' else .019
    for rr,off,col in((r,0,(.75,.70,.50)),(r*.62,-.004,(.004,.004,.006))): A=np.linspace(0,6.283,20,endpoint=False); L.append(obj([(ex-.5+rr*math.cos(a),ey+off-.002,ez+rr*math.sin(a)) for a in A]+[(ex-.5,ey+off-rr*.35,ez)],[(i,(i+1)%20,20) for i in range(20)],np.tile(col,(21,1)),FM))
    for o in L: o.matrix_world=Euler((0,0,.36)).to_matrix().to_4x4()
    return L
# --- sea nettle: striped golden bell, frilled mouth arms, long thin stinging tentacles
TN=[(a+RN.normal()*.05,RN.uniform(.65,1.15),RN.uniform(0,6.28),RN.uniform(.6,1.3)) for a in np.linspace(0,2*np.pi,24,endpoint=False)]; AR=[(a,RN.uniform(.75,1.1),RN.uniform(0,6.28)) for a in(.3,1.9,3.45,5.0,2.6,.95)]
def jelly(ph):
    q=(.5+.5*math.cos(ph))**1.5; R=.50-.085*q; H=.335+.085*q; n,k=70,224; th=np.linspace(0,1,n)*(1.72+.18*q); A=np.arange(k)*2*np.pi/k; TH,AA=np.meshgrid(th,A,indexing='ij'); u=TH/th[-1]; lob=np.abs(np.sin(AA*16)); fold=.018*np.sin(AA*32)*sm(u,.55,1.)+.010*np.sin(AA*7+1)*u; r=R*np.sin(np.minimum(TH,1.75))**.82*(1+fold)*(1-.22*q*sm(u,.80,1.)); z=H*np.cos(TH)-.050*lob*sm(u,.90,1.)-.02*np.sin(AA*3+ph)*u; V=np.stack([r*np.cos(AA),r*np.sin(AA),z],-1).reshape(-1,3)
    sd=np.abs((AA*16/(2*np.pi)+.5)%1-.5)*2; wd=.16+.42*sm(u,.25,.95); st=(1-sm(sd,wd*.7,wd*1.15))*sm(u,.20,.34)*(1-sm(u,.93,1.)); nse=.85+.3*RN.random(TH.shape); base=np.array([.80,.52,.28]); dk=np.array([.42,.13,.045]); C=base*(1-st[...,None])+dk*st[...,None]; C=C*nse[...,None]; al=.34+.50*st+.30*np.exp(-(u/.10)**2)+.25*sm(u,.90,1.); L=[obj(V,grid(n,k,1),np.dstack([C,al]).reshape(-1,4),BM)]
    V2=V*[.86,.86,.80]-[0,0,.035]; L.append(obj(V2,grid(n,k,1),np.dstack([np.broadcast_to([.88,.66,.46],C.shape),.16+0*al]).reshape(-1,4),BM))
    for i in range(4):          # the pale stomach pouches
        a=i*np.pi/2+.5; m1,m2=18,14; V=[];
        for y in range(m1):
            for x in range(m2): e,f=np.pi*y/(m1-1),2*np.pi*x/m2; V.append((.13*math.cos(a)+.075*math.sin(e)*math.cos(f),.13*math.sin(a)+.075*math.sin(e)*math.sin(f),.10+.05*math.cos(e)))
        L.append(obj(V,grid(m1,m2,1),np.tile([.95,.74,.58,.40],(len(V),1)),AM))
    sway=lambda g,p,a_:a_*np.array([math.sin(ph-g*3.6+p),math.cos(ph*1-g*2.9+p*1.7)])*g
    for a,ln,p in AR:
        n2,k2=300,11; V=[];C=[]; ca,sa=math.cos(a),math.sin(a); LN=1.55*ln
        for i in range(n2):
            g=i/(n2-1); m=np.array([.06*ca*(1+1.2*g),.06*sa*(1+1.2*g)])+sway(g,p,.10)+.045*g*np.array([math.sin(g*8+p),math.cos(g*7+p)]); wd=.105*(1-g)**.75*(.55+.45*math.sin(min(1,g*4)*1.57)); tw=a+2.2*g+p
            for j in range(k2): e=(j/(k2-1)-.5)*2; am=wd*.50*abs(e)**1.6; f=am*(math.sin(g*95+p+e*2)+.6*math.sin(g*171+2*p+e*5)); V.append((m[0]+e*wd*math.cos(tw)-f*math.sin(tw),m[1]+e*wd*math.sin(tw)+f*math.cos(tw),.06-LN*g+.35*am*math.sin(g*120+3*p))); C.append((.93,.74-.12*abs(e),.60-.16*abs(e),(.30+.38*abs(e)**2)*(1-g**3)))
        L.append(obj(V,grid(n2,k2,0),C,AM))
    for a,ln,p,th_ in TN:
        n3,k3=90,5; V=[];C=[]; rr=R*(1-.22*q)*.97; LN=2.15*ln
        for i in range(n3):
            g=i/(n3-1); m=np.array([math.cos(a),math.sin(a)])*rr*(1-.18*g)+sway(g**1.1,p*.25+a*.5,.17)+.035*g*np.array([math.sin(g*13+p),math.cos(g*11+p)]); z=-.06-LN*g; t=.0062*th_*(1-.70*g)
            for j in range(k3): f=6.283*j/k3; V.append((m[0]+t*math.cos(f),m[1]+t*math.sin(f),z)); C.append((.50,.17,.085,.80*(1-g**2)))
        L.append(obj(V,grid(n3,k3,1),C,AM))
    for o in L: o.matrix_world=Matrix.Translation((0,0,.98))@Euler((-.16,0,0)).to_matrix().to_4x4()
    return L
if __name__=='__main__':
    M=sys.argv[1]
    if M in('fish','test'):
        for kd in('tang','chro','shoal'):
            for i in(range(8) if M=='fish' else (1,)): L=fish(kd,2*np.pi*i/8); os.makedirs(f'sp2/{kd}',exist_ok=True); go(f'sp2/{kd}/{i:02d}.png' if M=='fish' else f't/c_{kd}.png',384,208 if kd!='shoal' else 128,1.42); clear(L)
    if M=='test': L=jelly(.9); go('t/c_jelly.png',420,900,2.9); clear(L)
    if M=='jelly':
        p,q=map(int,sys.argv[2].split('/')); os.makedirs('sp2/jelly',exist_ok=True)
        for i in range(p,24,q): L=jelly(2*np.pi*i/24); go(f'sp2/jelly/{i:02d}.png',340,730,2.9); clear(L)
