# The ten page changes under water.  moves.py sheet <out> <name> | run <name> <part>/<parts>
import os,sys,math,glob,numpy as np,cv2; cv2.setNumThreads(1)
W,H=1600,900; S=H/749; ss=lambda x,a,b:(lambda t:t*t*(3-2*t))(np.clip((x-a)/(b-a),0,1)); PY,PX=np.mgrid[0:H,0:W].astype(np.float32); xx,yy=PX/S,PY/S   # xx, yy: in the draft's points, so its sizes stay right
FPS=60; X,Y=PX/W,PY/H; HAVE=lambda k:len(glob.glob(f'fo/{k}/???.jpg')) if os.path.isdir(f'fo/{k}') else 0
_c={}
def fo(k,T):       # the finished water, 30 pictures a second, 10 seconds that repeat
    i=int(T*30+1e-6)%300
    if (k,i) not in _c:
        if len(_c)>8: _c.pop(next(iter(_c)))
        _c[k,i]=cv2.imread(f'fohq/{k}/{i:03d}.jpg').astype(np.float32)/255
    return _c[k,i]
NIGHT=np.array([0x1c,0x14,0x03],np.float32)/255; GY=np.interp((np.arange(H)+.5)/H,[0,.45,1],[.50,.58,.88]).astype(np.float32)[:,None,None]
def veil(o): s_=cv2.resize(cv2.resize(o,(W//16,H//16),interpolation=cv2.INTER_AREA),(W,H),interpolation=cv2.INTER_LINEAR); return (o*.55+s_*.45)*(1-GY)+NIGHT*GY       # what the app lays under a page
MODE='T'; LOG={}; ROLE={}; OFF=[0.]
def streak(r,v):        # even, stepless motion blur
    for q,ax in((abs(v[0])*S,1),(abs(v[1])*S,0)):
        n=int(q)|1
        if n>1: r=cv2.blur(r,(n,1) if ax else (1,n)); m=max(1,n//2)|1; r=cv2.blur(r,(m,1) if ax else (1,m))
    return r
def shot(k,T,s=1.,dx=0.,dy=0.,v=(0,0),vs=0.,al=1.,n=5):    # the place with its page on top, moved like a camera; v, vs = speed for motion blur
    LOG[ROLE[k]]=[round(float(q),5) for q in(s,.5,.5,dx*S/W,(dy*S+OFF[0])/H)]
    if MODE!='T': return np.full((H,W,3),.3*al if ROLE[k]==MODE else 0,np.float32)
    o=fo(k,T); o=o*(1-al)+veil(o)*al if al<1 else veil(o); dx,dy,v=dx*S,dy*S,(v[0]*S,v[1]*S)
    if s==1 and not(dx or dy or vs or any(v)): return o
    if abs(v[0])+abs(v[1])+abs(vs)*400<1.2: n=1
    if not vs: r=cv2.warpAffine(o,np.array([[s,0,W/2-s*W/2+dx],[0,s,H/2-s*H/2+dy]],np.float32),(W,H),flags=cv2.INTER_LINEAR,borderMode=cv2.BORDER_REFLECT); return streak(r,(v[0]/S,v[1]/S))
    n=max(n,int((abs(v[0])+abs(v[1]))/2.5)+1); r=0
    for j in range(n): q=(j+.5)/n-.5; z=s*(1+vs*q); M=np.array([[z,0,W/2-z*W/2+dx+v[0]*q],[0,z,H/2-z*H/2+dy+v[1]*q]],np.float32); r=r+cv2.warpAffine(o,M,(W,H),flags=cv2.INTER_LINEAR,borderMode=cv2.BORDER_REFLECT)
    return r/n
e3=lambda k:ss(k,0,1); mixm=lambda a,b,m:a*(1-m[...,None])+b*m[...,None]; hump=lambda k,a,b,c,d:float(ss(k,a,b)*(1-ss(k,c,d)))
G=np.random.default_rng(12)
def tile(s): a=cv2.GaussianBlur(np.tile(G.normal(size=(256,256)),(3,3)),(0,0),s)[256:512,256:512]; return (a/a.std()).astype(np.float32)
Na,Nb,Nc=tile(22),tile(9),tile(3.5); nz=lambda n,x,y:cv2.remap(n,np.broadcast_to(x%256,(H,W)).astype(np.float32),np.broadcast_to(y%256,(H,W)).astype(np.float32),cv2.INTER_LINEAR,borderMode=cv2.BORDER_WRAP)
def cloud(T,vx=0,vy=0,s=1.): x,y=xx*.30*s+vx*T,yy*.30*s+vy*T; return .60*nz(Na,x,y)+.34*nz(Nb,x*1.3+40,y*1.3+vy*T*.4)+.16*nz(Nc,x*1.7+90,y*1.7+vy*T*.7)
# --- a glassy bubble picture ---
_q=np.linspace(-1,1,192); _x,_y=np.meshgrid(_q,_q); _r=np.hypot(_x,_y); _e=(1-ss(_r,.955,.99)); _rim=ss(_r,.55,.97)**2.2*_e; _hl=np.exp(-(((_x+.42)/.17)**2+((_y+.48)/.11)**2))+.45*np.exp(-(((_x-.45)/.20)**2+((_y-.55)/.08)**2)); BA=np.clip(_rim*.62*(1-.35*_y)+_hl*.95+.05*_e,0,1)*_e
BUB=np.dstack([BA*.98,BA*.96,BA*(.80+.15*_hl.clip(0,1)),BA]).astype(np.float32); BM=[cv2.resize(BUB,None,fx=.5**i,fy=.5**i,interpolation=cv2.INTER_AREA) if i else BUB for i in range(5)]
def stamp(o,sp,cx,cy,w,flip=False,rot=0.,al=1.,sy=1.):       # sp premultiplied BGRA
    s=w/sp.shape[1]; c,n=math.cos(rot)*s,math.sin(rot)*s; fl=-1 if flip else 1; h0,w0=sp.shape[:2]; R=int(max(w,w*h0/w0)*.75)+2; x0,y0,x1,y1=max(0,int(cx)-R),max(0,int(cy)-R),min(W,int(cx)+R),min(H,int(cy)+R)
    if x1<=x0 or y1<=y0: return
    M=np.array([[c*fl,-n*sy,cx-x0-(c*fl*w0/2-n*sy*h0/2)],[n*fl,c*sy,cy-y0-(n*fl*w0/2+c*sy*h0/2)]],np.float32); l=cv2.warpAffine(sp,M,(x1-x0,y1-y0),flags=cv2.INTER_LINEAR)*al; p=o[y0:y1,x0:x1]; p[:]=p*(1-l[...,3:])+l[...,:3]
def stampA(o,sp,cx,cy,w,flip,rot): stamp4(o,sp,cx,cy,w,flip,rot)
def stamp4(o,sp,cx,cy,w,flip,rot):
    s=w/sp.shape[1]; c,n=math.cos(rot)*s,math.sin(rot)*s; fl=-1 if flip else 1; h0,w0=sp.shape[:2]; R=int(w*.75)+2; x0,y0,x1,y1=max(0,int(cx)-R),max(0,int(cy)-R),min(W,int(cx)+R),min(H,int(cy)+R)
    if x1<=x0 or y1<=y0: return
    M=np.array([[c*fl,-n,cx-x0-(c*fl*w0/2-n*h0/2)],[n*fl,c,cy-y0-(n*fl*w0/2+c*h0/2)]],np.float32); l=cv2.warpAffine(sp,M,(x1-x0,y1-y0),flags=cv2.INTER_LINEAR); p=o[y0:y1,x0:x1]; p[:]=p*(1-l[...,3:])+l
def bub(o,cx,cy,r,al=1.,wob=0.): stamp(o,BM[int(np.clip(math.log2(max(1,192/max(2*r,1))),0,4))],cx,cy,2*r,al=al,sy=1-.08*wob)
RB=G.uniform(size=(340,6))
# 1 Library <> Settings: a rush of bubbles from below
def lib_set(k,T,a,b,bk):
    fr=1.32-1.72*k; w=.085*cloud(T,0,150)+.02*np.sin(X*17+T*9); d=Y+w-fr; m=ss(d,-.05,.05); A,B=shot(a,T,dy=-26*e3(k/.7)),shot(b,T,dy=30*(1-e3((k-.3)/.7))); o=mixm(A,B,m)
    f=np.exp(-(np.clip(d,-1,0)/.10)**2)*(d<=0)+np.exp(-(np.clip(d,0,2)/.26)**2)*(d>0); ou=float(ss(k,0,.10)*(1-ss(k,.80,.99))); f=f*ou*np.clip(.80+.35*cloud(T,12,230,2.2),.15,1.15); f=np.clip(f,0,1)[...,None]; o=o*(1-f*.93)+f*.93*np.array([.86,.80,.58],np.float32)*(.72+.22*cloud(T,0,190,1.3)[...,None].clip(-1,1.2))
    for q in RB: 
        r=S*(5+62*q[2]**4+8*q[3]); y=fr+(q[1]**1.5*1.0-.16)-.32*(q[2]**4)*(k-.4); 
        if -.2<y<1.2: bub(o,(q[0]*1.1-.05)*W+10*math.sin(T*9+q[4]*6),y*H,r,min(1,.55+.5*q[5])*ou*float(1-ss(y-fr,.55,.85)),math.sin(T*23+q[4]*9))
    return o,k>.52
# 2 Library <> Game: dive down to the reef through a silver shoal
def spr(k):
    L=[]
    for p in sorted(glob.glob(f'sp2/{k}/*.png')): a=cv2.imread(p,-1).astype(np.float32)/65535; a[...,:3]*=a[...,3:]; L.append(a)
    return L
SH=spr('shoal'); RF=G.uniform(size=(420,6)); RF=RF[np.argsort(RF[:,2])]
def lib_game(k,T,a,b,bk):
    fr=-.42+1.84*k; sg=-1 if bk else 1; Xs=X if sg>0 else 1-X; d=fr-Xs+.05*cloud(T,60*sg,0); m=ss(d,-.035,.035); z=1 if not bk else -1; u=e3(k); A=shot(a,T,1+.16*u,dy=-60*z*u,v=(0,-60*z*5*k*(1-k)/9),vs=.012); B=shot(b,T,1+.14*(1-u),dy=52*z*(1-u),v=(0,-52*z*5*k*(1-k)/9),vs=-.012); o=mixm(A,B,m)
    f=(np.exp(-(d/.145)**2)*.93)[...,None]; o=o*(1-f)+f*np.array([.30,.24,.10],np.float32)*(.8+.3*cloud(T,200*sg,0,1.6)[...,None])
    for lo,hi,bl,wet in((0,.45,5,.62),(.45,.8,9,.34),(.8,1.01,19,.0)):       # three depths: far ones sink into the water colour, near ones streak
        L=np.zeros((H,W,4),np.float32)
        for q in RF:
            z_=q[2]
            if not lo<=z_<hi: continue
            w=S*(46+260*z_**2.4); x=fr+(q[0]-.5+(q[3]-.5))*.44*(1.05-.3*z_)+.14*(z_-.5)*(k-.5); y=q[1]*1.25-.12+.018*math.sin(T*7+q[4]*6); g=(.42+.62*q[5]**1.4)*(1.15-.45*y)
            if -.3<x<1.3: stampA(L,SH[int((T*3.2*(1+q[5])+q[4])*8)%8]*np.array([.98*g,.90*g,.70*g,1],np.float32),(x if sg>0 else 1-x)*W,y*H,w,sg>0,sg*(.10*math.sin(T*5+q[4]*6)+.10*(q[3]-.5)))
        L=cv2.blur(L,(int(bl*S)|1,1)); al=L[...,3:]; o=o*(1-al)+L[...,:3]*(1-wet)+al*wet*np.array([.34,.27,.08],np.float32)
    return o,k>.52
# 3 Game <> Match: the light goes, the wreck comes out of the blue
def game_match(k,T,a,b,bk):
    c=cloud(T,18,-10); g=hump(k,.0,.44,.50,1.); u=e3(k); cl=np.array([.125,.072,.012],np.float32)*(1.05+.20*c[...,None]); da=ss(k*1.75+.24*c-.55*np.abs(Y-.55),.10,.80); db=1-ss((k-.36)*1.65+.20*c-.25*np.abs(X-.5),.05,.85)
    if k<.47: o=shot(a,T,1+.20*u,vs=.02,al=float(1-ss(k,.05,.38))); f=da[...,None]
    else: o=shot(b,T,1+.12*(1-u),vs=-.01,al=float(ss(k,.60,.95))); f=db[...,None]
    f=np.maximum(f,float(ss(k,.36,.46)*(1-ss(k,.48,.78)))); return o*(1-f)+cl*f,k>.47
# 4 Library <> Crew: one long fall, from sunlight to the glow at the bottom
SK=G.uniform(size=(150,5))
def lib_crew(k,T,a,b,bk):
    p=float(ss(k,0,1)); p=p*.55+.45*(1/(1+math.exp(-9*(k-.5)))-1/(1+math.exp(4.5)))/(1-2/(1+math.exp(4.5))); vel=6*k*(1-k)*2.0; LN=3.1; 
    if bk: a,b,p=b,a,1-p
    top=-p*LN*H; v=(0,vel*70)      # a strip: A, then deep water, then B
    y=(PY-top)/H; q=np.clip((y-.9)/(LN-.9),0,1); c0,c1,c2=[np.array(c,np.float32) for c in((.46,.40,.12),(.17,.085,.012),(.035,.016,.006))]; w=np.where(q<.45,q/.45,1.)[...,None]; w2=np.clip((q-.45)/.55,0,1)[...,None]; o=c0*(1-w)+c1*w; o=o*(1-w2)+c2*w2; o=o*(1+.10*cloud(0,0,0)[...,None]*0+.05*nz(Na,xx*.25,yy*0+30)[...,None])
    if top>-H*1.05: OFF[0]=top; I=shot(a,T,v=v,dy=0); OFF[0]=0; fa=min(1,-top/(.35*H)); ed=1-ss(y,.985-.365*fa,1.); M=np.array([[1,0,0],[0,1,top]],np.float32); I=cv2.warpAffine(I,M,(W,H),borderMode=cv2.BORDER_REPLICATE); o=mixm(o,I,ed)
    t2=top+LN*H
    if t2<H*1.05: OFF[0]=t2; I=shot(b,T,v=v); OFF[0]=0; I=cv2.warpAffine(I,np.array([[1,0,0],[0,1,t2]],np.float32),(W,H),borderMode=cv2.BORDER_REPLICATE); o=mixm(o,I,ss(y-LN,-.02,.004+.356*min(1,max(0,t2)/(.35*H))))
    L=np.zeros((H,W),np.float32); s=min(1,vel/1.1)
    for r in SK: z=.5+1.9*r[2]; yy0=((r[1]*1.4-p*LN*z)%1.4-.2)*H; ln=vel*46*z*S; x=(r[0]-.5)*1.1*W*(.7+.4*z)+W/2; cv2.line(L,(int(x*8),int((yy0-ln)*8)),(int(x*8),int((yy0+ln)*8)),float(.55*r[3]*s),1 if z<1.3 else 2,cv2.LINE_AA,3)
    o=o+cv2.GaussianBlur(L,(0,0),.9)[...,None]*np.array([.75,.70,.45],np.float32)*.55; return o,(p>.5)
# 5 Game <> Crew: a huge jellyfish rises right past you
RC=G.uniform(size=(60,4))
ST=[tuple(q) for q in np.random.default_rng(4).uniform(size=(150,6))]
def game_crew(k,T,a,b,bk):
    pu=math.sin(T*3.4); bell=2.13-2.62*k; rx,ry=.80+.012*pu,1.06-.02*pu; q=(X-.5)/rx; bow=np.sqrt(np.clip(1-q*q,0,1)); rim=bell+.085*bow-.085+.012*np.abs(np.sin(q*19+.3*math.sin(T*2)))      # the hem curves and is scalloped
    v=np.clip((rim-Y)/ry,0,9); rr=np.sqrt(q*q+v*v); ed=(1-ss(rr,.93,1.0)); hem=ss(rim-Y,-.004,.012); f=ed*hem; u=e3(k); m=ss(Y-(rim-.10),-.05,.05)*(1. if bell<1.25 else 0.); o=mixm(shot(a,T,1+.05*u,dy=-20*u),shot(b,T,1+.05*(1-u),dy=20*(1-u)),m)
    an=np.arctan2(q,v+.05); wv=.30*nz(Na,xx*.3,yy*.3-T*20); sn=np.sin(an*17+wv); rib=(ss(sn,.10-.35*np.clip(rr,0,1),1.05)*ss(rr,.22,.55)*(1-.6*ss(rim-Y,.05,.0))); fb=.5+.5*np.sin(an*96+2.2*wv+3*nz(Nb,xx*.25,yy*.12)*.5); hz=np.exp(-((rim-Y)/.030)**2); gl=ss(rr,.55,.98)
    cl=np.array([.085,.155,.235],np.float32)*(.55+.40*(1-np.clip(v,0,1))+.10*fb*ss(rr,.2,.7))[...,None]+np.array([.20,.31,.40],np.float32)*(gl**1.6*.62+.42*hz)[...,None]+np.array([.008,.018,.028],np.float32)*cloud(T*.2,0,20,.7)[...,None]
    cl=cl*(1-.62*rib[...,None])+np.array([.030,.052,.120],np.float32)*.62*rib[...,None]; bg=cv2.resize(cv2.GaussianBlur(cv2.resize(o.astype(np.float32),(W//8,H//8),interpolation=cv2.INTER_AREA),(0,0),5),(W,H)); cl=cl*.86+bg*(.24 if MODE=='T' else 0)*(1-gl[...,None]); cl=cl+np.array([.10,.15,.19],np.float32)*(np.exp(-((rr-.30-.05*np.sin(an*4))/.085)**2)*.55)[...,None]       # the four-leaf glow in the middle of the bell
    ou=(np.exp(-(np.clip(rr-1,0,9)/.09)**2)*hem*(1-ed))[...,None]; o=o*(1-.5*ou)+np.array([.24,.34,.44],np.float32)*ou*.45
    if bell<1.12 and bell>-1.1:      # soft strands trailing from the hem
        L=np.zeros((H//2,W//2),np.float32); hq=lambda x:bell+.085*math.sqrt(max(0,1-((x-.5)/rx)**2))-.085
        for i,(x,l,w,p,g_,c_) in enumerate(ST):
            x0=-.12+1.24*x; ln=.22+.62*l**2; t=np.linspace(0,1,22); px=x0+(.030*np.sin(t*7+p*6-T*5)*t+.018*np.sin(t*15+g_*9-T*7)*t); py=hq(x0)-.02+ln*t
            for j in range(21): cv2.line(L,(int(px[j]*W*4),int(py[j]*H*4)),(int(px[j+1]*W*4),int(py[j+1]*H*4)),float((.30+.45*g_)*(1-t[j])**1.3),max(1,int(round(S*(1+4.5*w**3)*(1-.7*t[j])))),cv2.LINE_AA,3)
        L=cv2.resize(cv2.GaussianBlur(L,(0,0),1.5*S)*.9+cv2.GaussianBlur(L,(0,0),7*S)*.7,(W,H)); veil=np.exp(-np.clip(Y-rim,0,9)/.15)*(Y>rim-.02)*(.62+.10*nz(Nb,xx*.8,(yy-bell*749)*.12)); A_=np.clip(L*.9+veil*.62,0,.92)[...,None]; o=o*(1-A_)+np.array([.15,.25,.40],np.float32)*A_*(.72+.3*L[...,None])
    f=(f*.99)[...,None]; o=o*(1-f)+cl*f
    for r in RC: y=bell+.35+r[1]*1.1; cv2.circle(o,(int(r[0]*W*8),int(y*H*8)),int((1+2.2*r[2])*8*S),(.62,.62,.58),-1,cv2.LINE_AA,3) if 0<y<1 and r[3]>.4 and k<.97 else 0
    return o,k>.58
def cover(o,al,cl): al=np.clip(al,0,1)[...,None]; return o*(1-al)+cl*al
# 6 Match > Crew: the seabed kicks up, then glows
def match_crew(k,T,a,b,bk):
    c=cloud(T,26,70); h=1.08-3.2*k; up=ss(Y+.20*c-h,-.10,.22); cr=ss(k*2.3-1.22+.24*c+.30*(np.hypot(X-.23,(Y-.72)*.8)*-1+.5),0,.62); u=e3(k); o=shot(a,T,1+.06*u) if k<.5 else shot(b,T,1+.10*(1-u)); w=float(ss(k,.32,.66)); g=np.exp(-((X-.23)**2/.10+(Y-.78)**2/.13))[...,None]
    cl=np.array([.135,.125,.095],np.float32)*(1-w)+w*(np.array([.030,.028,.040],np.float32)+g*np.array([.02,.17,.62],np.float32)); cl=cl*(1+.42*c[...,None]); return cover(o,(up if k<.5 else np.minimum(up,1-cr))*.995,cl.clip(0,1)),k>.5
# 7 Crew > Match: vent smoke rolls over you and thins out over the wreck
def crew_match(k,T,a,b,bk):
    c=cloud(T,10,85); r=np.hypot((X-.25)*1.25,(Y-.62)); up=ss(k*3.4-r+.22*c,.02,.34); cr=ss((k-.50)*2.5+.26*c+.25*(Y-.5),.0,.75)*float(ss(k,.50,.66)); u=e3(k); o=shot(a,T,1+.05*u) if k<.5 else shot(b,T,1+.08*(1-u)); rim=np.exp(-((k*3.4-r+.22*c-.24)/.20)**2)[...,None]*float(1-ss(k,.25,.5)); w=float(ss(k,.35,.7)); cl=(np.array([.038,.032,.034],np.float32)*(1-w)+np.array([.105,.066,.022],np.float32)*w)*(1+.45*c[...,None])+rim*np.array([.02,.10,.32],np.float32)*(.75+.35*c[...,None]); return cover(o,np.minimum(up,1-cr if k>=.5 else 1.)*.995,cl.clip(0,1)),k>.5
# 8 Game <> Settings: swim up into the sunbeams
def game_set(k,T,a,b,bk):
    u=e3(k); z=-1 if bk else 1; g=hump(k,.05,.46,.52,.97); x=X-.5+.42*(Y+.35)*(X-.5)*0; an=np.arctan2(X-.56,Y+.42); ra=.5+.5*np.sin(an*23+T*1.6+.8*np.sin(an*9-T)); ra=ra*(.55+.45*np.sin(an*41-T*2.1)); m=float(ss(k,.40,.58)); A=shot(a,T,1+.13*u,dy=95*z*u,v=(0,z*95*6*k*(1-k)/9)) if m<1 else 0; B=shot(b,T,1+.13*(1-u),dy=-80*z*(1-u),v=(0,z*80*6*k*(1-k)/9)) if m>0 else 0; o=A*(1-m)+B*m
    L=np.clip(g*(1.12-.62*Y)+g*.55*ra*(1.15-Y)-.12*(1-g),0,1)[...,None]; cl=np.array([.80,.74,.42],np.float32)*(1-.30*Y[...,None])+.10*ra[...,None]; return o*(1-L*.97)+cl*L*.97,k>.49
# 9 Match <> Settings: one giant bubble, with the next page inside it
def match_set(k,T,a,b,bk):
    q=e3(k)**1.0; q=.35*k+.65*q; cx,cy=.5*W+14*S*math.sin(T*5),H*(1.18-.68*min(1,q*1.35)); R=W*(.06+.95*q**1.55); wb=1+.018*np.sin(3*np.arctan2(PY-cy,PX-cx)+T*11)*(1-q); r=np.hypot(PX-cx,PY-cy)/(R*wb); A,B=shot(a,T),shot(b,T,1+.10*(1-q)); s=np.where(r<1,(.55+.45*r**5),1.); bx,by=cx+(PX-cx)*(1+.55*np.clip(r,0,1)**6),cy+(PY-cy)*(1+.55*np.clip(r,0,1)**6); f=float(ss(k,.78,1.)); bx,by=bx*(1-f)+PX*f,by*(1-f)+PY*f; B=cv2.remap(B,bx.astype(np.float32),by.astype(np.float32),cv2.INTER_LINEAR,borderMode=cv2.BORDER_REFLECT)
    m=1-ss(r,1-2.2/R,1+1.2/R); o=mixm(A,B,m); rim=(ss(r,.72,.995)**3*m*(1-f))[...,None]; o=o*(1-.35*rim)+rim*np.array([.92,.86,.62],np.float32)*(.62-.30*((PY-cy)/R)[...,None].clip(-1,1)); hl=np.exp(-((((PX-cx)/R+.45)/.16)**2+(((PY-cy)/R+.55)/.09)**2))[...,None]*(1-f)*.75; o=o*(1-hl)+hl
    for i,v in enumerate(RB[:46]): y=1.25-1.9*k*(.7+.8*v[1])+.5*v[2]; bub(o,(v[0])*W+9*S*math.sin(T*8+v[4]*6),y*H,S*(3+15*v[3]**2),.85,math.sin(T*20+i)) if -.1<y<1.1 else 0
    return o,k>.6
# 10 Crew <> Settings: a manta ray glides right over you
def manta(cx,fl,sg):        # seen from above, wings beating; every pixel gets its place on the body: t = along the wings, u = tail edge 0 .. nose edge 1
    hf=H*.80*(1-.07*fl); t=(PY-H*.5)/hf; w=np.abs(t); xs=(PX-cx)*sg/W
    le=.30*(1-np.clip(w,0,1)**1.35)-.13*np.clip(w,0,1)**2.2+.02*fl*np.sin(w*3)+.035*np.exp(-(t/.09)**2); te=-.33+.23*np.sin(np.clip(w,0,1)*1.75)**.8-.03*np.clip(w,0,1)**3+.02*fl*np.sin(w*3)-.05*np.exp(-(t/.07)**2); ch=np.maximum(le-te,1e-4); u=(xs-te)/ch
    ed=np.minimum(np.minimum(xs-te,le-xs)*W,(1-w)*hf*.6); M=ss(ed,-1.2,1.6)*(w<1)
    for s in(-1,1): q=np.clip((xs-.285)/.085,0,1); c=s*(.115-.035*q)*1.; hw=.030*(1-.55*q); f=ss(hw-np.abs(t-c),0,.006)*(xs>.25)*(1-ss(xs,.355,.37)); M=np.maximum(M,f)      # the two horns
    tl=ss(.0065*(1-np.clip((-.30-xs)/.42,0,1))+.0012-np.abs(t-.012*np.sin(xs*16+fl*2)),0,.002)*(xs<-.30)*(xs>-.72); M=np.maximum(M,tl)
    bk=np.exp(-(t/.17)**2)*np.exp(-((u-.52)/.42)**2); fold=np.exp(-((w-.55-.05*fl)/.22)**2)*(.5+.5*fl); c=np.array([.120,.066,.028],np.float32)*(.50+1.15*bk+.55*fold)[...,None]
    sh=np.exp(-((u-(.80-.55*(w-.15)/.35))/.075)**2)*ss(w,.10,.17)*(1-ss(w,.36,.47)); c=c+np.array([.40,.36,.30],np.float32)*sh[...,None]*.85       # pale shoulder marks
    rim=np.exp(-((le-xs)*W/9/S).clip(0,50))*.8+np.exp(-((xs-te)*W/7/S).clip(0,50))*.25; c=c+np.array([.42,.34,.14],np.float32)*rim[...,None]*.7
    for j in range(5): c=c*(1-.35*(np.exp(-((u-.50+.045*j)/.008)**2)*np.exp(-((w-.10)/.030)**2))[...,None])
    return M.astype(np.float32),c.astype(np.float32),((le+te)/2*W).astype(np.float32)
def crew_set(k,T,a,b,bk):
    sg=-1 if bk else 1; cx=-.44*W+2.05*W*k; cx=cx if sg>0 else W-cx; fl=math.sin(T*4.6); M,c,mid=manta(cx,fl,sg); d=(cx+sg*mid-PX)*sg/W; m=ss(d,-.012,.012); u=e3(k); o=mixm(shot(a,T,1+.05*u),shot(b,T,1+.06*(1-u)),m); sh=cv2.GaussianBlur(np.roll(M,(int(28*S),int(-sg*46*S)),(0,1)),(0,0),26*S)[...,None]; o=o*(1-.40*sh)
    c=c+np.array([.05,.045,.02],np.float32)*np.clip(nz(Nb,(PX-cx)/S*.5+T*60,yy*.5),-.6,2)[...,None]*.35; L=cv2.blur(np.dstack([c*M[...,None],M]).astype(np.float32),(17,1)); return o*(1-L[...,3:])+L[...,:3],(k>.5)
MV=dict(lib_set=(lib_set,1.25,1.15),lib_game=(lib_game,1.35,1.25),game_match=(game_match,1.5,1.3),lib_crew=(lib_crew,1.7,1.5),game_crew=(game_crew,1.6,1.5),match_crew=(match_crew,1.6,0),crew_match=(crew_match,1.6,0),game_set=(game_set,1.3,1.2),match_set=(match_set,1.35,1.25),crew_set=(crew_set,1.35,1.25))
import json
if __name__=='__main__':       # movesapp.py <move> <f|r> <part>/<parts> [i,i]  -> mvapp/<move>_<f|r>/NNN.jpg, NNN_m.png, NNN.json (like the forest's movedump.py)
    n,w,part=sys.argv[1:4]; back=w=='r'; f,d,bd=MV[n]; d=bd if back else d; N=round(d*60); a,b=n.split('_'); p,q=(b,a) if back else (a,b); ROLE.update({p:'A',q:'B'}); D=f'mvapp/{n}_{w}'; os.makedirs(D,exist_ok=True); lo,st=map(int,part.split('/'))
    for i in ([int(x) for x in sys.argv[4].split(',')] if len(sys.argv)>4 else range(lo,N,st)):
        g=f'{D}/{i:03d}'
        if os.path.exists(g+'.json'): continue
        t=(i+.5)/N; T=((t-1)*d)%10; R={}
        for MODE in 'T0AB':
            if MODE=='T': LOG.clear()
            R[MODE]=np.asarray(f(t,T,p,q,back)[0],np.float32)
            if MODE=='T': L=dict(LOG)
        ma,mb=[np.clip((R[k]-R['0']).mean(-1)/.3,0,1) for k in 'AB']
        cv2.imwrite(g+'.jpg',(np.clip(R['T'],0,1)*255+.5).astype(np.uint8),[1,97]); cv2.imwrite(g+'_m.png',np.hstack([(cv2.resize(x,(800,450),interpolation=cv2.INTER_AREA)*255+.5).astype(np.uint8) for x in(ma,mb)])); json.dump(dict(p=t,old=L.get('A'),new=L.get('B'),a=float(ma.mean()),b=float(mb.mean())),open(g+'.json','w'))
    print('done',n,w,flush=True)
