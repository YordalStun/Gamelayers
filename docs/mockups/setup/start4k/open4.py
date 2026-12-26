# The start of the first setup in 4K: the forest wakes up, the logo's three layers fly in between the trees and lock together, every leaf moves for real. No zoom: the picture stands still, only things in it move.
# open4.py run <first> <last> | open4.py at <t>...      OW=1280 gives the small version for checks
import os,sys; os.environ.setdefault('NUMBA_NUM_THREADS','2'); D0=os.path.dirname(os.path.abspath(__file__)); O=D0+'/'; os.chdir(D0+'/../forest'); sys.path.insert(0,'.')
import numpy as np,cv2,math,time,fx,cam,numba as nb; cv2.setNumThreads(2); from scipy.interpolate import CubicSpline as CS
W=int(os.environ.get('OW','3840')); Q=W/1280; H=int(768*Q); BIG=Q>1; LV,OUT,OV,SPD='lk' if BIG else 'lv','fk' if BIG else 'fs','ov4' if BIG else 'ov','sp4' if BIG else 'sp'
S=lambda x:np.clip(x,0,1)**2*(3-2*np.clip(x,0,1)); mix=lambda a,b,k:a+(b-a)*k; F3=lambda *a:np.array(a,np.float32)
P=dict(fx.P); KM=P['k']; GLOW=np.array(P['glow'],np.float32); p,r,U,f=cam.basis(0.); FP=cam.LENS*16/9*H
ii,jj=np.meshgrid((np.arange(W)+.5-W/2)/FP,(H/2-np.arange(H)-.5)/FP); V=(f+ii[...,None]*r+jj[...,None]*U).astype(np.float32); VL=np.linalg.norm(V,axis=-1); VN=V/VL[...,None]; del V,ii,jj
yy,xx=np.mgrid[0:H,0:W].astype(np.float32); xx=(xx+.5)/Q-.5; yy=(yy+.5)/Q-.5      # places are always written in the 1280 wide size
def soft(a,s):      # a wide blur, worked out small
    if not BIG: return cv2.GaussianBlur(a,(0,0),s)
    return cv2.resize(cv2.GaussianBlur(cv2.resize(a,(1280,768),interpolation=cv2.INTER_AREA),(0,0),s),(W,H),interpolation=cv2.INTER_LINEAR)
up=lambda a:cv2.resize(a,(W,H),interpolation=cv2.INTER_CUBIC) if BIG else a
# ---- the forest without its moving leaves ----
def misted(c,m):      # no pale outlines where something near meets the sky (see route/walkc.py)
    m=np.clip(m,1e-4,1).astype(np.float32); T_=lambda a:np.exp(-a*a*80*KM); lo,hi,sky=m.copy(),m.copy(),c.copy()
    for y in range(-2,3):
        for x in range(-2,3):
            if (x or y) and x*x+y*y<=5: q_=np.roll(m,(y,x),(0,1)); lo=np.minimum(lo,q_); g_=q_>hi; hi=np.where(g_,q_,hi); sky=np.where(g_[...,None],np.roll(c,(y,x),(0,1)),sky)
    w=S((hi-lo-.05)/.10); far=np.clip((m-lo)/np.maximum(hi-lo,1e-4),0,1); sh=np.minimum(sky*far[...,None],c); two=(c-sh)*T_(lo)[...,None]+sh*T_(hi)[...,None]; t_=T_(m)
    return (c*t_[...,None]*(1-w[...,None])+two*w[...,None]).astype(np.float32),(t_*(1-w)+(T_(lo)*(1-far)+T_(hi)*far)*w).astype(np.float32)
_pl=os.environ.get('PLATE') or O+('plate4h.exr' if BIG else 'plate.exr'); _e=fx.load(_pl); _e={k_:(v_ if v_.shape[:2]==(H,W) else cv2.resize(v_.astype(np.float32),(W,H),interpolation=cv2.INTER_NEAREST if 'Mist' in k_ else cv2.INTER_CUBIC)) for k_,v_ in _e.items() if k_.endswith('Combined') or k_.endswith('Mist.Z')}; _m=_e['Mist.Z']; _m=_m if _m.ndim==2 else _m[...,0]; _c=np.minimum(_e['Combined'][...,:3],12.).astype(np.float32)
if _c.shape[1]!=W: _c,_m=[cv2.resize(a.astype(np.float32),(W,H),interpolation=cv2.INTER_LINEAR) for a in(_c,_m)]
C0=_c; Dg=(np.clip(_m,1e-4,1)**2*80).astype(np.float32); BASE0,_t0=misted(C0,_m); cs=np.clip(VN@cam.SUN.astype(np.float32),0,1)[...,None]; AIR=(np.array(P['amb'],np.float32)*(1+.6*cs**2)+GLOW*(.10*cs**5+.30*cs**22)).astype(np.float32); AMB0=AIR*(1-_t0[...,None]); LUM0=C0.mean(-1); del _e,_c,_m,_t0,cs
G=[np.load(O+f'g0/{i:02d}.npy').astype(np.float32) for i in range(16)]
def beams(t): a=t/.5; i=int(a); k=S(a-i); return G[i%16]*(1-k)+G[(i+1)%16]*k
_L=cam.LENS*16/9/(1280/768)
def march(d,t): g=fx.march(d.astype(np.float32),p,r,U,f,_L,cam.SUN,fx.GOB,fx.SH,fx.SC['r'],fx.SC['U'],fx.SC['f'],fx.SC['p'],float(fx.SC['scale']),fx.NZ,t,48,60.,fx.JIT,.25); s=768/720; return cv2.GaussianBlur(g,(0,0),1.3*s)*.75+cv2.GaussianBlur(g,(0,0),3.5*s)*.25
TINT=F3(.9,1.,.85)
def leaves(n,t):      # the real leaves for this very frame, and how they take the light
    e=fx.load(O+f'{LV}/{n:03d}.exr'); c=e['Combined'].astype(np.float32); m=e['Mist.Z']
    if BIG: q_=cv2.GaussianBlur(np.minimum(c,12.),(0,0),.75); c=np.where((q_[...,3:]>.02)&(q_[...,3:]<.985),q_,c)      # smooth outlines, sharp insides
    AL=np.clip(c[...,3],0,1).astype(np.float32); m=np.where(AL>.02,m,1.).astype(np.float32); m=np.where(AL>.93,m,cv2.erode(m,np.ones((3,3),np.uint8))); on=AL>.02; d=np.where(on,np.clip(m,1e-4,1)**2*80,Dg).astype(np.float32); c=np.minimum(c[...,:3],12.).astype(np.float32); A3=AL[...,None]
    Tl=np.exp(-d*KM)[...,None]; base=BASE0*(1-A3)+c*Tl; amb=AMB0*(1-A3)+AIR*(1-Tl)*A3; b=(soft(LUM0*(1-AL)+c.mean(-1),14)+.02)[...,None]; dl=np.where(on,d,1e6).astype(np.float32)
    if BIG: q=int(Q); dl=dl.reshape(768,q,1280,q).min((1,3))
    return AL,d,base,amb,np.clip(C0/b,0,2.5)*TINT,np.clip(c/np.maximum(A3,.05)/b,0,2.5)*TINT,march(np.where(dl<1e5,dl,.26),t)
# ---- the logo ----
_lin=lambda q:np.dstack([np.where(q[...,:3]<.04,q[...,:3]/12.92,((q[...,:3]+.055)/1.055)**2.4),q[...,3]]); _pre=lambda a:np.dstack([a[...,2::-1]*a[...,3:],a[...,3:]]).astype(np.float32); SPR={}
for k in 'abrc':
    a=_pre(_lin(cv2.imread(O+f'{SPD}/{k}.png',-1).astype(np.float32)/255)); SPR[k]=[a]
    while SPR[k][-1].shape[0]>40: n_=SPR[k][-1].shape[0]//2; SPR[k].append(cv2.resize(SPR[k][-1],(n_,n_),interpolation=cv2.INTER_AREA))
LX,LY,ZE=640,218,3.0; F1K=FP/Q; HS=128*ZE/F1K; GAP=.13
K=lambda u,q:(CS(u,[a[0] for a in q],bc_type='clamped'),CS(u,[a[1] for a in q],bc_type='clamped'),CS(u,[math.log(a[2]) for a in q],bc_type=((1,-1.2),(1,0.))))
LAY=dict(a=dict(t0=.40,t1=1.72,yaw=1.5,col=(.26,.62,1.2),k=K((0,.55,1),[(905,395,30.),(770,300,8.),(LX,LY,ZE)])),
 b=dict(t0=.80,t1=2.04,yaw=-1.5,col=(.42,.30,1.15),k=K((0,.42,.74,1),[(420,430,28.),(350,420,7.),(445,345,2.15),(LX,LY,ZE-GAP)])),
 c=dict(t0=1.08,t1=2.36,yaw=1.7,col=(1.3,.50,.24),k=K((0,.42,.74,1),[(790,455,30.),(930,430,7.),(850,345,1.95),(LX,LY,ZE-2*GAP)])))
def idle(t): return .20*math.sin(2*math.pi*(t-2.4)/5.6)*float(S((t-2.4)/1.2))
def where(k,t):
    q=LAY[k]; u=float(np.clip((t-q['t0'])/(q['t1']-q['t0']),0,1)); e=min(u*(1.32-.32*u*u),1.) if u<1 else 1.; x,y,zz=float(q['k'][0](e)),float(q['k'][1](e)),math.exp(float(q['k'][2](e))); yaw=q['yaw']*(1-e)**1.1+idle(t); on=float(S(u/.16)) if t>q['t0'] else 0.
    if u>=1: g=idle(t); d={'a':0,'b':1,'c':2}[k]*GAP; zz=ZE-d*math.cos(g); x=LX-d*math.sin(g)*F1K/ZE      # turns around the back layer
    return x,y,zz,yaw,on
def pos(x,y,zz): return p+(f+(x-640)/F1K*r+(384-y)/F1K*U)*zz
def put(img,k,t,gain,AL,d):      # one layer, hidden by whatever tree or leaf is in front of it, with real camera blur
    s0=where(k,t-.5/30); s1=where(k,t+.5/30); mv=Q*max(abs(s0[0]-s1[0]),abs(F1K*HS*(1/s0[2]-1/s1[2]))); n=1 if mv<=1.2 else int(np.clip(mv/1.6,5,90)); J=[]
    for m in range(n):
        x,y,zz,yaw,on=where(k,t+((m+.5)/n-.5)*.5/30)
        if on<=0: continue
        c=pos(x,y,zz); J.append((x,zz,on,[((q-p)@r/((q-p)@f)*FP+W/2,H/2-(q-p)@U/((q-p)@f)*FP) for q in(c+(r*math.cos(yaw)+f*math.sin(yaw))*HS*a+U*HS*b for a,b in((-1,1),(1,1),(1,-1),(-1,-1)))]))
    if not J: return
    E=np.array([j[3] for j in J]).reshape(-1,2); x0,y0=np.maximum(np.floor(E.min(0)).astype(int)-3,0); x1,y1=np.minimum(np.ceil(E.max(0)).astype(int)+3,(W,H))
    if x1<=x0 or y1<=y0: return
    R=(slice(y0,y1),slice(x0,x1)); A=np.zeros((y1-y0,x1-x0,4),np.float32); w=max(6.,float(np.mean([abs(j[3][1][0]-j[3][0][0]) for j in J]))); lock=float(S((t-LAY['b']['t1']+.12)/.3))*(1-float(S((t-8.06)/.22))); zg,zl=Dg[R]/VL[R],d[R]/VL[R]; al=AL[R]
    def fit(q): s=[a for a in SPR[q] if a.shape[0]>=1.4*w] or [SPR[q][0]]; s=s[-1]; sm=max(0.,s.shape[0]/w/2.2-.5); return cv2.GaussianBlur(s,(0,0),sm) if sm>.3 else s
    src=fit(k); rim=fit('r') if k=='b' else None; z=src.shape[0]
    for x,zz,on,pt in J:
        M=cv2.getPerspectiveTransform(np.float32([[0,0],[z,0],[z,z],[0,z]]),np.float32([(a-x0,b-y0) for a,b in pt])); wp=lambda s:cv2.warpPerspective(s,M,(x1-x0,y1-y0),flags=cv2.INTER_LINEAR); L=wp(src)
        if k=='b': L[...,:3]*=.6; L*=mix(.75,.45,lock); L+=wp(rim)*F3(2.2,2.2,2.2,1.)*(1-lock)
        else:
            L[...,:3]*=gain
            if 2.5<t<3.5: L[...,:3]*=(1+.9*np.exp(-(((xx[R]-x)+(yy[R]-LY)*.45-mix(-260,260,(t-2.62)/.75))/34)**2))[...,None]      # one glint crosses the finished logo
        A+=L*(S((zg-zz)/.35+.5)*(1-al)+S((zl-zz)/.35+.5)*al)[...,None].astype(np.float32)*(on/n)
    img[R]=img[R]*(1-np.clip(A[...,3:],0,1))+A[...,:3]
@nb.njit(parallel=True,fastmath=True,cache=True)
def lamps(out,VN,Dg,Dl,Bg,Bl,AL,OF,CO,I):      # small lamps hanging in the mist: glow in the air plus light on the trees and on every leaf
    H,W=AL.shape
    for j in nb.prange(H):
        for i in range(W):
            al=AL[j,i]
            for n in range(OF.shape[0]):
                if I[n]<=0: continue
                b=VN[j,i,0]*OF[n,0]+VN[j,i,1]*OF[n,1]+VN[j,i,2]*OF[n,2]; oo=OF[n,0]**2+OF[n,1]**2+OF[n,2]**2; h2=max(oo-b*b,0.); hh=math.sqrt(h2+.05); a0=math.atan(b/hh)
                for q in range(2):
                    w=al if q else 1-al
                    if w<=.001: continue
                    D=Dl[j,i] if q else Dg[j,i]; air=(math.atan((D-b)/hh)+a0)/hh/(1+h2/1.1)*.0105*I[n]*w; s=I[n]*.075/(.25+max(D*D-2*D*b+oo,0.))*math.exp(-D*.03)*w
                    for v in range(3): out[j,i,v]+=CO[n,v]*(air+(Bl[j,i,v] if q else Bg[j,i,v])*s)
@nb.njit(parallel=True,fastmath=True,cache=True)
def finish(x,bl,ov,has,nz,fade,out):      # the film look of fx.grade, the text on top, a breath of grain
    H,W=x.shape[:2]; am=np.array([.004,.004,.016])
    for j in nb.prange(H):
        y=np.zeros(3)
        for i in range(W):
            l=0.
            for v in range(3): a=max(x[j,i,v]+bl[j,i,v],0.)*.80; y[v]=min(max(a*(2.51*a+.03)/(a*(2.43*a+.59)+.14),0.),1.); l+=y[v]/3
            g=(1-l)**3; m=0.
            for v in range(3): y[v]+=g*am[v]
            t=.62+.55*max(l,0.)**.6; vg=1-.30*min(max(((i/W-.5)**2+(j/H-.5)**2)*1.9,0.),1.); al=ov[j,i,3]/255. if has else 0.
            for v in range(3):
                q=min(max(l+(y[v]-l)*1.22,0.),1.)*t*vg; q=min(max(q,0.),1.)**(1/2.2)*fade
                if has: q=q*(1-al)+ov[j,i,2-v]/255.*al
                out[j,i,2-v]=int(min(max(q+nz[j,i]*.0035,0.),1.)*255+.5)
RG=np.random.default_rng(12); NM=520; MP=RG.uniform([-6.5,-6,-.1],[2.5,5,4.4],(NM,3)); MF=RG.uniform(0,6.28,(NM,3)); MB=RG.uniform(.3,1,NM)**2
def motes(t,AL,d):
    k=2*np.pi/8; q=MP+np.stack([.32*np.sin(k*t+MF[:,0]),.25*np.sin(k*t+MF[:,1]),.24*np.sin(k*2*t+MF[:,2])],1)-p; zz=q@f; ok=zz>.7; a=(q@r)/np.maximum(zz,.1)*FP+W/2; b=H/2-(q@U)/np.maximum(zz,.1)*FP; L=np.zeros((H,W),np.float32); e=3*Q
    for i in np.where(ok&(a>e)&(a<W-e-1)&(b>e)&(b<H-e-1))[0]:
        y,x=int(b[i]),int(a[i])
        if (d if AL[y,x]>.45 else Dg)[y,x]/VL[y,x]<zz[i]: continue
        s=np.clip(2.8/zz[i],.5,2.2); cv2.circle(L,(int(a[i]*16),int(b[i]*16)),int(s*Q*16),float(MB[i]*(.6+.4*math.sin(3*k*t+MF[i,2]))*min(1.,1.5/s)),-1,cv2.LINE_AA,4)
    return cv2.GaussianBlur(L,(0,0),.8*Q)+.35*cv2.GaussianBlur(L,(0,0),3*Q)
SHADE=(1-.50*np.exp(-(((xx-640)/470)**2)**1.4-(((yy-480)/215)**2)**1.3))[...,None].astype(np.float32)
def frame(n):
    t=n/30; AL,d,base,amb,Bg,Bl,GL=leaves(n,t); wake=float(S((t-2.15)/1.9)); dawn=float(S((t-.1)/1.6)); ray=float(wake*1.05*(1+.5*math.exp(-max(0,t-3.0)/1.2)*S((t-2.2)/.7)))
    x=base*(F3(.42,.72,1.05)*(.17*dawn*(1-wake))+wake); x+=amb*(F3(.5,.8,1.1)*(.42*dawn*(1-wake))+wake); x+=GLOW*((up(beams(t))*(1-AL)+up(GL)*AL)*(P['ray']*ray))[...,None]; del base,amb
    hit=lambda a,w=.10:float(S((t-a+w)/w))*math.exp(-max(0,t-a)/.20); fl=hit(LAY['c']['t1']-.03); F1=dict(a=hit(LAY['a']['t1']-.03)*.55,b=hit(LAY['b']['t1']-.03)*.7,c=0.); OF,CO,I=np.zeros((3,3),np.float32),np.zeros((3,3),np.float32),np.zeros(3,np.float32)
    for q,k in enumerate('abc'):
        X,Y,Z,yaw,on=where(k,t); OF[q]=pos(X,Y,max(Z,.5)-.12)-p; CO[q]=LAY[k]['col']; I[q]=on*(mix(1.15,.34,float(S((t-2.3)/1.3)))+fl+F1[k]*1.4)*min(1.,Z/.9)
    x=x.astype(np.float32); lamps(x,VN,Dg,d,Bg,Bl,AL,OF,CO,I); del Bg,Bl
    x+=(motes(t,AL,d)*np.clip(soft(x.mean(-1),8)*2.2,0,1.1))[...,None]*F3(1.,.84,.55); txt=float(S((t-2.2)/.8)); x*=1-(1-SHADE)*txt
    g=mix(1.35,.86,float(S((t-2.2)/.9)))+.7*fl+.6*(F1['a']+F1['b'])
    for k in sorted('abc',key=lambda k:-where(k,t)[2]): put(x,k,t,g,AL,d)
    np.maximum(x,0,out=x); x*=P['exp']; br=np.clip(x-.75,0,6); s=768/720; br=cv2.resize(br,(1280,768),interpolation=cv2.INTER_AREA) if BIG else br; bl=sum(cv2.GaussianBlur(br,(0,0),q*s)*w for q,w in((6,.22),(20,.16),(60,.12))).astype(np.float32); bl=cv2.resize(bl,(W,H),interpolation=cv2.INTER_LINEAR) if BIG else bl
    o=O+f'{OV}/{133 if 132<n<161 else 205 if 204<n<234 else n:03d}.png'; ov=cv2.imread(o,-1) if os.path.exists(o) else None; out=np.zeros((H,W,3),np.uint8); finish(x,bl,ov if ov is not None else np.zeros((1,1,4),np.uint8),ov is not None,np.random.default_rng(n).standard_normal((H,W),np.float32),float(S(t/.7)),out); return out
if __name__=='__main__':
    if sys.argv[1]=='at':
        for n in sys.argv[2:]: t0=time.time(); cv2.imwrite(O+f't_{int(n):03d}_{W}.png',frame(int(n))); print(n,round(time.time()-t0,1),'s',flush=True)
        sys.exit()
    a,b=int(sys.argv[2]),int(sys.argv[3]); os.makedirs(O+OUT,exist_ok=True); todo=[n for n in range(a,b+1) if not os.path.exists(O+f'{OUT}/{n:03d}.jpg')]
    while todo:
        go=[n for n in todo if os.path.exists(O+f'{LV}/{n:03d}.exr')]
        if not go: time.sleep(3); continue
        n=go[0]; t0=time.time(); cv2.imwrite(O+f'{OUT}/t{n:03d}.jpg',frame(n),[cv2.IMWRITE_JPEG_QUALITY,97,cv2.IMWRITE_JPEG_SAMPLING_FACTOR,cv2.IMWRITE_JPEG_SAMPLING_FACTOR_444]); os.replace(O+f'{OUT}/t{n:03d}.jpg',O+f'{OUT}/{n:03d}.jpg'); todo.remove(n); print('frame',n,round(time.time()-t0,1),flush=True)
    print('PUT-TOGETHER',a,b)
