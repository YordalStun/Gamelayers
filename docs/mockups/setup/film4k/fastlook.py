# comp4's film look, the same numbers, quicker: the two costly curves come from tables (looked up by the square root, so the dark end stays exact)
import numpy as np,numba as nb,math,cv2
N=8192; _r=np.linspace(0,1,N+2); GA=(_r**(2/2.2)).astype(np.float32); LU=(.62+.55*_r**1.2).astype(np.float32)
@nb.njit(parallel=True,fastmath=True,cache=True)
def look(x,bl,out,GA,LU,ex):      # bl: the glow, a third of the size, spread out here
    H,W=x.shape[:2]; h,w=bl.shape[:2]; f=np.float32; q=f(w/W); N_=f(GA.shape[0]-2); one=f(1.); zero=f(0.)
    for j in nb.prange(H):
        v_=(f(j)+f(.5))*f(h/H)-f(.5); v0=max(0,min(h-1,int(math.floor(v_)))); v1=min(h-1,v0+1); fv=min(max(v_-v0,zero),one); dy=(f(j)/f(H)-f(.5)); dy=dy*dy; y=np.zeros(3,np.float32)
        for i in range(W):
            u=(f(i)+f(.5))*q-f(.5); u0=max(0,min(w-1,int(math.floor(u)))); u1=min(w-1,u0+1); fu=min(max(u-u0,zero),one); l=zero
            for c in range(3):
                b=(bl[v0,u0,c]*(one-fu)+bl[v0,u1,c]*fu)*(one-fv)+(bl[v1,u0,c]*(one-fu)+bl[v1,u1,c]*fu)*fv
                a=max(max(x[j,i,c],zero)*ex+b,zero)*f(.80); a=min(max(a*(f(2.51)*a+f(.03))/(a*(f(2.43)*a+f(.59))+f(.14)),zero),one); y[c]=a; l+=a
            l/=f(3.); g=(one-l); g=g*g*g; y[0]+=g*f(.004); y[1]+=g*f(.004); y[2]+=g*f(.016)
            s=math.sqrt(l)*N_; k=int(s); s-=k; t=LU[k]*(one-f(s))+LU[k+1]*f(s); dx=f(i)/f(W)-f(.5); t*=one-f(.30)*min(max((dx*dx+dy)*f(1.9),zero),one)
            for c in range(3):
                z=min(max(min(max(l+(y[c]-l)*f(1.22),zero),one)*t,zero),one); s=math.sqrt(z)*N_; k=int(s); s-=k; out[j,i,2-c]=int((GA[k]*(one-f(s))+GA[k+1]*f(s))*f(65535.)+f(.5))
def grade16(C,x):      # straight to 16 bits a colour, blue first
    ex=C.P['exp']; br=cv2.resize(x,(1280,768),interpolation=cv2.INTER_AREA) if False else C.small(np.clip(x*np.float32(ex)-np.float32(.75),0,6)); s=768/720; bl=sum(cv2.GaussianBlur(br,(0,0),q*s)*w for q,w in((6,.22),(20,.16),(60,.12))).astype(np.float32); o=np.empty((x.shape[0],x.shape[1],3),np.uint16); look(x.astype(np.float32),bl,o,GA,LU,np.float32(ex)); return o
@nb.njit(parallel=True,fastmath=True,cache=True)
def shine(x,ex,q,out):      # the bright parts, a third of the size
    h,w=out.shape[:2]; k=np.float32(1./(q*q))
    for j in nb.prange(h):
        for i in range(w):
            for c in range(3):
                s=np.float32(0.)
                for v in range(q):
                    for u in range(q): s+=min(max(x[j*q+v,i*q+u,c]*ex-np.float32(.75),np.float32(0.)),np.float32(6.))
                out[j,i,c]=s*k
def grade16(C,x):
    ex=np.float32(C.P['exp']); br=np.empty((768,1280,3),np.float32); shine(x,ex,x.shape[1]//1280,br); s=768/720; bl=sum(cv2.GaussianBlur(br,(0,0),q*s)*w for q,w in((6,.22),(20,.16),(60,.12))).astype(np.float32); o=np.empty((x.shape[0],x.shape[1],3),np.uint16); look(x,bl,o,GA,LU,ex); return o
@nb.njit(parallel=True,fastmath=True,cache=True)
def light(raw,out,off,TB):      # the file's 16 bits back to light (fromvideo.py), from a table
    H,W=raw.shape[:2]
    for j in nb.prange(H):
        for i in range(W):
            for c in range(3): s=max(np.float32(raw[j,i,c])-off[c],np.float32(0.)); k=int(s); s-=k; out[j,i,c]=TB[k]*(np.float32(1.)-s)+TB[k+1]*s
TB=((np.exp2(np.arange(65640,dtype=np.float64)*(np.log2(1+50.*60.)/65535))-1)/50.).astype(np.float32)
def ground(C,n,OFF=None):
    import fromvideo as F; r=C.BACK.raw(n); o=np.empty(r.shape,np.float32); light(r,o,F.OFF,TB); return o
def blur(a,s):      # a very soft blur, worked out small
    q=4 if s>=40 else 2 if s>=12 else 1
    if q==1: return cv2.GaussianBlur(a,(0,0),s)
    b=cv2.resize(a,(a.shape[1]//q,a.shape[0]//q),interpolation=cv2.INTER_AREA); return cv2.resize(cv2.GaussianBlur(b,(0,0),math.sqrt(s*s-(q*q-1)/12-q*q/8)/q),(a.shape[1],a.shape[0]),interpolation=cv2.INTER_CUBIC)
def grade16(C,x):
    ex=np.float32(C.P['exp']); br=np.empty((768,1280,3),np.float32); shine(x,ex,x.shape[1]//1280,br); s=768/720; bl=sum(blur(br,q*s)*np.float32(w) for q,w in((6,.22),(20,.16),(60,.12))); o=np.empty((x.shape[0],x.shape[1],3),np.uint16); look(x,bl.astype(np.float32),o,GA,LU,ex); return o
