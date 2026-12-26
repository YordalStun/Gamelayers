# hut3 -> hut4: made for 4K. sharper furniture, a real fire bed (coals that glow in their cracks, burnt logs), a stone firebox black with soot
s=open('../hut/hut.py').read()
def r(a,b,k=1):
    global s; assert s.count(a)==k,(s.count(a),a[:80]); s=s.replace(a,b)
r("f=f'assets/{k}/{k}.blend'","f=f'assets/{k}_4k/{k}.blend'; f=f if os.path.exists(R+f) else f'assets/{k}/{k}.blend'")
r("forest3.blend","forest4.blend",s.count("forest3.blend"))
i=s.index("fy=yb-.33; char="); j=s.index("np.save('../hut/fire.npy'")
s=s[:i]+'''fy=yb-.33
def burnt(name,ember,glow,ash):      # burnt wood: black and cracked, grey ash where it faces up, fire inside the cracks
    m=M(name); ge=m.n('NewGeometry'); tc=(m.n('TexCoord'),'Object'); nz=m.n('TexNoise',i_Scale=14.,i_Detail=6,i_Vector=tc); wv=mix(m,.10,tc,(nz,1)); vo=m.n('TexVoronoi',feature='DISTANCE_TO_EDGE',i_Scale=ember,i_Vector=wv); vs=m.n('TexVoronoi',feature='DISTANCE_TO_EDGE',i_Scale=ember*2.7,i_Vector=wv); sx=m.n('SeparateXYZ',i_Vector=(ge,'Normal')); px=m.n('SeparateXYZ',i_Vector=(ge,'Position'))
    cr=m.n('MapRange',i_Value=(vo,0),i_1=.0,i_2=.030,i_3=1.,i_4=0.); cr2=m.n('MapRange',i_Value=(vs,0),i_1=.0,i_2=.022,i_3=.35,i_4=0.); c_=m.n('Math',operation='MAXIMUM',i_0=(cr,0),i_1=(cr2,0)); lowz=m.n('MapRange',i_Value=(px,2),i_1=FZ+.055,i_2=FZ+.055+glow[1],i_3=1.,i_4=.0); big_=m.n('TexNoise',i_Scale=9.,i_Detail=3,i_Vector=(ge,'Position')); hot=m.n('MapRange',i_Value=(big_,0),i_1=.44,i_2=.68); body=m.n('Math',operation='MULTIPLY',i_0=(lowz,0),i_1=(hot,0)); under=m.n('MapRange',i_Value=(sx,2),i_1=.45,i_2=-.5,i_3=.12,i_4=1.); b2=m.n('Math',operation='MULTIPLY',i_0=(body,0),i_1=(under,0)); b3=m.n('Math',operation='MULTIPLY',i_0=(b2,0),i_1=glow[2]); cz=m.n('Math',operation='MULTIPLY',i_0=(c_,0),i_1=(body,0)); c2=m.n('Math',operation='MULTIPLY',i_0=(cz,0),i_1=glow[3]); e=m.n('Math',operation='ADD',i_0=(c2,0),i_1=(b3,0)); st=m.n('Math',operation='MULTIPLY',i_0=(e,0),i_1=glow[0])
    ra=m.n('ValToRGB',i_Fac=(e,0)); q=ra.color_ramp; q.elements[0].position=.0; q.elements[0].color=(.55,.030,.002,1); q.elements[1].position=1.; q.elements[1].color=(1,.30,.045,1); k_=q.elements.new(.45); k_.color=(1,.105,.008,1)
    up=m.n('MapRange',i_Value=(sx,2),i_1=.35,i_2=.95); an=m.n('TexNoise',i_Scale=38.,i_Detail=8,i_Vector=(ge,'Position')); a2=m.n('MapRange',i_Value=(an,0),i_1=.42,i_2=.62); af=m.n('Math',operation='MULTIPLY',i_0=(up,0),i_1=(a2,0)); af2=m.n('Math',operation='MULTIPLY',i_0=(af,0),i_1=ash); co=mix(m,(an,0),(.006,.005,.0045,1),(.026,.020,.016,1)); co=mix(m,(af2,0),co,(.17,.155,.14,1))
    bh=m.n('MapRange',i_Value=(vo,0),i_1=0.,i_2=.12); bn=m.n('Math',operation='ADD',i_0=(bh,0),i_1=(an,0)); bu=m.n('Bump',i_Strength=.75,i_Distance=.006,i_Height=(bn,0)); b=m.n('BsdfPrincipled',i_Base_Color=co,i_Roughness=.92,i_Emission_Color=(ra,0),i_Emission_Strength=(st,0),i_Normal=(bu,0)); m.n('OutputMaterial',i_Surface=(b,0)); return m.m
char=burnt('hutchar',26.,(5.,.115,.22,.75),.30); EMB=burnt('hutember',62.,(6.5,.070,.80,.8),1.); ASH=mat('hutash','stone_floor',(1.5,1.45,1.4),.12,.62,3.,.6,rough=.97,var=0.)
def lump(c,sz,m,sub=3,rough=.34,flat_=1.):      # an uneven piece of coal
    import bmesh; from mathutils import noise; me=D.meshes.new('coal'); bm=bmesh.new(); bmesh.ops.create_icosphere(bm,subdivisions=sub,radius=1.); o_=Vector(rng.random(3)*50)
    for v in bm.verts: d=v.co.normalized(); k=1+rough*noise.noise(d*1.4+o_)+rough*.55*noise.noise(d*3.3+o_)+rough*.22*noise.noise(d*8.+o_); q=[round(x_*2.2)/2.2*.35+x_*.65 for x_ in d]; v.co=Vector(q)*k
    bm.to_mesh(me); bm.free(); return link('coal',me,c,tuple(rng.uniform(0,6.28,3)),(sz*rng.uniform(.8,1.45),sz*rng.uniform(.75,1.1),sz*rng.uniform(.6,.95)*flat_),[m],smooth=True)
def burntlog(p,q,rad,m):      # a log eaten by the fire: thinner in places, cracked across, rough ends
    from mathutils import noise; p,q=Vector(p),Vector(q); L=(q-p).length; ns,nl=110,int(L/.0055); o_=Vector(rng.random(3)*50); V=np.zeros(((nl+1)*ns,3)); 
    for i in range(nl+1):
        t=i/nl; e=min(t,1-t)*L; cap=min(1.,(e/.030)**.5) if e<.030 else 1.
        for j in range(ns):
            a=2*math.pi*j/ns; d=Vector((math.cos(a),math.sin(a),0)); w=Vector((d.x*1.2,d.y*1.2,t*L*9)); k=1+.16*noise.noise(w+o_)+.10*noise.noise(Vector((d.x*3,d.y*3,t*L*26))+o_)-.075*max(0.,1-abs(noise.noise(Vector((d.x*4.2,d.y*4.2,t*L*17))+o_*2))*9)-.05*max(0.,1-abs(noise.noise(Vector((d.x*8.,d.y*8.,t*L*6))+o_*3))*8); rr=rad*k*(.25+.75*cap); V[i*ns+j]=(rr*d.x,rr*d.y,L*t+.010*noise.noise(Vector((d.x*3,d.y*3,7.))+o_)*(1 if t>.5 else -1)*(cap<1))
    F=[(i*ns+j,i*ns+(j+1)%ns,(i+1)*ns+(j+1)%ns,(i+1)*ns+j) for i in range(nl) for j in range(ns)]+[tuple(range(ns))[::-1],tuple(range(nl*ns,(nl+1)*ns))]; me=D.meshes.new('burntlog'); me.from_pydata(V.tolist(),[],F); o=link('burntlog',me,p,mats=[m],smooth=True); o.rotation_mode='QUATERNION'; o.rotation_quaternion=(q-p).to_track_quat('Z','Y'); return o
for (a,b,rr) in(((-.34,-.02,.12),(.33,.05,.13),.060),((-.30,.13,.11),(.34,.11,.12),.056),((-.24,-.05,.225),(.29,.12,.255),.050),((-.33,.11,.215),(.10,-.06,.315),.044)): burntlog((FX+a[0],fy+a[1],a[2]),(FX+b[0],fy+b[1],b[2]),rr,char)
for _ in range(210):
    a,b=rng.normal(0,.17),rng.uniform(-.17,.17); a=float(np.clip(a,-.40,.40)); sz=rng.uniform(.010,.025)*(1-.35*abs(a)/.4); lump((FX+a,fy+b,.055+sz*.55+rng.uniform(0,.030)*(1-abs(a)/.45)),sz,EMB,3)
for _ in range(90): a,b=rng.uniform(-.44,.44),rng.uniform(-.23,.20); sz=rng.uniform(.004,.010); lump((FX+a,fy+b,.057+sz*.4),sz,EMB if rng.random()<.35 else char,2)
def ashbed():      # a low heap of ash under it all
    nx_,ny_=150,90; x,y=np.meshgrid(np.linspace(-.45,.45,nx_),np.linspace(-.26,.24,ny_)); from mathutils import noise; h=np.array([[noise.noise(Vector((a*9,b*9,1.)))*.010+noise.noise(Vector((a*40,b*40,4.)))*.0035 for a in x[0]] for b in y[:,0]]); e=np.clip(1-np.maximum(np.abs(x)/.45,np.abs(y+.01)/.25)**3,0,1); z=.0555+e*(.017+h); ii=np.arange(nx_*ny_).reshape(ny_,nx_); q=np.stack([ii[:-1,:-1],ii[:-1,1:],ii[1:,1:],ii[1:,:-1]],-1).reshape(-1,4); me=D.meshes.new('ash'); me.from_pydata(np.stack([x+FX,y+fy,z],-1).reshape(-1,3).tolist(),[],q.tolist()); l=me.uv_layers.new(); idx=np.empty(len(me.loops),int); me.loops.foreach_get('vertex_index',idx); l.data.foreach_set('uv',np.stack([x,y],-1).reshape(-1,2)[idx].astype(np.float32).ravel()); link('ash',me,mats=[ASH],smooth=True)
ashbed()
'''+s[j:]
# the firebox: real stone, black with soot
r("box('soot',(FX-.50,yb-.06,.0),(FX+.50,yb,.95),SOOT,bev=0); box('sootl',(FX-.475,yb-fd+.06,.0),(FX-.455,yb,.9),SOOT,bev=0); box('sootr',(FX+.455,yb-fd+.06,.0),(FX+.475,yb,.9),SOOT,bev=0)","FBR=mat('hutfirebox','rustic_stone_wall',(.20,.165,.14),.35,.80,.85,1.2,.0,rough=.95,var=0.); stone('fbb',(FX-.50,yb-.10,.0),(FX+.50,yb,.95),FBR,'rustic_stone_wall',.035,.012,.85,'y'); stone('fbl',(FX-.60,yb-fd+.05,.0),(FX-.435,yb,.9),FBR,'rustic_stone_wall',.030,.012,.85,'X'); stone('fbr',(FX+.435,yb-fd+.05,.0),(FX+.60,yb,.9),FBR,'rustic_stone_wall',.030,.012,.85,'x')")
r("put('wooden_bookshelf_worn',(HW-.46,5.35,0),math.radians(-90),.93); put('book_encyclopedia_set_01',(HW-.50,5.05,1.24),math.radians(-90),1.); ","""put('wooden_bookshelf_worn',(HW-.46,5.35,0),math.radians(-90),.93)
def fillshelf(cx,cy,s_):      # real books on every shelf: rows, a few leaning, small piles, and gaps
    rg=np.random.default_rng(11); f=R+'assets/decorative_book_set_01/decorative_book_set_01.blend'
    with D.libraries.load(f) as (a,b): b.objects=[n for n in a.objects if n.startswith(('book_hardcover','book_softcover'))]
    B=[o for o in b.objects if o and o.type=='MESH']
    def book(x,z,lean=0.,flat=None,back=0.):      # x along the shelf from its left end as you face it
        o=B[int(rg.integers(len(B)))]; v=np.array([q.co for q in o.data.vertices]); w=float(v[:,0].max()-v[:,0].min()); k=float(rg.uniform(.86,.97)); n=D.objects.new('book',o.data); n.parent=root; col.objects.link(n); n.scale=(k,k,k*float(rg.uniform(.90,1.))); d=-.10+back+float(rg.normal(0,.006)); w*=k
        if flat is None: n.location=(cx+d,cy+.64*s_-x-w/2,z); n.rotation_euler=(lean,0,math.radians(-90)+float(rg.normal(0,.015)))
        else: n.location=(cx+d,cy+.64*s_-x-.12,z+flat+w/2); n.rotation_euler=(0,math.radians(90),math.radians(-90)+float(rg.normal(0,.12))); 
        return w
    for lv,(z0,room) in enumerate(((.115,.235),(.395,.235),(.675,.245),(.965,.265),(1.285,.335),(1.665,.36))):
        z=z0*s_+.002; x=float(rg.uniform(.02,.05)); end=1.24*s_
        while x<end-.05:
            m=rg.random()
            if m<.70:
                for _ in range(int(rg.integers(5,13))):
                    if x>end-.05: break
                    x+=book(x,z)+.0015
                if x<end-.12 and rg.random()<.6: book(x+.035,z,lean=.20); x+=.085
            elif m<.86 and x<end-.26:
                h=0.
                for _ in range(int(rg.integers(2,5))): h+=book(x,z,flat=h)+.001
                x+=.25
            else: x+=float(rg.uniform(.06,.16))
    for o in B: D.objects.remove(o)
fillshelf(HW-.46,5.35,.93); """)
open('hut4.py','w').write(s)
