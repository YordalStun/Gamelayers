# The whole Recommended route as one clip: welcome -> walk -> each screen -> the glade.   film.py plan | film.py part <a> <n> | film.py at <t>...
import os,sys,json,math; D0=os.path.dirname(os.path.abspath(__file__))+'/'; A=sys.argv[1:]
FPS=30; P0=8.0      # the click on Recommended
STOP=[0.0000,4.0158,8.0315,11.9971,15.9124,19.7776]; IDX=[0,80,160,239,317,394]; LEG=[3.3,3.0,3.0,3.0,3.4]; HOLD=[7.2,4.2,3.6,5.2,3.6]      # walking time and how long each screen stays
SEG=[]; t=P0
for i in range(5): SEG.append((t,t+LEG[i],t+LEG[i]+HOLD[i])); t+=LEG[i]+HOLD[i]
END=t; N=int(round(END*FPS))
def ease(x): x=min(1.,max(0.,x)); return x*x*x*(x*(6*x-15)+10)
def ez(i,x): return ease(x) if i else ease(.13+.87*x)/1.-ease(.13)*(1-x)**3      # the first one starts with the push through the logo
def where(t):      # how far along the path we are
    for i,(a,b,c) in enumerate(SEG):
        if t<a: return STOP[i]
        if t<b: return STOP[i]+(STOP[i+1]-STOP[i])*ez(i,(t-a)/(b-a))
        if t<c: return STOP[i+1]
    return STOP[-1]
# what's on the panel: (stop, name, options) at time t
RUN0=SEG[0][1]+1.9; RUN1=SEG[0][2]-.55
def panel(i,t):
    a,b,c=SEG[i]; hot=lambda s,e:round(min(1,max(0,(t-s)/.18))*4)/4; down=lambda e:1 if e-.1<t<e+.1 else 0
    if i==0:
        if t<RUN0: return 'ask',dict(hot=hot(RUN0-.45,0),down=down(RUN0-.02))
        q=min(1.,(t-RUN0)/(RUN1-RUN0)); return 'run',dict(p=round(q,3),a=round((t*360)%360/12)*12)
    if i==1: return 'res',dict(hot=hot(c-.75,0),down=down(c-.12))
    if i==2: return 'dir',dict(hot=hot(c-.75,0),down=down(c-.12))
    if i==3:
        k=min(1,max(0,(t-b-1.0)/1.5)); k=k*k*(3-2*k); return 'spc',dict(a=int(round(100+80*k)),b=300,hot=hot(c-.75,0),down=down(c-.12))
    return 'end',dict(hot=hot(c-1.0,0),down=0)
def key(n,o): return n+'_'+'_'.join(f'{k}{v}' for k,v in sorted(o.items()))
if A and A[0]=='plan':
    S={}
    for i in range(5):
        for f in range(int(SEG[i][0]*FPS),int(SEG[i][2]*FPS)+12): n,o=panel(i,f/FPS); S[key(n,o)]=[n,o]
    json.dump(S,open(D0+'plan.json','w')); print('length',round(END,1),'s,',N,'frames,',len(S),'panel pictures'); sys.exit()

os.environ['NUMBA_NUM_THREADS']='1'; import importlib.util as iu, walkc as wc, numpy as np, cv2, fx, cam; from walkc import S,OW,OH
sp=iu.spec_from_file_location('opn',D0+'open.py'); op=iu.module_from_spec(sp); sp.loader.exec_module(op); G2=D0+'g2/'; os.makedirs(G2,exist_ok=True); cv2.setNumThreads(1)
yy,xx=np.mgrid[0:OH,0:OW].astype(np.float32); _H={}
def still(i):      # the finished picture for a stop, full draft size, with its leaves marked
    if i not in _H:
        e=fx.load(D0+f'w2/{IDX[i]:03d}.exr'); m=e['Mist.Z']; z=(np.clip(m if m.ndim==2 else m[...,0],1e-4,1)**2*80).astype(np.float32); c=e['Combined'][...,:3].astype(np.float32); l=c.mean(-1)
        g=np.clip((c[...,1]-np.maximum(c[...,0]*.98,c[...,2]*1.15))/(l+.01),0,1); lf=op.wide(S((g-.03)/.12)*(z<14)*np.clip(op.FP*.040/np.maximum(z,1.6),0,19))*.06
        p,r,U,f=cam.basis(wc.Q[IDX[i],:5]); L=cam.LENS*16/9*OH; V=(f+((xx+.5-OW/2)/L)[...,None]*r+((OH/2-yy-.5)/L)[...,None]*U); V/=np.linalg.norm(V,axis=-1,keepdims=True); P=fx.P; ct=wc.misted(np.minimum(c,12.),m if m.ndim==2 else m[...,0]); T=ct[...,3:]; z=np.clip(-np.log(np.clip(T[...,0],1e-4,1))/P['k'],.05,80).astype(np.float32); cs=np.clip(V@cam.SUN,0,1)[...,None]; A=np.array(P['amb'])*(1+.6*cs**2)+np.array(P['glow'])*(.10*cs**5+.30*cs**22)
        _H.clear(); _H[i]=((ct[...,:3]+A*(1-T)).astype(np.float32),z,(p,r,U,f),lf.astype(np.float32))
    return _H[i]
def beams(i,k):
    f=G2+f'{i}_{k}.npy'
    if not os.path.exists(f):
        _,z,(p,r,U,ff),_l=still(i); g=fx.march(z,p,r,U,ff,cam.LENS*(16/9)/(OW/OH),cam.SUN,fx.GOB,fx.SH,fx.SC['r'],fx.SC['U'],fx.SC['f'],fx.SC['p'],float(fx.SC['scale']),fx.NZ,k*.5,64,60.,fx.JIT,.25); s=OH/720; g=cv2.GaussianBlur(g,(0,0),1.3*s)*.75+cv2.GaussianBlur(g,(0,0),3.5*s)*.25; np.save(f+f'.{os.getpid()}.npy',g.astype(np.float16)); os.replace(f+f'.{os.getpid()}.npy',f)
    return np.load(f).astype(np.float32)
_V=1-S((np.arange(0,END+1,.01)-RUN0-.1)/.7)*(1-S((np.arange(0,END+1,.01)-RUN1+.1)/.7)); _TW=np.cumsum(_V)*.01      # the forest comes to rest while the PC test runs
def hold(i,t):
    t=float(np.interp(t,np.arange(len(_TW))*.01,_TW)) if i==1 else t
    c,z,b,lf=still(i); k=int(t/.5); w=float(S(t/.5-k)); g=beams(i,k)*(1-w)+beams(i,k+1)*w; x=c+np.array(fx.P['glow'],np.float32)*(g*fx.P['ray']*wc.glare(STOP[i]))[...,None]; q=2*math.pi/8
    return cv2.remap(x.astype(np.float32),xx-lf*np.sin(q*3*t+op.PH1*2+xx*.006),yy+lf*.6*np.sin(q*2*t+op.PH2+xx*.004),cv2.INTER_LINEAR,borderMode=cv2.BORDER_REFLECT)
def ground(t):      # the forest at any moment, before colouring
    for i,(a,b,c) in enumerate(SEG):
        if t<b:
            x=wc.walk(where(t-.25/FPS),where(t+.25/FPS),t); k=float(S((t-b+.4)/.4)); k=k if k>0 else float(1-S((t-a)/.25)) if i else 0.; return x*(1-k)+hold(i+1 if t>b-.4 else i,t)*k if k>0 else x
        if t<c: return hold(i+1,t)
    return hold(5,t)
_P={}
def png(n,o):
    k=key(n,o)
    if k not in _P:
        if len(_P)>6: _P.pop(next(iter(_P)))
        a=cv2.imread(D0+f'pq/{k}.png',-1).astype(np.float32)/255; a[...,:3]*=a[...,3:]; _P[k]=a
    return _P[k]
def stand(i,u):      # the panel stands in the forest, 2.1 m in front of its stop: where it is on screen from here
    p0,r0,U0,f0=cam.basis(wc.pose(STOP[i])); p,r,U,f=cam.basis(wc.pose(u)); L=cam.LENS*16/9*OH; Z=2.1; o=[]
    for x,y in((0,0),(OW,0),(OW,OH),(0,OH)):
        X=p0+(f0+(x-OW/2)/L*r0+(OH/2-y)/L*U0)*Z-p; c=X@f
        o.append((X@r/c*L+OW/2,OH/2-X@U/c*L) if c>.12 else None)
    return None if None in o else cv2.getPerspectiveTransform(np.float32([[0,0],[OW,0],[OW,OH],[0,OH]]),np.float32(o))
CUR=cv2.imread(D0+'cur.png',-1).astype(np.float32)/255; CUR[...,:3]*=CUR[...,3:]
SL=lambda v:302+676*math.log(v/10)/math.log(41.2)
MV=[(SEG[0][1]+.15,(840,690),0),(RUN0-.12,(520,560),1),(SEG[1][1]+.2,(980,700),0),(SEG[1][2]-.12,(668,634),1),(SEG[2][1]+.2,(960,690),0),(SEG[2][2]-.12,(664,634),1),(SEG[3][1]+.2,(700,470),0),(SEG[3][1]+.95,(SL(100)+2,342),1),(SEG[3][1]+2.5,(SL(180)+2,342),0),(SEG[3][2]-.15,(662,640),1),(SEG[4][1]+.6,(960,640),0),(SEG[4][2]-1.0,(668,482),1)]
def cursor(t):      # (x, y, how visible)
    on=0.
    for a,e in((SEG[0][1]+.1,RUN0+.25),(SEG[1][1]+.1,SEG[1][2]+.2),(SEG[2][1]+.1,SEG[2][2]+.2),(SEG[3][1]+.1,SEG[3][2]+.2),(SEG[4][1]+.5,END+1)): on=max(on,float(S((t-a)/.2)*(1-S((t-e)/.2))))
    if on<=0: return 0,0,0.
    if SEG[3][1]+1.0<=t<=SEG[3][1]+2.5: k=(t-SEG[3][1]-1.0)/1.5; k=k*k*(3-2*k); return SL(100+80*k)+2,342,on
    A_=[m for m in MV if m[0]<=t]; B_=[m for m in MV if m[0]>t]
    if not A_: return *B_[0][1],on
    if not B_: return *A_[-1][1],on
    a,b=A_[-1],B_[0]
    if not b[2] and b[1]!=(SL(180)+2,342): return *a[1],on
    k=float(S((t-max(a[0],b[0]-.8))/(b[0]-max(a[0],b[0]-.8)))); return a[1][0]+(b[1][0]-a[1][0])*k,a[1][1]+(b[1][1]-a[1][1])*k-26*math.sin(math.pi*k),on
def dim(cx,cy,sx,sy): return np.exp(-(((xx-cx)/sx)**2)**1.4-(((yy-cy)/sy)**2)**1.3)
DIM=dict(ask=(dim(640,400,470,330),.42),res=(dim(640,380,520,370),.46),dir=(dim(640,380,560,350),.48),spc=(dim(640,400,560,400),.52),end=(dim(640,410,520,260),.60))
def over(y,a,k): return y*(1-a[...,3:]*k)+a[...,:3]*k
def frame(t):
    if t<P0: return op.frame(t)
    if t<P0+1.9: op.BG=ground; return op.frame(t)
    x=ground(t); L=[]; u=where(t)
    for i,(a,b,c) in enumerate(SEG):      # which panels are up, how solid, and where they stand
        nx=SEG[i+1][0] if i<4 else 1e9; k=float(S((t-b+1.05)/.8)*(1-S((t-nx)/.32)))
        if k<=0: continue
        M=None if b<=t<=nx else stand(i+1,u); 
        if not(b<=t<=nx) and M is None: continue
        if i==0 and RUN0<=t<RUN0+.35: L+=[('ask',dict(hot=1.0,down=0),1-float(S((t-RUN0)/.22)),M),(*panel(0,t),float(S((t-RUN0-.08)/.25)),M)]
        else: L.append((*panel(i,min(t,c-1e-3)),k,M))
    for n,o,k,M in L: g,s=DIM['ask' if n=='run' else n]; x=x*(1-(g if M is None else cv2.warpPerspective(g,M,(OW,OH)))*s*k)[...,None]
    y=fx.grade(np.maximum(x,0)); y=y[...,::-1].astype(np.float32)
    for n,o,k,M in L:
        a=png(n,o) if key(n,o) in PLAN else png(n,dict(hot=0.0,down=0)) ; a=a if M is None else cv2.warpPerspective(a,M,(OW,OH),flags=cv2.INTER_LINEAR); y=over(y,a,k)
    cx,cy,on=cursor(t)
    if on>0: h,w=CUR.shape[:2]; X,Y=int(round(cx)),int(round(cy)); X=min(max(X,0),OW-w); Y=min(max(Y,0),OH-h); y[Y:Y+h,X:X+w]=over(y[Y:Y+h,X:X+w],CUR,on)
    y=y*(1-float(S((t-END+.5)/.5))); n=np.random.default_rng(int(t*30)).normal(0,.0035,(OH,OW,1)); return (np.clip(y+n,0,1)*255+.5).astype(np.uint8)
PLAN=json.load(open(D0+'plan.json')); os.makedirs(D0+'ff',exist_ok=True)
if A and A[0]=='at':
    F=[cv2.resize(frame(float(t)),(960,576),interpolation=cv2.INTER_AREA) for t in A[1:]]; F+=[F[-1]*0]*(len(F)%2); cv2.imwrite(D0+'t.jpg',np.vstack([np.hstack(F[i:i+2]) for i in range(0,len(F),2)]),[1,90])
elif A and A[0]=='part':
    a,n=int(A[1]),int(A[2]); lo,hi=(int(A[3]),int(A[4])) if len(A)>4 else (0,N); q=(hi-lo+n-1)//n
    for i in range(lo+a*q,min(hi,lo+(a+1)*q)):      # each part takes its own stretch, so pictures already loaded are used again
        o=D0+f'ff/{i:04d}.jpg'
        if not os.path.exists(o): cv2.imwrite(o,frame(i/FPS),[1,96])
    print('part',a,'done')
