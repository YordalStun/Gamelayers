# From the Space screen on: start with your PC? -> join a crew? -> into the hut -> join -> the main screen.     film2.py plan | <yes|no> part <a> <n> [lo hi] | <yes|no> at <t>...
import os,sys,json,math; H0=os.path.dirname(os.path.abspath(__file__))+'/'; A=sys.argv[1:]; FPS=30; WHO=A[0] if A[0] in('yes','no') else 'yes'
ss=lambda x:(lambda q:q*q*(3-2*q))(min(1.,max(0.,x))); ease=lambda x:(lambda q:q*q*q*(q*(6*q-15)+10))(min(1.,max(0.,x)))
T=dict(l1=1.3,pc=4.3,l2=8.0,crew=10.8,door=15.1,l3=16.05,code=22.9,acc=28.5,l4=34.2,inn=36.9,main=41.2,end=45.6)
if WHO=='no': T=dict(l1=-99,pc=-98,l2=-97,crew=-96,door=99,l3=99,code=99,acc=99,l4=99,inn=99,up=3.4,main=5.05,end=9.2)
END=T['end']; NF=int(round(END*FPS)); h=lambda t,s:round(ss((t-s)/.18)*4)/4; dn=lambda t,e:1 if e-.1<t<e+.1 else 0
def panels(t):      # which screens are up: (name, options, how solid, stop it stands at)
    o=[]; blink=1 if int(t*1.9)%2==0 else 0
    if WHO=='no':
        a=ss(t/.01)*(1-ss((t-T['up']-.02)/.30))
        if a>0: o.append(('crew',dict(hot2=h(t,2.75),down2=dn(t,T['up']-.08)),a,2))
        return o
    a=1-ss((t-T['l1'])/.32)
    if a>0: o.append(('spc',dict(a=180,b=300,hot=h(t,.55),down=dn(t,T['l1']-.12)),a,0))
    a=ss((t-T['pc']+1.0)/.8)*(1-ss((t-T['l2'])/.32))
    if a>0: o.append(('pc',dict(hot=h(t,T['l2']-.75),down=dn(t,T['l2']-.12)),a,1))
    a=ss((t-T['crew']+1.0)/.8)*(1-ss((t-T['door']+.02)/.30))
    if a>0: o.append(('crew',dict(hot=h(t,T['door']-.75),down=dn(t,T['door']-.12)),a,2))
    a=ss((t-T['code']+.9)/.8)*(1-ss((t-T['acc'])/.22)); c=T['code']
    if a>0: o.append(('code',dict(n=30 if t>c+1.45 else 0,g=round(ss((t-c-2.2)/.4)*6)/6,c=blink,hot=h(t,T['acc']-.75) if t>c+2.6 else 0,down=dn(t,T['acc']-.12)),a,3))
    c=T['acc']; a=ss((t-c-.08)/.26)*(1-ss((t-T['l4'])/.32))
    if a>0: k=0 if t<c+1.75 else 1 if t<c+3.65 else 2; o.append(('acc',dict(a=int(min(4,max(0,(t-c-.75)/.16))),b=int(min(9,max(0,(t-c-2.05)/.145))),k=k,c=1 if (.7<t-c<1.45 or 2.<t-c<3.4) else blink,hot=h(t,T['l4']-.75),down=dn(t,T['l4']-.12)),a,3))
    a=ss((t-T['inn']+.75)/.8)*(1-ss((t-T['main'])/.30))
    if a>0: o.append(('inn',dict(hot=h(t,T['main']-.8),down=dn(t,T['main']-.12)),a,4))
    return o
key=lambda n,o:n+'_'+'_'.join(f'{k}{v}' for k,v in sorted(o.items()))
if A[0]=='plan':
    P=json.load(open(H0+'plan.json')) if os.path.exists(H0+'plan.json') and len(A)>1 else {}
    for w in('yes','no'):
        exec(open(__file__).read().split("key=lambda n,o")[0].replace("WHO=A[0] if A[0] in('yes','no') else 'yes'",f"WHO='{w}'").replace('os.path.abspath(__file__)',repr(os.path.abspath(__file__))))
        for f in range(NF):
            for n,o,a,s in panels(f/FPS): P[key(n,o)]=[n,o]
        print(w,END,'s',NF,'frames')
    json.dump(P,open(H0+'plan.json','w')); print(len(P),'panel pictures'); sys.exit()
os.environ['NUMBA_NUM_THREADS']='1'; os.chdir(H0+'../setup'); import hc,numpy as np,cv2,cam,fx; from hc import S,OW,OH,US,ST,Q,wc; cv2.setNumThreads(1); yy,xx=np.mgrid[0:OH,0:OW].astype(np.float32)
OP=[104*ss(i/32) for i in range(33)]
def crossfade(a,b,k): return a if k<=0 else b if k>=1 else a*(1-k)+b*k
def hold(j,t,open_=True):
    f=H0+('s' if open_ else 'sc')+f'/{ST[j]:03d}.exr'; f=f if os.path.exists(f) else H0+('o' if open_ else 'c')+f'/{ST[j]:03d}.exr'; return hc.still(f,int(ST[j]),t)
FE=cv2.GaussianBlur(((xx/OW>.385)&(xx/OW<.735)&(1-yy/OH>.065)&(1-yy/OH<.615)).astype(np.float32),(0,0),5)[...,None]*((xx/OW>.38)&(xx/OW<.74)&(1-yy/OH>.06)&(1-yy/OH<.62))[...,None]
def door(t):
    k=(t-T['door'])/(T['l3']-T['door']); i=int(round(min(1.,max(0.,k))*32)); q=ss(k); a=hold(2,t,False); b=hold(2,t,True); x=crossfade(a,b,q)
    if 0<i<32:
        f=H0+f'd/{i:03d}.exr'
        if f not in hc._H:
            e=fx.load(H0+f's/{ST[2]:03d}.exr'); c=fx.load(f); full={}
            for n_ in('Combined','Mist.Z'):
                B=e[n_].copy(); C=c[n_]; B=B if B.ndim==3 else B[...,None]; C=C if C.ndim==3 else C[...,None]
                if C.shape[:2]!=B.shape[:2]: y1=OH-int(round(.06*OH)); x0=int(round(.38*OW)); B[y1-C.shape[0]:y1,x0:x0+C.shape[1],:C.shape[2]]=C[...,:B.shape[2]]
                else: m=(C[...,:1]>0)|(C.max(-1,keepdims=True)>0); B=np.where(m,C[...,:B.shape[2]],B)
                full[n_]=B
            old=fx.load; fx.load=lambda _:full; bb=tuple(np.asarray(v,np.float64) for v in cam.basis(Q[ST[2],:5])); o,_,_,z=hc.load(f,bb); fx.load=old; hc._H[f]=(o,z)
            for g_ in [g_ for g_ in hc._H if '/d/' in g_ and g_!=f]: hc._H.pop(g_)
        x=x*(1-FE)+hc.still(f,int(ST[2]),t)*FE
    return x
LEG=[('l1','pc',0,1,'c'),('l2','crew',1,2,'c'),('l3','code',2,3,'o'),('l4','inn',3,4,'o')]
def where(t):
    if WHO=='no': return US[2]
    u=US[0]
    for a,b,i,j,s in LEG:
        if t>=T[a]: k=(t-T[a])/(T[b]-T[a]); u=US[i]+(US[j]-US[i])*ease(k)
    return u
def ground(t):
    if WHO=='no':
        k=(t-T['up'])/2.3
        if k<=0: return hold(2,t,False)
        f=lambda v:40+2*ease(min(1,v))*.999; d=.25/FPS/2.3; x=hc.walk(f(k-d),f(k+d),t,'n'); w=float(S((k*2.3)/.25)); return x if w>=1 else hold(2,t,False)*(1-w)+x*w
    for a,b,i,j,s in LEG:
        if t<T[a]: return door(t) if a=='l3' and t>=T['door'] else hold(i,t,s=='o' and i>2)
        if t<T[b]:
            x=hc.walk(where(t-.25/FPS),where(t+.25/FPS),t,s); w=float(S((t-T[b]+.4)/.4)); v=float(1-S((t-T[a])/.25))
            if w>0: return x*(1-w)+hold(j,t,s=='o')*w
            return x*(1-v)+hold(i,t,s=='o')*v if v>0 else x
    return hold(4,t)
_P={}
def png(n,o):
    k=key(n,o)
    if k not in _P:
        if len(_P)>6: _P.pop(next(iter(_P)))
        a=cv2.imread(H0+f'pq/{k}.png',-1).astype(np.float32)/255; a[...,:3]*=a[...,3:]; _P[k]=a
    return _P[k]
def stand(i,u):      # a screen stands 2.1 m in front of its stop: where it is on screen from here
    p0,r0,U0,f0=cam.basis(wc.pose(US[i])); p,r,U,f=cam.basis(wc.pose(u)); L=cam.LENS*16/9*OH; o=[]
    for x,y in((0,0),(OW,0),(OW,OH),(0,OH)):
        X=p0+(f0+(x-OW/2)/L*r0+(OH/2-y)/L*U0)*2.1-p; c=X@f
        if c<=.12: return None
        o.append((X@r/c*L+OW/2,OH/2-X@U/c*L))
    return cv2.getPerspectiveTransform(np.float32([[0,0],[OW,0],[OW,OH],[0,OH]]),np.float32(o))
dim=lambda cx,cy,sx,sy:np.exp(-(((xx-cx)/sx)**2)**1.4-(((yy-cy)/sy)**2)**1.3)
DIM=dict(spc=(dim(640,400,560,400),.52),pc=(dim(640,400,470,330),.42),crew=(np.maximum(dim(640,60,620,140)*.9,dim(640,690,420,110)*.6),.55),code=(dim(1020,360,300,330),.45),acc=(dim(1020,360,300,350),.45),inn=(dim(640,190,470,230),.62))
CUR=cv2.imread(H0+'cur.png',-1).astype(np.float32)/255; CUR[...,:3]*=CUR[...,3:]
if WHO=='yes': MV=[(0,(900,560)),(.5,(664,634)),(T['pc']+.6,(664,634)),(T['pc']+2.6,(520,560)),(T['crew']+.9,(520,560)),(T['crew']+3.2,(520,652)),(T['code']+.1,(960,680)),(T['code']+.85,(1010,340)),(T['code']+3.6,(1010,340)),(T['code']+4.6,(1040,576)),(T['acc']+.6,(1040,576)),(T['acc']+3.8,(1100,684)),(T['l4']-.7,(1030,632)),(T['inn']+.7,(860,470)),(T['main']-1.0,(664,348)),(T['main']+.9,(664,348)),(T['end'],(720,420))]; VIS=[(-1,T['l1']+.2),(T['pc']+.1,T['l2']+.2),(T['crew']+.1,T['door']+.2),(T['code']+.1,T['l4']+.2),(T['inn']+.2,T['main']+.2)]
else: MV=[(0,(880,470)),(1.2,(880,470)),(2.7,(790,654)),(99,(790,654))]; VIS=[(.1,T['up']+.2)]
def cursor(t):
    on=max(float(S((t-a)/.2)*(1-S((t-e)/.2))) for a,e in VIS)
    for a,b in zip(MV,MV[1:]):
        if a[0]<=t<=b[0]: d=min(.85,b[0]-a[0]); k=ss((t-b[0]+d)/d); x0,y0=a[1]; x1,y1=b[1]; return x0+(x1-x0)*k,y0+(y1-y0)*k-(22*math.sin(math.pi*k) if (x0,y0)!=(x1,y1) else 0),on
    return *MV[-1][1],on
def over(y,a,k): return y*(1-a[...,3:]*k)+a[...,:3]*k
MB=[cv2.imread(H0+f'm/{n}.png').astype(np.float32)/255 for n in('bg','page_'+WHO)]
def frame(t):
    M_=T['main']; q=ss((t-M_)/1.25)
    if q<1:
        x=ground(t); u=where(t); L=[]
        for n,o,k,i in panels(t): M=None if WHO=='no' or abs(u-US[i])<1e-4 else stand(i,u); L+=[] if (M is None and WHO=='yes' and abs(u-US[i])>=1e-4) else [(n,o,k,M)]
        for n,o,k,M in L: g,s=DIM[n]; x=x*(1-(g if M is None else cv2.warpPerspective(g,M,(OW,OH)))*s*k)[...,None]
        lift=ss((t-M_+.75)/1.5); x=x*(1+lift*(.9 if WHO=='no' else .55)); y=fx.grade(np.maximum(x,0))[...,::-1].astype(np.float32)
        for n,o,k,M in L: a=png(n,o); a=a if M is None else cv2.warpPerspective(a,M,(OW,OH),flags=cv2.INTER_LINEAR); y=over(y,a,k)
    if q>0:
        z=1+.0*q; p=ss((t-M_-.95)/.55); m=MB[0]*(1-p)+MB[1]*p; m=np.clip(m*(1+.55*(1-ss((t-M_)/1.7))),0,1); y=m if q>=1 else y*(1-q)+m*q
    cx,cy,on=cursor(t)
    if on>0: h_,w_=CUR.shape[:2]; X,Y=min(max(int(round(cx)),0),OW-w_),min(max(int(round(cy)),0),OH-h_); y[Y:Y+h_,X:X+w_]=over(y[Y:Y+h_,X:X+w_],CUR,on)
    y=y*(1-ss((t-END+.5)/.5)); return (np.clip(y+np.random.default_rng(int(t*30)).normal(0,.0035,(OH,OW,1)),0,1)*255+.5).astype(np.uint8)
if A[1]=='at':
    F=[cv2.resize(frame(float(t)),(960,576),interpolation=cv2.INTER_AREA) for t in A[2:]]; F+=[F[-1]*0]*(len(F)%2) if len(F)>1 else []; cv2.imwrite(H0+f'tt{os.environ.get("TAG","")}.jpg',np.vstack([np.hstack(F[i:i+2]) for i in range(0,len(F),2)]) if len(F)>1 else F[0],[1,90])
else:
    a,n=int(A[2]),int(A[3]); lo,hi=(int(A[4]),int(A[5])) if len(A)>5 else (0,NF); q=(hi-lo+n-1)//n; os.makedirs(H0+'f'+WHO,exist_ok=True)
    for i in range(lo+a*q,min(hi,lo+(a+1)*q)):
        o=H0+f'f{WHO}/{i:04d}.jpg'
        if not os.path.exists(o): cv2.imwrite(o,frame(i/FPS),[1,96])
    print('part',a,'done')
