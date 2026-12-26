# The clean film, picture by picture: the renders, the really moving leaves in front of them, sunbeams, fire and mist. Made from comp4.py.
import os,sys; F0=os.path.dirname(os.path.abspath(__file__))+'/'; PIC=os.environ['PIC']+'/'; sys.path.insert(0,F0)
import tl,hc,numpy as np,cv2,math,OpenEXR,fx,cam; from hc import S; cv2.setNumThreads(int(os.environ.get('NUMBA_NUM_THREADS','4')))
W=int(os.environ.get('OW','3840')); Q=W/1280; H=int(768*Q); P=fx.P; FPS=30; OFF=tl.OFF; LENS_=cam.LENS*16/9/(1280/768); yy,xx=np.mgrid[0:H,0:W].astype(np.float32); xx=(xx+.5)/Q-.5; yy=(yy+.5)/Q-.5
def rd(f):      # colour (and how solid), distance
    o={}
    for p in OpenEXR.File(f,separate_channels=False).parts: o.update({k:v.pixels for k,v in p.channels.items()})
    c=o['RGBA'] if 'RGBA' in o else o['RGB']; z=np.clip(o['Mist.Z'].astype(np.float32),1e-4,1)**2*80; c=np.minimum(c.astype(np.float32),14.)
    if c.shape[1]!=W: c=cv2.resize(c,(W,H),interpolation=cv2.INTER_AREA if c.shape[1]>W else cv2.INTER_CUBIC); z=cv2.resize(z,(W,H),interpolation=cv2.INTER_NEAREST)
    return c,z
small=lambda a:cv2.resize(a,(1280,768),interpolation=cv2.INTER_AREA) if W!=1280 else a
big=lambda a,i=cv2.INTER_LINEAR:cv2.resize(a.astype(np.float32),(W,H),interpolation=i) if W!=1280 else a
def near(z): q=W//1280; return z[:H//q*q,:W//q*q].reshape(768,q,1280,q).min((1,3)) if q>1 else z      # the closest thing in each small square: no light leaking over edges
_G={}
def rays_(key,b,z,t,steps=56):
    p,r,U,f=b; g=fx.march(z.astype(np.float32),p,r,U,f,LENS_,cam.SUN,fx.GOB,fx.SH,fx.SC['r'],fx.SC['U'],fx.SC['f'],fx.SC['p'],float(fx.SC['scale']),fx.NZ,t,steps,60.,fx.JIT,.25); s=768/720; return cv2.GaussianBlur(g,(0,0),1.3*s)*.75+cv2.GaussianBlur(g,(0,0),3.5*s)*.25
def shade(c,z,b,t,u):      # sunbeams, firelight, glowing windows, flames. The mist is already in the picture
    p,r,U,f=b; ray=float(hc.glare(u)) if u<39 else float(hc.glare(19.)); zs=near(z); g=rays_(None,b,zs,t); x=c.copy()
    if u>5.5 and u<39 or u>=39:
        V=hc.rays(b,1280,768); zz=np.minimum(zs,80.); X_=hc.hutspace(p+V*zz[...,None]); inn=((np.abs(X_[...,0])<2.62)&(X_[...,1]>.08)&(X_[...,1]<6.75)&(X_[...,2]<2.6)&(X_[...,2]>-.2)).astype(np.float32); w=hc.flick(t)*hc.warm(p,V,zz,t)
        if inn.max()>0:
            d=zz-hc.chord(p,V,zz); T=np.exp(-d*P['k'])[...,None]; cs=np.clip(V@cam.SUN,0,1)[...,None]; sun=float(hc.hazy(u if u<39 else 19.)); A=(np.array(P['amb'])*(1+.6*cs**2)+np.array(P['glow'])*(.10*cs**5+.30*cs**22)*sun)*(1-T); far=float(np.clip((-hc.hutspace(p)[1]-.4)/3.,0,1))*float(S((u-5.5)/3.)); k=(w+1.9*far*cv2.GaussianBlur(inn,(0,0),.8)).astype(np.float32); x+=np.maximum(x-big(A),0)*big(k)[...,None]
    x+=np.array(P['glow'],np.float32)*(big(g)*P['ray']*ray)[...,None]; F=hc.flames(b,z,t,W,H) if u>9 and u<39 else None
    if F is not None: x+=F.astype(np.float32)
    return (x*(hc.expo(u) if u<39 else 1.)).astype(np.float32)
bas=lambda q:tuple(np.asarray(a,np.float64) for a in cam.basis(q[:5])); PO=np.load(F0+'poses.npy'); WF=set(np.load(F0+'walkframes.npy').tolist()); DF=set(np.load(F0+'doorframes.npy').tolist()); _H={}
def keep(k,f):
    if k not in _H:
        while len(_H)>2: _H.pop(next(iter(_H)))
        _H[k]=f()
    return _H[k]
def stop(k,n,t,open_=False):      # standing still at stop k: one clean picture, every leaf in front of it really rendered for this moment
    c,z=keep((k,open_),lambda:rd(PIC+f'p/{k}{"o" if open_ else ""}.exr')); f=PIC+f'l{k}/{n%120:04d}.exr'
    if os.path.exists(f): lc,lz=rd(f); a=np.clip(lc[...,3:],0,1); c=c*(1-a)+lc[...,:3]; z=np.where(a[...,0]>.5,lz,z)
    elif 1<=k<=6 and not os.environ.get('NOLEAF'): raise SystemExit(f'leaves missing {f}')
    q=tl.Q[tl.IDX[k]]; return shade(c,z,bas(q),t,float(q[5]))
def film(n,t):
    c,z=rd(PIC+f'w/{n:04d}.exr'); return shade(c,z,bas(PO[n]),t,float(PO[n][5]))
FE=None
def swing(n,t):      # the door opens: only its part of the picture is new in every frame
    global FE; k=tl.door(t)/104; a=stop(6,n,t); b=stop(6,n,t,True); x=a*(1-k)+b*k; f=PIC+f'd/{n:04d}.exr'
    if not os.path.exists(f): return x
    c,z=[v.copy() for v in keep((6,k>.5),lambda:rd(PIC+f'p/6{"o" if k>.5 else ""}.exr'))]; o={}
    for p in OpenEXR.File(f,separate_channels=False).parts: o.update({q:v.pixels for q,v in p.channels.items()})
    y1=H-int(round(.06*H)); x0=int(round(.38*W)); q=o['RGB'].astype(np.float32); h_,w_=int(round(.56*H)),int(round(.36*W)); q=cv2.resize(q,(w_,h_),interpolation=cv2.INTER_AREA) if q.shape[1]!=w_ else q; m=cv2.resize(o['Mist.Z'].astype(np.float32),(q.shape[1],q.shape[0]),interpolation=cv2.INTER_NEAREST); c[y1-q.shape[0]:y1,x0:x0+q.shape[1]]=q; z[y1-q.shape[0]:y1,x0:x0+q.shape[1]]=np.clip(m,1e-4,1)**2*80
    fl=PIC+f'l6/{n%120:04d}.exr'
    if os.path.exists(fl): lc,lz=rd(fl); a_=np.clip(lc[...,3:],0,1); c=c*(1-a_)+lc[...,:3]; z=np.where(a_[...,0]>.5,lz,z)
    if FE is None: FE=cv2.GaussianBlur(((xx/1280>.385)&(xx/1280<.735)&(1-yy/768>.065)&(1-yy/768<.615)).astype(np.float32),(0,0),5*Q)[...,None]*((xx/1280>.381)&(xx/1280<.739)&(1-yy/768>.061)&(1-yy/768<.619))[...,None]
    qq=tl.Q[tl.IDX[6]]; return x*(1-FE)+shade(c,z,bas(qq),t,float(qq[5]))*FE
def ground(n):
    t=n/FPS
    if n>=3000: t-=100.; 
    if n in DF: return swing(n,t)
    if n in WF:
        x=film(n,t)
        if n>=3000: v=1-float(S((t-tl.UP[0])/.25)); return x if v<=0 else x*(1-v)+stop(6,n,t)*v
        for a,b,j,k in tl.LEG:
            if a-1e-6<=t<=b+1e-6:
                v=1-float(S((t-a)/.27)) if j else 0.; w=float(S((t-b+.27)/.27))
                if v>0: x=x*(1-v)+stop(j,n,t,j==6)*v
                if w>0: x=x*(1-w)+stop(k,n,t)*w
        return x
    if n>=3000: return stop(6,n,t)
    k=max([0]+[k for a,b,j,k in tl.LEG if t>=b-1e-6]); return stop(k,n,t)
# ---- film look (fx.grade), without rounding ----
import numba as nb
@nb.njit(parallel=True,fastmath=True,cache=True)
def look(x,bl,out):
    H,W=x.shape[:2]; am=np.array([.004,.004,.016])
    for j in nb.prange(H):
        y=np.zeros(3)
        for i in range(W):
            l=0.
            for v in range(3): a=max(x[j,i,v]+bl[j,i,v],0.)*.80; y[v]=min(max(a*(2.51*a+.03)/(a*(2.43*a+.59)+.14),0.),1.); l+=y[v]/3
            g=(1-l)**3
            for v in range(3): y[v]+=g*am[v]
            t=.62+.55*max(l,0.)**.6; vg=1-.30*min(max(((i/W-.5)**2+(j/H-.5)**2)*1.9,0.),1.)
            for v in range(3): out[j,i,2-v]=min(max(min(max(l+(y[v]-l)*1.22,0.),1.)*t*vg,0.),1.)**(1/2.2)
def grade(x):
    x=np.maximum(x,0)*P['exp']; br=small(np.clip(x-.75,0,6).astype(np.float32)); s=768/720; bl=big(sum(cv2.GaussianBlur(br,(0,0),q*s)*w for q,w in((6,.22),(20,.16),(60,.12)))); o=np.empty((H,W,3),np.float32); look(x.astype(np.float32),bl,o); return o
def ready(n):      # is everything this frame needs there yet?
    if n in WF and not os.path.exists(PIC+f'w/{n:04d}.exr'): return False
    try: ks=need(n)
    except Exception: return False
    return all(os.path.exists(PIC+k) for k in ks)
def need(n):
    t=n/FPS; no=n>=3000; M_=tl.MAINNO+100 if no else tl.MAIN
    if t>=M_+1.25: return []
    o=[]; lay=lambda k,op_=False:[f'p/{k}{"o" if op_ else ""}.exr']+([f'l{k}/{n%120:04d}.exr'] if k<=6 else [])
    if n in DF: return lay(6)+lay(6,True)+([f'd/{n:04d}.exr'] if 0<tl.door(t)<104 else [])
    if n in WF:
        if no: return lay(6) if t-100-tl.UP[0]<.25 else []
        for a,b,j,k in tl.LEG:
            if a-1e-6<=t<=b+1e-6: return (lay(j,j==6) if j and t-a<.27 else [])+(lay(k) if t-b+.27>0 else [])
    if no: return lay(6)
    k=max([0]+[k for a,b,j,k in tl.LEG if t>=b-1e-6]); return lay(k)
