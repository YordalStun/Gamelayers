# Draft transitions between the main pages. Every one hides the page change in a different way.
#   pages.py sheet <out.png> <cols> name:frame,frame...   |   pages.py run <name> <part>/<parts>
import os,sys,math,numpy as np,cv2,glob
import fx,cam,spots,path
import compose as C
from compose import W,H,HD,ss,xx,yy,warp,sprite,ui_alpha,calm,scrim,TB
cv2.setNumThreads(1); ease=lambda x:float(path.ease(x)); L0=cam.LENS*16/9*H
def shot(n): return cv2.imread(f'shots/{n}.png')[31:780,8:1036].astype(np.float32)/255
UI=dict(lib=C.LIB,set=C.SET,game=shot('2b-library-cs2'),match=shot('2c-library-cs2-match'),crew=shot('3c-crew')); AL={k:ui_alpha(v) for k,v in UI.items()}; AL['set'][HD-1:HD+1]=.8
AL['match'][203:537,28:623]=1; AL['match'][631:669]=np.maximum(AL['match'][631:669],0)      # the player stays solid: no forest behind video
PL=dict(lib='plate0.exr',set='plate1.exr',game='pl/game.exr',match='pl/match.exr',crew='pl/crewf.exr'); E={}
def ex(f):
    if f not in E:
        if len(E)>7: E.pop(next(iter(E)))
        E[f]=fx.load(f)
    return E[f]
def zof(e): m=e['Mist.Z']; m=m if m.ndim==2 else m[...,0]; return np.clip(m,1e-4,1)**2*80
def rays(q,w,h): p,r,U,f=cam.basis(q); L=cam.LENS*16/9*h; j,i=np.mgrid[0:h,0:w].astype(np.float32); a=(i+.5-w/2)/L; b=(h/2-j-.5)/L; D=f+a[...,None]*r+b[...,None]*U; return p,r,U,f,L,D/np.linalg.norm(D,axis=-1,keepdims=True)
def shift(e,q0,q1):      # the same picture from a slightly different camera, using its depth
    if np.abs(q1-q0).max()<1e-5: return e
    z0=zof(e).astype(np.float32); h,w=z0.shape; p,_,_,_,_,D=rays(q1,w,h); p0,r0,U0,f0,L,_=rays(q0,w,h); d=z0; 
    for _ in range(4):
        X=p+D*d[...,None]-p0; zz=np.maximum(X@f0,.05); mx=((X@r0)/zz*L+w/2-.5).astype(np.float32); my=(h/2-(X@U0)/zz*L-.5).astype(np.float32); s=cv2.remap(z0,mx,my,cv2.INTER_LINEAR,borderMode=cv2.BORDER_REFLECT); hit=p0+(X/np.linalg.norm(X,axis=-1,keepdims=True))*s[...,None]; d=np.maximum(((hit-p)*D).sum(-1),.05).astype(np.float32)
    f=lambda a:cv2.remap(a,mx,my,cv2.INTER_LINEAR,borderMode=cv2.BORDER_REFLECT); return {'Combined':f(e['Combined']),'Mist.Z':f(e['Mist.Z'])}
def lit(e,q,T,light=1.,warm=1.,fog=0.,fogc=(.46,.50,.46)):   # shade + grade at a light level; fog thickens with distance
    P=dict(fx.P); P['ray']*=light; P['amb']=tuple(np.array(P['amb'])*max(light,.05)); P['glow']=tuple(np.array(P['glow'])*warm)
    if light<1: e=dict(e,Combined=e['Combined']*1.)
    x=fx.shade(e,q,T,P=P,steps=30)
    if fog>0: d=zof(e); k=1-np.exp(-np.maximum(d-.2,0)*fog); x=x*(1-k[...,None])+np.array(fogc)*k[...,None]
    y=fx.grade(x,P=P)[...,::-1].astype(np.float32); return cv2.resize(y,(W,H),interpolation=cv2.INTER_CUBIC)
def night(y,k,floor=.30):   # the hollow behind the player: dim, cool, still
    if k<=0: return y
    g=y.mean(-1,keepdims=True); c=(g+(y-g)*.55)*np.array([.52,.44,.34],np.float32)*(floor/.30)*.80; return y*(1-k)+c*k
# ---------- campfire ----------
FP=np.load('fire.npy'); RN=np.random.default_rng(4)
def proj(X,q): p,r,U,f=cam.basis(q); d=np.asarray(X,float)-p; z=d@f; return W/2+(d@r)/z*L0,H/2-(d@U)/z*L0,z
def noise(seed,s,n=256): g=np.random.default_rng(seed); a=cv2.GaussianBlur(np.tile(g.normal(size=(n,n)),(3,3)),(0,0),s)[n:2*n,n:2*n]; return (a/a.std()).astype(np.float32)
N1,N2,N3=noise(1,14),noise(2,6),noise(3,26)
def smp(a,x,y): return cv2.remap(a,(x%256).astype(np.float32),(y%256).astype(np.float32),cv2.INTER_LINEAR,borderMode=cv2.BORDER_WRAP)
def flick(t): return 1+.07*math.sin(t*11.3)+.05*math.sin(t*17.9+1)+.04*math.sin(t*29+2)
def flames(o,q,t,k=1.,lean=0.):
    if k<=.01: return o
    x0,y0,z=proj(FP+[0,0,.12],q)
    if z<.3 or not -300<x0<W+300: return o
    u=L0/z; S=u*.62; hh=1.05*k**.6; X=(xx-x0)/S; Y=(y0-yy)/S; X=X-lean*np.clip(Y,0,2)**1.6; h=np.clip(Y/hh,0,1.3)
    X=X+.16*h*smp(N1,xx*.55+30,yy*.55+t*250)+.06*h*smp(N2,xx*1.2,yy*1.2+t*430); w=.40*k**.4*np.clip(1-h,0,1)**.75*(.55+1.6*np.sqrt(np.clip(h,0,1)))*(h<1)+1e-3
    b=np.clip(1-np.abs(X)/w,0,1)*(Y>-.05)*np.clip(1.25+.55*smp(N2,xx*1.1,yy*.9+t*520)-h*1.05,0,1.3); b=cv2.GaussianBlur(b.astype(np.float32),(0,0),1.3)
    c=np.stack([ss(b,.55,1.1)*.62,ss(b,.10,.85)*.90,ss(b,.0,.32)],-1); g=np.exp(-((xx-x0)**2+((yy-y0+S*.35)*1.1)**2)/(2*(S*1.05)**2))[...,None]*np.array([.03,.13,.34])*k*flick(t)
    return 1-(1-np.clip(o,0,1))*(1-np.clip(c,0,1))*(1-g)
SP=RN.uniform(0,1,(46,5))
def sparks(o,q,t,k=1.,rise=1.,n=46):
    x0,y0,z=proj(FP+[0,0,.3],q)
    if k<=0 or z<.3: return o
    u=L0/z; L=np.zeros((H,W),np.float32)
    for a in SP[:n]:
        s=(t*(.30+.35*a[0])*rise+a[1])%1; x=x0+u*((a[2]-.5)*.5+.35*s*math.sin(a[3]*6+s*5+t)); y=y0-u*(.1+1.9*s*rise**.5); cv2.circle(L,(int(x*16),int(y*16)),int(16*(1.7-.9*s)),float((1-s)**.8*(.5+.5*math.sin(t*20+a[4]*6)**2)*k),-1,cv2.LINE_AA,4)
    L=L+.7*cv2.GaussianBlur(L,(0,0),3.2); return 1-(1-np.clip(o,0,1))*(1-np.clip(L[...,None]*np.array([.12,.50,1.]),0,1))
# ---------- forest at each page ----------
def crewE(k): a,b=ex('pl/crewd.exr'),ex('pl/crewf.exr'); return dict(a,Combined=a['Combined']*(1-k)+b['Combined']*k)
def place(n,T,dq=(0,0,0,0,0),fog=0.,fire=1.,light=None,fl=None,lean=0.):
    q=spots.P[n]+np.array(dq,float)
    if n=='crew': o=lit(shift(crewE(fire*flick(T)),spots.P[n],q),q,T,.07,.25,fog,(.10,.11,.12)); return sparks(flames(o,q,T,fire if fl is None else fl,lean),q,T,min(1,fire*1.2))
    e=shift(ex(PL[n]),spots.P[n],q); l=1 if light is None else light; return lit(e,q,T,1.,1.,fog)
def rest(n,T): o=place(n,T); return night(o,1.) if n=='match' else o     # forest as it sits behind a page
MOV={}
def fit(e,h,w): return e if e['Combined'].shape[:2]==(h,w) else {k:cv2.resize(e[k],(w,h),interpolation=cv2.INTER_LINEAR) for k in('Combined','Mist.Z')}
def move(k,u,T):     # rendered camera move, any point along it; eases into the page's own still picture at both ends
    c=[]
    for d,N in((f'mv/{k}',24),(f'mv2/{k}',96)):
        if d not in HV: HV[d]=[int(f[:3]) for f in os.listdir(d)] if os.path.isdir(d) else []
        if HV[d]: i=min(HV[d],key=lambda i:abs(i/N-u)); c.append((abs(i/N-u),f'{d}/{i:03d}.exr',i/N))
    _,f,v=min(c); a,b=float(path.ease(v)),float(path.ease(u)); q0,q1=spots.move(k,a),spots.move(k,b); e=shift(ex(f),q0,q1); A,B=k.split('_')
    for n,w in((A,1-ss(b,.0,.10)),(B,ss(b,.90,1.))):
        if w>0: pl=shift(crewE(flick(T)) if n=='crew' else ex(PL[n]),spots.P[n],q1); h,x=pl['Combined'].shape[:2]; e=fit(e,h,x); e={g:e[g][...,:4]*(1-w)+pl[g][...,:4]*w if e[g].ndim==3 else e[g]*(1-w)+pl[g]*w for g in('Combined','Mist.Z')}
    return e,q1,b
HV={}
# ---------- pages ----------
def back(n,fo): return scrim(fo,1.) if n=='set' else calm(fo,.55) if n in('match','crew') else calm(fo,1.)
def page(n,fo,dx=0,dy=0,s=1.,cx=W/2,cy=H/2,al=1.,dim=True):   # returns the page over the forest, whole frame
    U,A=UI[n],AL[n]
    if dx or dy or s!=1.:
        M=np.array([[s,0,cx-s*cx+dx],[0,s,cy-s*cy+dy]],np.float32); w=lambda a:cv2.warpAffine(a,M,(W,H),flags=cv2.INTER_LINEAR,borderValue=0); a=A.copy(); a[:HD]=0; U=w(U*a[...,None]); a=w(a)[...,None]
    else: a=A[...,None]; U=U*a
    b=back(n,fo) if dim else fo; return b*(1-a*al)+U*al
def over(o,pg,m): m=m[...,None] if np.ndim(m)==2 else m; r=o*(1-m)+pg*m; r[:HD]=o[:HD]; return r
def head(o,k):
    n='set' if k else 'lib'; a=AL[n][:HD,:,None]; b=cv2.GaussianBlur(o[:HD+20],(0,0),6)[:HD]*.62; o[:HD]=b*(1-a)+UI[n][:HD]*a; return o
def still(n,T): fo=rest(n,T); return head(over(fo,page(n,fo),np.ones((H,W),np.float32)),n=='set')
def crop(n,r): x0,y0,x1,y1=r; return UI[n][y0:y1,x0:x1]
def cover(I,w,h,ay):      # fill the box without squashing; crop what doesn't fit
    s=max(w/I.shape[1],h/I.shape[0]); return cv2.warpAffine(I,np.array([[s,0,0],[0,s,(h-I.shape[0]*s)*ay]],np.float32),(w,h),flags=cv2.INTER_AREA,borderMode=cv2.BORDER_REPLICATE)
def card(o,a,ra,b,rb,k,al=1.,rad=14):     # the thing you clicked grows into the thing it opens
    r=[ra[i]+(rb[i]-ra[i])*ease(k) for i in range(4)]; w,h=max(2,int(r[2]-r[0])),max(2,int(r[3]-r[1])); A=cover(crop(a,ra),w,h,1.); B=cover(crop(b,rb),w,h,0.); m=ss(k,.46,.66); I=A*(1-m)+B*m
    M=np.array([[1,0,r[0]],[0,1,r[1]]],np.float32); im=cv2.warpAffine(I,M,(W,H)); d=np.maximum(np.maximum(r[0]+rad-xx,xx-(r[2]-rad)),0)**2+np.maximum(np.maximum(r[1]+rad-yy,yy-(r[3]-rad)),0)**2; mk=(1-ss(np.sqrt(d),rad-1,rad+.6))*al; sh=cv2.GaussianBlur(mk,(0,0),16); o=over(o*(1-.35*sh[...,None]*math.sin(math.pi*np.clip(k,0,1))),im,mk); return o
G2=np.random.default_rng(8)
# 2 Library > Game: walk in. The game you clicked flies up into its banner while you push through the leaves.
BR=[(G2.uniform(0,6.28),G2.uniform(.0,.75),G2.uniform(260,520),G2.integers(0,95),G2.uniform(-3,3)) for _ in range(20)]
CARD=(523,155,1000,466); BAN=(27,132,985,318)
def lib_game(p,T):
    e,q,u=move('lib_game',p,T); fo=lit(e,q,T); o=fo; a=1-ss(p,.12,.46); b=ss(p,.58,.92)
    if a>0: o=over(o,page('lib',fo,s=1+.9*ease(p*1.1),cx=740,cy=330),a*np.ones((H,W),np.float32))
    if b>0: o=over(o,page('game',fo,s=.90+.10*ss(p,.55,1),cy=300),b*np.ones((H,W),np.float32))
    L=np.zeros((H,W,4),np.float32)
    for an,st,sz,f0,ro in BR:
        k=(p-st*.62-.06)/.42
        if 0<k<1: r=60+(k**2.2)*900; S=warp(sprite((f0+k*18)%path.NLEAF),W/2+math.cos(an)*r*1.15,H/2+math.sin(an)*r*.85,sz*(.12+1.35*k**1.7),ro+k); S*=ss(k,0,.12); S=cv2.GaussianBlur(S,(0,0),.5+7*k*k); L=L*(1-S[...,3:])+S
    L[...,:3]*=.62; o=o*(1-L[...,3:])+L[...,:3]
    if 0<p<1: o=card(o,'lib',CARD,'game',BAN,p*1.02,1-ss(p,.94,1.))
    return head(o,0)
# 3 Game > Match: a cloud covers the sun, fireflies come out, and the clicked match becomes the player.
TH=(27,387,335,559); PLR=(27,203,623,537); FF=G2.uniform(0,1,(34,6))
def flies(o,t,k,conv=None,c=0.):
    if k<=0: return o
    L=np.zeros((H,W),np.float32)
    for i,a in enumerate(FF):
        x=W*(a[0]+.05*math.sin(t*(.6+a[2])+a[3]*6)); y=HD+(H-HD)*(a[1]+.06*math.sin(t*(.5+a[4])+a[5]*6)); g=(.35+.65*math.sin(t*(1.6+a[2]*1.5)+a[5]*6)**2)*np.clip(k*1.8-a[3]*.8,0,1); r=2.0+1.4*a[4]
        if conv is not None:
            s=ss(c*1.35-.35*a[2],0,1); an=(1-s)*3.2*(a[3]-.2); dx,dy=x-conv[0],y-conv[1]; m=1-s; x=conv[0]+m*(dx*math.cos(an)-dy*math.sin(an)); y=conv[1]+m*(dx*math.sin(an)+dy*math.cos(an)); g=max(g,s); px,py=PV.get(i,(x,y)) if False else (x,y)
        cv2.circle(L,(int(x*16),int(y*16)),int(r*16),float(g),-1,cv2.LINE_AA,4)
    L=L+1.1*cv2.GaussianBlur(L,(0,0),5)+1.6*cv2.GaussianBlur(L,(0,0),14); return 1-(1-np.clip(o,0,1))*(1-np.clip(L[...,None]*np.array([.22,.92,.86]),0,1))
def game_match(p,T):
    d=ss(p,.0,.42); g=ss(p,.40,.62); dq=lambda s:(0,0,-.16*s,0,-2.0*s); fo=0
    if g<1: a=place('game',T,dq(ease(p*.8)*1.2)); fo=night(a,d,.30)*(1-.35*d); sw=np.clip(ss(p*1.75-.35*(xx+yy)/(W+H),.0,.36),0,1)[...,None]; fo=a*(1-sw)+fo*sw
    if g>0: b=night(place('match',T,(0,0,.10*(1-ease(p)),0,1.6*(1-ease(p)))),1.); b=b*(.65+.35*ss(p,.6,1)); fo=b if g>=1 else fo*(1-g)+b*g
    o=fo; pa,pb=1-ss(p,.14,.44),ss(p,.55,.95)
    if pa>0: o=over(o,page('game',fo),pa*np.ones((H,W),np.float32)*(1-.0))
    if pb>0: o=over(o,page('match',fo,dy=16*(1-ss(p,.55,1))),pb*np.ones((H,W),np.float32))
    o=flies(o,T,math.sin(math.pi*min(1,p*1.0))**.7)
    if 0<p<1: o=card(o,'game',TH,'match',PLR,p*1.05,1-ss(p,.95,1.))
    return head(o,0)
# 4 Library > Crew: slip behind three trees. The first takes the Library away, the last brings the Crew page.
def post(i,q):
    x,y,r=spots.POSTS[i]; p,rr,U,f=cam.basis(q); zz=np.linspace(0,6,50); Q=np.stack([np.full(50,x),np.full(50,y),zz],1)-p; z=Q@f
    if z[8]<.12: return np.full(H,9e3),0.                       # already behind the camera (gone off to the right)
    z=np.maximum(z,.12); sx=W/2+(Q@rr)/z*L0; sy=H/2-(Q@U)/z*L0; k=np.argsort(sy); return np.interp(np.arange(H),sy[k],sx[k]),r/float(z[14])*L0
def lib_crew(p,T):
    e,q,u=move('lib_crew',p,T); fk=flick(T); l=1-.93*u; fo=lit(e,q,T,l,1-.75*u); z=cv2.resize(zof(e).astype(np.float32),(W,H)); near=1-ss(z,1.9,2.3); fo=over(sparks(flames(fo,q,T,ss(u,.15,.6)),q,T,ss(u,.3,.8)),fo,near); o=fo
    if p<=0: return still('lib',T)
    if p>=1: return still('crew',T)
    c0,r0=post(0,q); c2,r2=post(2,q)
    m=ss(xx,c0[:,None]-8,c0[:,None]+8)*(1-near)*(1-ss(p,.50,.60)); o=over(o,page('lib',fo),m) if m.max()>0 else o
    m=(1-ss(xx,c2[:,None]-8,c2[:,None]+8))*(1-near*(c2[:,None]<W+900)); m=m*(ss(p,.42,.5) if c2.mean()<W+900 else 1); o=over(o,page('crew',fo),m); return head(o,0)
# 5 Game > Crew: mist rolls in from deep in the trees, swallows everything, and thins to a fire glowing in it.
def fogsheet(t,s=1.): return .5+.23*smp(N3,xx*.20*s-t*46,yy*.30*s+t*5)+.10*smp(N1,xx*.33*s-t*85,yy*.45*s)+.018*smp(N2,xx*.5*s-t*120,yy*.6*s)
def game_crew(p,T):
    k=ss(p,.0,.5); g=ss(p,.46,.60); f1=1.6*k**2.6; f2=.9*(1-ss(p,.5,1.))**2.2; fo=0
    if g<1: fo=place('game',T,(0,.35*ease(p),0,0,0),fog=f1 if p>0 else 0)
    if g>0: b=place('crew',T,(0,-.40*(1-ease(p)),0,2.0*(1-ease(p)),0),fog=f2); fo=b if g>=1 else fo*(1-g)+b*g
    o=fo; F=fogsheet(p*1.5); fr=1.45-2.3*ss(p,.02,.52)
    ma=ss(xx/W+.35*(F-.5)*2-fr*.0,-9,-8)*0+1-ss((1-xx/W)*-1+1-fr+.45*(F-.5)*2,-.42,.30)      # page is lost where the mist has arrived
    if p<.56: o=over(o,page('game',fo),ma*(1-ss(p,.40,.56)))
    q=ss(p,.62,.98)
    if q>0: o=over(o,page('crew',fo),np.clip(ss(q*1.5-F*.62,.0,.5),0,1))
    d=np.clip((ss(p,.05,.48)*(1-ss(p,.55,.93)))*1.25*(F+.45)*np.clip(1.25-ma,0,1)**.8 if p<.56 else (1-ss(p,.55,.95))*1.25*(F+.45),0,.97)[...,None]; x0,y0,_=proj(FP+[0,0,.5],spots.P['crew']); gl=np.exp(-((xx-x0)**2+(yy-y0)**2)/(2*250**2))[...,None]*ss(p,.40,.62); n=ss(p,.35,.75)
    col=np.array([.45,.485,.46])*(1-n)+np.array([.20,.19,.19])*n; col=col*(.75+.45*(F[...,None]-.2))+gl*np.array([.05,.24,.52]); return head(o*(1-d)+col.astype(np.float32)*d,0)
# 6 Match > Crew: fireflies are drawn together, and light the campfire. Its light opens the Crew page.
def match_crew(p,T):
    x0,y0,_=proj(FP+[0,0,.35],spots.P['crew']); ig=ss(p,.50,.62); r=ss(p,.52,1.)**1.25*1500; fo=0; g=ss(p,.28,.46)
    if g<1: fo=night(place('match',T,(0,0,0,-3*ease(p),0)),1.)*(1-.45*g)
    if g>0: b=place('crew',T,(0,.0,0,1.5*(1-ease(p)),0),fire=ig); fo=b if g>=1 else fo*(1-g)+b*g
    o=fo; pa=1-ss(p,.08,.40)
    if pa>0: o=over(o,page('match',fo),pa*np.ones((H,W),np.float32))
    R=np.sqrt((xx-x0)**2+(yy-y0)**2)+22*(smp(N3,xx*.3,yy*.3+T*60)); o=over(o,page('crew',fo),1-ss(R,r-420,r)) if p>.52 else o
    if p<1: ring=np.exp(-((R-r+60)/170)**2)*ss(p,.52,.58)*(1-ss(p,.60,.88)); o=o+(ring[...,None]*np.array([.02,.09,.22]))*(1-np.clip(o,0,1)); fl=math.exp(-((p-.56)/.05)**2); o=o+fl*np.exp(-((xx-x0)**2+(yy-y0)**2)/(2*210**2))[...,None]*np.array([.35,.72,1.])
    return head(flies(o,T,ss(p,.0,.22)*(1-ss(p,.53,.60)),(x0,y0),ss(p,.10,.54)),0)
# 7 Crew > Match: the fire takes the page. It burns away from the campfire outwards, embers on its edge.
BN=None
def crew_match(p,T):
    x0,y0,_=proj(FP+[0,0,.2],spots.P['crew']); g=ss(p,.55,.86); F=smp(N1,xx*.62,yy*.62)*.5+smp(N2,xx*.8,yy*.8)*.28+smp(N3,xx*.5,yy*.5)*.35; R=(np.sqrt(((xx-x0)*.82)**2+(yy-y0)**2)-10)/900+.085*F; f=-.14+1.32*np.clip(p/.76,0,1)**1.25; d=R-f
    fo=0
    if g<1: fo=place('crew',T,(0,0,0,2.0*ease(p),0),fire=1-.75*ss(p,.35,.8),fl=(1+.5*math.sin(math.pi*min(1,p*2)))*(1-ss(p,.45,.85)))
    if g>0: b=night(place('match',T,(0,0,.08*(1-ease(p)),0,0)),1.); fo=b if g>=1 else fo*(1-g)+b*g
    o=fo; new=ss(-d,.10,.30)*ss(p,.30,.7)
    o=over(o,page('match',fo),new)
    if p<.97: ch=ss(d,.0,.10)[...,None]; pg=page('crew',fo)*(.25+.75*ch); o=over(o,pg,ss(d,-.006,.006)); e1=np.exp(-(d/.010)**2)*(1.05+.35*smp(N2,xx*2,yy*2+T*200)); e2=np.exp(-(np.abs(d)/.045)); gl=np.clip(e1,0,1.3)[...,None]*np.array([.18,.60,1.])+e2[...,None]*np.array([.0,.10,.34]); gl[:HD]=0; o=1-(1-np.clip(o,0,1))*(1-np.clip(gl,0,1))
    L=np.zeros((H,W),np.float32)
    for i,a in enumerate(EM):       # bits of glowing ash lift off the edge
        b=(p*1.25-a[2]*.95)/.42
        if 0<b<1: an=a[0]*6.28; rr=(a[2]*.92)*900; x=x0+math.cos(an)*rr*1.2+40*math.sin(b*5+a[3]*6); y=y0-abs(math.sin(an))*rr-150*b*(.4+a[1]); cv2.circle(L,(int(x*16),int(y*16)),int(16*(2.3-1.5*b)*(0.6+a[3])),float((1-b)),-1,cv2.LINE_AA,4)
    L[:HD]=0; L=L+.8*cv2.GaussianBlur(L,(0,0),4); o=1-(1-np.clip(o,0,1))*(1-np.clip(L[...,None]*np.array([.12,.48,1.]),0,1)); return head(o,0)
EM=G2.uniform(0,1,(110,4))
# 8 Game > Settings: turn into the sun. For a moment there's only light, and Settings settles out of it.
def streak(o,x0,y0,k):     # light pulled out in rays from the sun
    b=np.clip(o-.42,0,1)*1.6; b=cv2.resize(b,(W//3,H//3),interpolation=cv2.INTER_AREA); M=lambda s:np.array([[s,0,x0/3*(1-s)],[0,s,y0/3*(1-s)]],np.float32)
    for s in(1.04,1.08,1.17,1.36): b=(b+cv2.warpAffine(b,M(s),(W//3,H//3),borderMode=cv2.BORDER_REPLICATE)*.98)/1.85
    return o+cv2.resize(b,(W,H),interpolation=cv2.INTER_CUBIC)*k
def game_set(p,T):
    k=math.exp(-((p-.47)/.20)**2); g=ss(p,.38,.56); sx=W*(1.05-1.0*p) ; sy=H*.16
    fo=0
    if g<1: s=ss(p,0,.56)**1.6; fo=place('game',T,(.25*s,0,0,18*s,2*s))
    if g>0: s=(1-ss(p,.38,1.))**1.7; b=place('set',T,(-.30*s,0,0,-17*s,2*s)); fo=b if g>=1 else fo*(1-g)+b*g
    o=fo; pa,pb=1-ss(p,.10,.36),ss(p,.60,.92)
    if pa>0: o=over(o,page('game',fo,dx=-520*ss(p,0,.47)**1.6),pa*np.ones((H,W),np.float32))
    if pb>0: o=over(o,page('set',fo,dx=190*(1-ss(p,.5,1))**2),pb*np.ones((H,W),np.float32))
    v=int(120*4*abs(ss(p+.012,0,1)-ss(p-.012,0,1))*k)|1; o=cv2.blur(o,(v,1)) if v>3 else o
    if k>.01:
        o=streak(o,sx,sy,.42*k); r=np.sqrt((xx-sx)**2+((yy-sy)*1.1)**2); w=(np.exp(-(r/(110+330*k))**2)*.62*k+k**3*.19)[...,None]; o=1-(1-np.clip(o,0,1))*(1-np.clip(w*np.array([.60,.86,1.]),0,1))
    return head(o,p>.47)
# 9 Match > Settings: rise up out of the ferns. The Match page sinks into the undergrowth, daylight comes back.
def match_set(p,T):
    e,q,u=move('match_set',p,T); a=lit(e,q,T); fo=night(a,1-ss(p,.12,.72)); o=fo; z=cv2.resize(zof(e).astype(np.float32),(W,H)); near=1-ss(z,.85+.5*p,1.25+.6*p); near=cv2.GaussianBlur(cv2.medianBlur((near*255).astype(np.uint8),13).astype(np.float32)/255,(0,0),1.3)*ss(p,.0,.12)*(1-ss(p,.88,1.)); w=np.ones((H,W),np.float32)
    if p<=0: return still('match',T)
    if p>=1: return still('set',T)
    dy=960*ease(min(1,p*1.12)); m=page('match',fo,dy=dy) if dy<H else None
    top=HD+dy
    if m is not None: o=over(o,m,ss(yy,top-34,top)*(1-near))
    d2=-820*(1-ease(np.clip((p-.16)/.84,0,1))); bot=H+d2+70*ss(p,.75,.97); o=over(o,page('set',fo,dy=d2),(1-ss(yy,bot-60,bot))*(1-near*(1-ss(p,.7,.95)))*ss(p,.2,.4)); return head(o,p>.5)
# 10 Crew > Settings: a gust. A wall of leaves crosses the window, pulls the flames over, and leaves Settings behind it.
GU=[(G2.normal(0,.16),G2.uniform(-.05,1.08),G2.uniform(70,270)*(1.0 if G2.random()<.8 else 1.7),G2.integers(0,95),G2.uniform(-3,3),bool(G2.random()<.5),G2.uniform(0,6.28),G2.uniform(.55,1.1)) for _ in range(120)]; GU.sort(key=lambda a:a[2])
def crew_set(p,T):
    F=.05*np.sin(yy/H*7+1)+.03*np.sin(yy/H*17+p*9); fr=-.42+2.06*ss(p*.94+.03,0,1); m=1-ss(xx/W+F,fr-.10,fr+.10); fo=0
    if m.min()<1: a=place('crew',T,(0,0,0,-1.5*ease(p),0),lean=.55*ss(p,.02,.3)); o1=over(a,page('crew',a),1.) if False else over(a,page('crew',a),np.ones((H,W),np.float32))
    if m.max()>0: b=place('set',T,(-.12*(1-ease(p)),0,0,-1.5*(1-ease(p)),0)); o2=over(b,page('set',b),np.ones((H,W),np.float32))
    M=m[...,None]; o=o1 if m.max()<=0 else o2 if m.min()>=1 else o1*(1-M)+o2*M; L=np.zeros((H,W,4),np.float32)
    if 0<p<1:
        for dx,y,sz,f0,ro,fl,ph,br in GU:
            x=fr+dx; 
            if not -.22<x<1.22: continue
            S=warp(sprite((f0+p*70)%path.NLEAF),x*W,(y+.05*math.sin(ph+p*8)-.06*(x-.5)+.10*(x-.5)**2)*H,sz,ro+p*3,fl); S[...,:3]*=br*.72; L=L*(1-S[...,3:])+S
        L=cv2.blur(cv2.blur(L,(25,1)),(13,1)); o=o*(1-L[...,3:])+L[...,:3]
    return head(o,fr>.80)
D=dict(lib_game=(1.25,.85),game_match=(1.35,.9),lib_crew=(1.5,1.05),game_crew=(1.6,0),match_crew=(1.6,0),crew_match=(1.6,0),game_set=(1.2,.9),match_set=(1.45,1.0),crew_set=(1.3,1.0))
F=60; H0,H1,H2=.8,1.3,.6
def seq(n): a,b=D[n]; return [('a',H0),('f',a),('b',H1 if b else 1.5)]+([('r',b),('a',H2)] if b else [])
def total(n): return sum(int(round(d*F)) for _,d in seq(n))
_S={}
def frame(n,i):
    A,B=n.split('_'); a=0; T=(i/F)%8
    for k,d in seq(n):
        m=int(round(d*F))
        if i<a+m: break
        a+=m
    if k in'ab':
        j=(i//4*4); T=(j/F)%8; key=(n,j); 
        if key not in _S: _S.clear(); _S[key]=still(A if k=='a' else B,T)
        o=_S[key]
    else: p=(i-a+.5)/m; o=globals()[n](p if k=='f' else 1-p,T)
    return np.vstack([TB,(np.clip(o,0,1)*255+.5).astype(np.uint8)])
if __name__=='__main__':
    if sys.argv[1]=='sheet':
        R=[]
        for a in sys.argv[4:]:
            n,f=a.split(':')
            for v in f.split(','):
                A,B=n.split('_'); o=still(v,1.) if v in UI else globals()[n](float(v),1+float(v)); R.append(cv2.resize((np.clip(o,0,1)*255).astype(np.uint8),(514,374),interpolation=cv2.INTER_AREA))
        c=int(sys.argv[3]); R+=[R[0]*0]*(-len(R)%c); cv2.imwrite(sys.argv[2],np.vstack([np.hstack(R[i:i+c]) for i in range(0,len(R),c)]))
    else:
        n=sys.argv[2]; a,s=map(int,sys.argv[3].split('/')); os.makedirs(f'pg/{n}',exist_ok=True); N=total(n); lo,hi=N*a//s,N*(a+1)//s
        kind=[k for k,d in seq(n) for _ in range(int(round(d*F)))]
        for i in range(lo,hi):
          if os.environ.get('HOLDS') and kind[i] in 'fr': continue
          cv2.imwrite(f'pg/{n}/{i:04d}.jpg',frame(n,i),[1,96])
