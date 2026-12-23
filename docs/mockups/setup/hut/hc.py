# The glade, the hut and the fire at any point of the way and any moment.   hc.py at <u:t[:c]> ...    c = door still closed
import os,sys; H0=os.path.dirname(os.path.abspath(__file__))+'/'; sys.path.insert(0,H0+'../setup'); import walkc as wc,numpy as np,cv2,glob,math,fx,cam,numba as nb; from walkc import S,OW,OH,W,H,L
sys.path.insert(0,H0); import importlib.util as iu; _c=os.getcwd(); os.chdir(H0); sp=iu.spec_from_file_location('firelook',H0+'firelook.py'); fl=iu.module_from_spec(sp); sp.loader.exec_module(fl); FK=np.load(H0+'flick.npy'); os.chdir(_c)
_s=[v for k,v in fx.load(H0+'shadow3.exr').items() if 'Depth' in k or k=='Z'][0]; _s=_s if _s.ndim==2 else _s[...,0]; fx.SH=np.where(_s>1e5,1e5,_s).astype(np.float32); Q=np.load(H0+'walk2.npy'); wc.Q=Q; ST=np.load(H0+'stops.npy'); US=Q[ST,5]; OX,OY,HD,FZ=np.load(H0+'hut.npy'); FP=np.load(H0+'fire.npy'); K=fx.P['k']; ch,sh_=math.cos(HD),math.sin(HD)
SETS={}
def have(s): 
    h=np.array(sorted(int(os.path.basename(f)[:3]) for f in glob.glob(H0+f'{s}/???.exr'))); SETS[s]=(h,Q[h,5]); return SETS[s]
def hutspace(P): x=P[...,0]-OX; y=P[...,1]-OY; return np.stack([x*ch-y*sh_,x*sh_+y*ch,P[...,2]-FZ],-1)
def hutdir(V): return np.stack([V[...,0]*ch-V[...,1]*sh_,V[...,0]*sh_+V[...,1]*ch,V[...,2]],-1)
def chord(p,V,z):      # how much of the line of sight is inside the hut, where there is no mist
    o=hutspace(np.asarray(p,float)); d=hutdir(V); d=np.where(np.abs(d)<1e-6,1e-6,d); lo=np.array([-2.65,.05,-.1]); hi=np.array([2.65,6.75,3.6]); a=(lo-o)/d; b=(hi-o)/d; t0=np.minimum(a,b).max(-1); t1=np.maximum(a,b).min(-1); return np.maximum(np.minimum(t1,z)-np.maximum(t0,0),0).astype(np.float32)
def rays(b,w=W,h=H):
    p,r,U,f=b; l=cam.LENS*16/9*h; j,i=np.mgrid[0:h,0:w].astype(np.float32); V=f+((i+.5-w/2)/l)[...,None]*r+((h/2-j-.5)/l)[...,None]*U; return (V/np.linalg.norm(V,axis=-1,keepdims=True)).astype(np.float32)
LAN=[(-.82,4.30,.375,.72),(1.35,1.95,1.48,.95),(-1.75,4.65,1.48,.95),(-2.28,-.98,1.58,.95),(.66,-1.02,1.58,.95)]      # lanterns: where they stand in the hut, and their size
def lanterns(b,d,k):      # glass has no clean distance: a lantern counts as one flat thing at one distance, or the pictures in between shatter it
    bad=cv2.dilate((d<.33).astype(np.uint8),np.ones((3,3),np.uint8))>0      # see-through things (glass, fringes) say 'no distance at all': take it from the solid things around them
    if 0<bad.mean()<.2:
        v=np.where(bad,1e6,d).astype(np.float32); k=np.where(bad,1.,k).astype(np.float32)
        for _ in range(40):
            if not (v>1e5).any(): break
            v=np.where(v>1e5,cv2.erode(v,np.ones((3,3),np.uint8)),v)
        d=np.where(v>1e5,d,v).astype(np.float32)
    p=b[0]; h,w=d.shape; X=hutspace(p+rays(b,w,h)*d[...,None]); o=hutspace(np.asarray(p,float)); l=cam.LENS*16/9*h
    for x,y,z,s in LAN:
        C=np.array([x,y,z+.21*s]); D=float(np.linalg.norm(C-o))
        if D<.35 or D>9: continue
        R=.30*s; m=(((X-C)**2).sum(-1)<R*R).astype(np.uint8)
        if m.sum()<12: continue
        n=int(min(61,max(3,.16*s/D*l)))|1; q=cv2.getStructuringElement(cv2.MORPH_ELLIPSE,(n,n)); m=cv2.morphologyEx(cv2.copyMakeBorder(m,n,n,n,n,cv2.BORDER_CONSTANT),cv2.MORPH_CLOSE,q)[n:-n,n:-n]>0; m&=cv2.morphologyEx((d<D-R*1.2).astype(np.uint8),cv2.MORPH_OPEN,np.ones((9,9),np.uint8))==0; d=np.where(m,D,d).astype(np.float32); k=np.where(m,1.,k).astype(np.float32)
    return d,k
def load(f,b):
    e=fx.load(f); m=e['Mist.Z']; m=np.clip(m if m.ndim==2 else m[...,0],1e-4,1).astype(np.float32); c=np.minimum(e['Combined'][...,:3],14.).astype(np.float32); z=m*m*80; me=np.sqrt(np.maximum(z-chord(b[0],rays(b,z.shape[1],z.shape[0]),z),.002)/80); _,d,k=wc.misted(c,m,True); d,k=lanterns(b,d,k); return wc.misted(c,me),d,k,z
_E={}
def src(s,i):
    q=(s,i)
    if q not in _E:
        while len(_E)>3: _E.pop(next(iter(_E)))
        b=tuple(np.asarray(a,np.float64) for a in cam.basis(Q[i,:5])); o,d,k,_=load(H0+f'{s}/{i:03d}.exr',b); _E[q]=(o,d,b,k)
    return _E[q]
def view(q,s): wc.HAVE,wc.HU=SETS.get(s) or have(s); wc.src=lambda i:src(s,i); return wc.view(q)
def warm(p,V,z,t):      # firelight on what's near the fire, a little stronger and weaker with the flames
    X=hutspace(p+V*z[...,None]); F=hutspace(FP+[0,0,.35]); d2=((X-F)**2).sum(-1); ins=((np.abs(X[...,0])<2.75)&(X[...,1]>-.1)&(X[...,1]<6.9)&(X[...,2]<4)).astype(np.float32); return ins*np.exp(-d2/12.)
def flick(t): i=t*30%300; k=int(i); return float((FK[k]*(1-i+k)+FK[(k+1)%300]*(i-k)-1)*.55)
def flames(b,z,t,w,h):      # the flames stand in the fireplace; the stones and the doorway hide what's behind them
    p,r,U,f=b; d=FP-[0,0,.02]-p; c=d@f
    if c<.25: return None
    l=cam.LENS*16/9*h; x0=w/2+(d@r)/c*l; y0=h/2-(d@U)/c*l; s=l/c
    if not(-s<x0<w+s): return None
    a=fl.colour(fl.deep(t*30)).astype(np.float32); kx,ky=s*.96*.95,s*1.2*.60; M=np.float32([[kx/192,0,x0-kx/2],[0,-ky/240,y0]]); o=cv2.warpAffine(a,M,(w,h),flags=cv2.INTER_AREA if kx<192 else cv2.INTER_CUBIC); o=np.maximum(o,0); D=np.linalg.norm(d); return o*np.clip((z-D+.42)/.12,0,1)[...,None]
def shade(o,z,b,t,ray=1.,steps=56,near=.25,sun=1.,C=None):      # o: colour through the mist + how much gets through.   C: what stays the same while the camera stands still
    h,w=z.shape; p,r,U,f=b; P=fx.P; s=h/720; C={} if C is None else C
    if 'zt' not in C:
        V=rays(b,w,h); T=np.clip(o[...,3:],1e-4,1); rgb=o[...,:3]; ins=chord(p,V,z); zt=np.clip(-np.log(T[...,0])/K+ins,.05,80).astype(np.float32); cs=np.clip(V@cam.SUN,0,1)[...,None].astype(np.float32); c5=cs*cs; c5=c5*c5*cs; c22=c5*c5; c22=c22*c22*cs*cs
        A=np.array(P['amb'],np.float32)*(1+.6*cs*cs)+np.array(P['glow'],np.float32)*(.10*c5+.30*c22)*np.float32(sun); X_=hutspace(p+V*zt[...,None]); inn=((np.abs(X_[...,0])<2.62)&(X_[...,1]>.08)&(X_[...,1]<6.75)&(X_[...,2]<2.6)&(X_[...,2]>-.2)).astype(np.float32); far=float(np.clip((-hutspace(p)[1]-.4)/3.,0,1))
        base=1+1.9*far*cv2.GaussianBlur(inn,(0,0),.8); C.update(zt=zt,still=(rgb*base[...,None]+A*(1-T)).astype(np.float32),fire=(rgb*warm(p,V,zt,t)[...,None]).astype(np.float32))
    zt=C['zt']; g=fx.march(zt,p,r,U,f,cam.LENS*(16/9)/(w/h),cam.SUN,fx.GOB,fx.SH,fx.SC['r'],fx.SC['U'],fx.SC['f'],fx.SC['p'],float(fx.SC['scale']),fx.NZ,t,steps,60.,fx.JIT,near).astype(np.float32); g=cv2.GaussianBlur(g,(0,0),1.3*s)*.75+cv2.GaussianBlur(g,(0,0),3.5*s)*.25
    x=C['still']+C['fire']*np.float32(flick(t))+(np.array(P['glow'])*P['ray']*ray).astype(np.float32)*g[...,None]; F=flames(b,z,t,w,h)
    if F is not None: x=x+F
    return x.astype(np.float32)
_VG={}
def wide(a,s):      # a wide, soft blur: the same at a quarter of the size
    h,w=a.shape[:2]; q=cv2.resize(a,(w//4,h//4),interpolation=cv2.INTER_AREA); return cv2.resize(cv2.GaussianBlur(q,(0,0),s/4),(w,h),interpolation=cv2.INTER_LINEAR)
def grade(x,P=fx.P):      # fx.grade, with the two wide glows done small
    h,w=x.shape[:2]; s=h/720; x=x.astype(np.float32)*np.float32(P['exp']); br=np.clip(x-.75,0,6); x=x+cv2.GaussianBlur(br,(0,0),6*s)*np.float32(.22)+wide(br,20*s)*np.float32(.16)+wide(br,60*s)*np.float32(.12)
    y=fx.aces(x*np.float32(.80)).astype(np.float32); l=y.mean(-1,keepdims=True); y=y+(1-l)**3*np.array([.004,.004,.016],np.float32); y=l+(y-l)*np.float32(1.22); y=np.clip(y,0,1); y=y*(np.float32(.62)+np.float32(.55)*l**np.float32(.6))
    if (h,w) not in _VG: yy,xx=np.mgrid[0:h,0:w]; _VG[h,w]=(1-.30*np.clip(((xx/w-.5)**2*1.9+(yy/h-.5)**2*1.9),0,1)).astype(np.float32)[...,None]
    return np.clip(y*_VG[h,w],0,1)**np.float32(1/2.2)
fx.grade=grade
GL=float(os.environ.get('GL','.21'))
def glare(u): return float(1-(1-GL)*S((u-12.5)/6.2))      # the glade is bright: hold the sun back so the hut and its windows stand out
def hazy(u): return float(1-.55*S((u-12.5)/6.2))
def expo(u): return float(1+.0*S((u-19.5)/6.)+.24*S((u-26.5)/2.5))
def pose(u): return wc.pose(u)
def walk(u0,u1,t,s):      # one moving video frame
    u=(u0+u1)/2; n=1 if abs(u1-u0)<.004 else 3 if abs(u1-u0)<.03 else 5; c=0
    for k in range(n): v=u+(u1-u0)*((k+.5)/n-.5); a,z,b=view(np.r_[pose(v),v],s); c=c+a/n
    if n>1: _,z,b=view(np.r_[pose(u),u],s)
    x=shade(c,z,b,t,glare(u),sun=hazy(u))*expo(u); y=cv2.resize(x,(OW,OH),interpolation=cv2.INTER_CUBIC); return np.maximum(y+.35*(y-cv2.GaussianBlur(y,(0,0),1.2)),0)
_H={}; _C={}
def still(f,i,t):      # a finished picture at a stop, with moving mist, beams and fire
    b=tuple(np.asarray(a,np.float64) for a in cam.basis(Q[i,:5]))
    if f not in _H: o,_,_,z=load(f,b); _H[f]=(o,z)
    o,z=_H[f]; u=Q[i,5]; C=_C.setdefault(f,{}); [_C.pop(q) for q in list(_C) if q not in _H]; x=shade(o,z,b,t,glare(u),64,sun=hazy(u),C=C)*expo(u); return x if x.shape[1]==OW else cv2.resize(x,(OW,OH),interpolation=cv2.INTER_CUBIC)
if __name__=='__main__':
    o=[]
    for a in sys.argv[2:]:
        a=a.split(':'); s='c' if a[2:]==['c'] else 'o'; i=int(a[0]); x=still(H0+f'{s}/{i:03d}.exr',i,float(a[1])) if sys.argv[1]=='at' else walk(float(a[0])-.02,float(a[0])+.02,float(a[1]),s); o.append(cv2.resize((np.clip(fx.grade(x),0,1)[...,::-1]*255).astype(np.uint8),(960,576),interpolation=cv2.INTER_AREA))
    cv2.imwrite(H0+'l.jpg',np.vstack(o),[1,91])
