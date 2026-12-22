# The walk: any point along the path, at any moment, from the pictures in w1/ (one every 15 cm) and their depth.
import os,sys; os.environ.setdefault('NUMBA_NUM_THREADS','1'); D0=os.path.dirname(os.path.abspath(__file__))+'/'; os.chdir(D0+'../forest'); sys.path.insert(0,'.')
import numpy as np,cv2,glob,numba as nb,fx,cam,spots; cv2.setNumThreads(1)
fx.GOB=np.load(D0+'gobo2.npy').astype(np.float32); _s=[v for k,v in fx.load(D0+'shadow2.exr').items() if 'Depth' in k or k=='Z'][0]; _s=_s if _s.ndim==2 else _s[...,0]; fx.SH=np.where(_s>1e5,1e5,_s).astype(np.float32)
Q=np.load(D0+'walk.npy'); LEN=float(Q[-1,5]); W,H=960,576; L=cam.LENS*16/9*H; OW,OH=1280,768
HAVE=np.array(sorted(int(os.path.basename(f)[:3]) for f in glob.glob(D0+'w1/*.exr'))); HU=Q[HAVE,5] if len(HAVE) else None
S=lambda x:np.clip(x,0,1)**2*(3-2*np.clip(x,0,1))
def pose(u): return np.array([np.interp(u,Q[:,5],Q[:,k]) for k in range(5)])
def misted(c,m,side=False):      # colour as it gets through the mist, and how much gets through. A pixel that is half leaf, half sky gets each half's own share: no pale outlines
    m=np.clip(m,1e-4,1).astype(np.float32); T=lambda a:np.exp(-a*a*80*fx.P['k']); lo,hi,sky=m.copy(),m.copy(),c.copy()
    for y in range(-2,3):
        for x in range(-2,3):
            if (x or y) and x*x+y*y<=5: q=np.roll(m,(y,x),(0,1)); lo=np.minimum(lo,q); g=q>hi; hi=np.where(g,q,hi); sky=np.where(g[...,None],np.roll(c,(y,x),(0,1)),sky)
    w=S((hi-lo-.05)/.10); far=np.clip((m-lo)/np.maximum(hi-lo,1e-4),0,1); sh=np.minimum(sky*far[...,None],c); two=(c-sh)*T(lo)[...,None]+sh*T(hi)[...,None]; tt=T(lo)*(1-far)+T(hi)*far; t=T(m)
    o=np.dstack([c*t[...,None]*(1-w[...,None])+two*w[...,None],t*(1-w)+tt*w]).astype(np.float32)
    if not side: return o
    e=w>.3; near=np.where(e,np.where(far<.6,lo,hi),m); return o,(near**2*80).astype(np.float32),np.where(e&(far>=.6),.02,1.).astype(np.float32)      # half-and-half pixels belong to one side; the far side's are only used when nothing cleaner is known
_E={}
def src(i):
    if i not in _E:
        while len(_E)>3: _E.pop(next(iter(_E)))
        e=fx.load(D0+f'w1/{i:03d}.exr'); m=e['Mist.Z']; o,d,k=misted(np.minimum(e['Combined'][...,:3],12.).astype(np.float32),m if m.ndim==2 else m[...,0],True); _E[i]=(o,d,tuple(np.asarray(a,np.float64) for a in cam.basis(Q[i,:5])),k)
    return _E[i]
@nb.njit(fastmath=True)
def splat(z,p0,r0,U0,f0,p,r,U,f,L,out):      # where everything seen in one picture lands for the new camera: nearest wins
    h,w=z.shape
    for j in range(h):
        for i in range(w):
            a=(i+.5-w/2)/L; b=(h/2-j-.5)/L; dx=f0[0]+a*r0[0]+b*U0[0]; dy=f0[1]+a*r0[1]+b*U0[1]; dz=f0[2]+a*r0[2]+b*U0[2]; q=z[j,i]/np.sqrt(dx*dx+dy*dy+dz*dz); X=p0[0]+dx*q-p[0]; Y=p0[1]+dy*q-p[1]; Z=p0[2]+dz*q-p[2]; c=X*f[0]+Y*f[1]+Z*f[2]
            if c<.08: continue
            x=(X*r[0]+Y*r[1]+Z*r[2])/c*L+w/2-.5; y=h/2-(X*U[0]+Y*U[1]+Z*U[2])/c*L-.5; d=np.sqrt(X*X+Y*Y+Z*Z); x0=int(np.floor(x)); y0=int(np.floor(y))
            for v in range(2):
                for u in range(2):
                    if 0<=y0+v<h and 0<=x0+u<w and d<out[y0+v,x0+u]: out[y0+v,x0+u]=d
def fill(d):      # gaps opened up by the movement show what's behind
    for _ in range(12):
        m=d>900
        if not m.any(): break
        k=np.where(m,-1,d).astype(np.float32); g=cv2.dilate(k,np.ones((3,3),np.uint8)); d=np.where(m&(g>0),g,d)
    d[d>900]=60; return d.astype(np.float32)
_j,_i=np.mgrid[0:H,0:W].astype(np.float32); _A=(_i+.5-W/2)/L; _B=(H/2-_j-.5)/L
def view(q):      # colour and distance for camera q
    u=q[5]; k=int(np.clip(np.searchsorted(HU,u),1,len(HU)-1)); ab=[HAVE[k-1],HAVE[k]]; t=float(np.clip((u-HU[k-1])/(HU[k]-HU[k-1]),0,1)); b=tuple(np.asarray(a,np.float64) for a in cam.basis(q[:5])); p,r,U,f=b; z=np.full((H,W),1e3,np.float32); S0=[src(int(i)) for i in ab]
    for s in S0: splat(s[1],*s[2],p,r,U,f,L,z)
    m=cv2.medianBlur(z,3); z=np.where((z>900)|(z>m*1.25),m,z); z=fill(z); V=(f+_A[...,None]*r+_B[...,None]*U); V/=np.linalg.norm(V,axis=-1,keepdims=True); X=(p+V*z[...,None]); C=0; N=0
    for s,w in zip(S0,(1-t,t)):
        c,zs,(p0,r0,U0,f0),kk=s; Y=X-p0; cz=np.maximum(Y@f0,.05); mx=((Y@r0)/cz*L+W/2-.5).astype(np.float32); my=(H/2-(Y@U0)/cz*L-.5).astype(np.float32); d=np.linalg.norm(Y,axis=-1); g=cv2.remap(zs,mx,my,cv2.INTER_NEAREST,borderMode=cv2.BORDER_CONSTANT,borderValue=0)
        inside=(mx>0)&(mx<W-1)&(my>0)&(my<H-1); cf=(np.exp(-np.abs(g-d)/(.035*d+.02))*inside*cv2.remap(kk,mx,my,cv2.INTER_NEAREST,borderMode=cv2.BORDER_REPLICATE)+1e-3*inside+1e-6)*(w+.02); C=C+np.maximum(cv2.remap(c,mx,my,cv2.INTER_CUBIC,borderMode=cv2.BORDER_REPLICATE),cv2.remap(cv2.erode(c,np.ones((3,3),np.uint8)),mx,my,cv2.INTER_NEAREST,borderMode=cv2.BORDER_REPLICATE))*cf[...,None]; N=N+cf
    return (C/N[...,None]).astype(np.float32),z,b
def lit(rgb,z,b,t,ray=1.,steps=64):      # mist and sunbeams, worked out for the exact camera
    p,r,U,f=b; P=fx.P; T=np.clip(rgb[...,3:],1e-4,1); rgb=rgb[...,:3]; z=np.clip(-np.log(T[...,0])/P['k'],.05,80).astype(np.float32); g=fx.march(z,p,r,U,f,cam.LENS*(16/9)/(W/H),cam.SUN,fx.GOB,fx.SH,fx.SC['r'],fx.SC['U'],fx.SC['f'],fx.SC['p'],float(fx.SC['scale']),fx.NZ,t,steps,60.,fx.JIT,.25); s=H/720; g=cv2.GaussianBlur(g,(0,0),1.3*s)*.75+cv2.GaussianBlur(g,(0,0),3.5*s)*.25
    V=(f+_A[...,None]*r+_B[...,None]*U); V/=np.linalg.norm(V,axis=-1,keepdims=True); cs=np.clip(V@cam.SUN,0,1)[...,None]; A=np.array(P['amb'])*(1+.6*cs**2)+np.array(P['glow'])*(.10*cs**5+.30*cs**22)
    return (rgb+A*(1-T)+np.array(P['glow'])*g[...,None]*P['ray']*ray).astype(np.float32)
def glare(u): return float(1-.34*S((u-6.)/7.)-.30*S((u-13.)/6.))      # the glade is bright: hold the beams back as we come closer
def walk(u0,u1,t):      # one moving video frame: the camera goes from u0 to u1 while the shutter is open
    u=(u0+u1)/2; n=1 if abs(u1-u0)<.004 else 3 if abs(u1-u0)<.03 else 5; c=0
    for k in range(n): v=u+(u1-u0)*((k+.5)/n-.5); q=np.r_[pose(v),v]; a,z,b=view(q); c=c+a/n; 
    if n>1: _,z,b=view(np.r_[pose(u),u])
    x=lit(c,z,b,t,glare(u)); y=cv2.resize(x,(OW,OH),interpolation=cv2.INTER_CUBIC); return np.maximum(y+.35*(y-cv2.GaussianBlur(y,(0,0),1.2)),0)
if __name__=='__main__':
    import time; o=[]; t0=time.time()
    for a in sys.argv[1:]: a=float(a); x=walk(a-.02,a+.02,a*.4); o.append((np.clip(fx.grade(x),0,1)[...,::-1]*255).astype(np.uint8)); print(a,round(time.time()-t0,1),flush=True)
    o=[cv2.resize(a,(960,576),interpolation=cv2.INTER_AREA) for a in o]; o+=[o[-1]*0]*(len(o)%2); cv2.imwrite(D0+'l2.jpg',np.vstack([np.hstack(o[i:i+2]) for i in range(0,len(o),2)]),[1,90])
