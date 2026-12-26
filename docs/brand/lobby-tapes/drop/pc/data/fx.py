# God rays, mist, glow and grade. Rays are marched through the scene's real sun shadows + the canopy gaps.
import numpy as np, OpenEXR, numba as nb, math, cv2, cam
def load(f):
    o={}
    for p in OpenEXR.File(f,separate_channels=False).parts:
        for k,v in p.channels.items(): o[k.split('.',1)[-1] if '.' in k else k]=v.pixels.astype(np.float32)
    return o
D=__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/'; _u=lambda n:__import__('lzma').decompress(open(D+n,'rb').read())
GOB=np.frombuffer(_u('gobo2.xz'),np.uint16).reshape(1024,1024).astype(np.float32)/65535*1.0; SC=dict(np.load(D+'shadow_cam.npz')); SH=np.cumsum(np.frombuffer(_u('light.xz'),np.uint8).reshape(2,-1).T.copy().view(np.uint16).reshape(2048,2048),axis=1,dtype=np.uint16); SH=np.where(SH==65535,1e5,SH/800).astype(np.float32)
_g=np.random.default_rng(5); NZ=sum(cv2.GaussianBlur(np.tile(_g.normal(size=(256,256)),(3,3)),(0,0),s)[256:512,256:512]*s*w for s,w in((22,1.),(9,.6),(4,.35))).astype(np.float32); NZ/=NZ.std()
@nb.njit(fastmath=True)
def bil(a,x,y):
    h,w=a.shape; x0=math.floor(x); y0=math.floor(y); fx=x-x0; fy=y-y0; x0=int(x0)%w; y0=int(y0)%h; x1=(x0+1)%w; y1=(y0+1)%h
    return (a[y0,x0]*(1-fx)+a[y0,x1]*fx)*(1-fy)+(a[y1,x0]*(1-fx)+a[y1,x1]*fx)*fy
@nb.njit(parallel=True,fastmath=True)
def march(dep,p,r,U,f,lens,sun,gob,sh,sr,sU,sf,sp,sscale,nz,t,steps,zmax,jit,near):
    H,W=dep.shape; out=np.zeros((H,W),np.float32); n=sh.shape[0]; gn=gob.shape[0]
    for j in nb.prange(H):
        for i in range(W):
            a=(i+.5)/W-.5; b=(.5*H-(j+.5))/W; dx=f[0]*lens+r[0]*a+U[0]*b; dy=f[1]*lens+r[1]*a+U[1]*b; dz=f[2]*lens+r[2]*a+U[2]*b
            q=1/math.sqrt(dx*dx+dy*dy+dz*dz); c=lens*q; dx*=q;dy*=q;dz*=q
            L=min(dep[j,i],zmax)/1.0; acc=0.; o=jit[j%jit.shape[0],i%jit.shape[1]]
            for k in range(steps):
                e0=k/steps; e1=(k+1)/steps; s0=near+(L-near)*e0*e0; s1=near+(L-near)*e1*e1
                if s1<=s0: break
                s=s0+(s1-s0)*o; X=p[0]+dx*s; Y=p[1]+dy*s; Z=p[2]+dz*s
                if Z<-.5: break
                # canopy gap above this point, along the sun direction (gaps sway very slowly)
                kk=(13.0-Z)/sun[2]; gx=X+sun[0]*kk; gy=Y+sun[1]*kk
                gx+=.10*math.sin(1.5707963*t+gy*.35); gy+=.07*math.sin(.7853982*t+gx*.3)
                v=bil(gob,(gx/44.0)*gn-.5,(1-gy/44.0)*gn-.5) if Z<13 else 0.
                if v>.003:
                    ex=X-sp[0]; ey=Y-sp[1]; ez=Z-sp[2]; su=(ex*sr[0]+ey*sr[1]+ez*sr[2])/sscale+.5; sv=.5-(ex*sU[0]+ey*sU[1]+ez*sU[2])/sscale; sd=ex*sf[0]+ey*sf[1]+ez*sf[2]
                    if 0<su<1 and 0<sv<1:
                        lit=0.
                        for qx in(-1.,1.):
                            for qy in(-1.,1.):
                                lit+=.25 if sh[min(n-1,max(0,int(sv*n+qy))),min(n-1,max(0,int(su*n+qx)))]>sd-.12 else 0.
                        v*=lit
                    den=.42*math.exp(-max(Z,0)*.10)*(1+.42*bil(nz,(X+.55*math.sin(.7853982*t)+Z*.5)*11,(Y*.7-Z*1.1+.35*math.cos(.7853982*t))*11))
                    if den>0: acc+=v*den*(s1-s0)*math.exp(-s*.034)
            ph=(1-.55*.55)/(1+.55*.55-2*.55*(dx*sun[0]+dy*sun[1]+dz*sun[2]))**1.5
            out[j,i]=acc*ph
    return out
_j=np.random.default_rng(3).random((64,64)); 
for _ in range(6): _j=_j-cv2.GaussianBlur(np.tile(_j,(3,3)),(0,0),1.5)[64:128,64:128]; _j=np.argsort(np.argsort(_j.ravel())).reshape(64,64)/4096.
JIT=(_j+.5/4096).astype(np.float32)
P=dict(ray=.095,amb=(.020,.036,.036),glow=(1.0,.66,.28),k=.030,exp=1.45)
def aces(x): return np.clip(x*(2.51*x+.03)/(x*(2.43*x+.59)+.14),0,1)
def shade(e,u,t,P=P,steps=56):
    rgb=e['Combined'][...,:3]; m=e['Mist.Z']; m=m if m.ndim==2 else m[...,0]; dep=(np.clip(m,0,1)**2*80).astype(np.float32); H,W=dep.shape
    p,r,U,f=cam.basis(u); LENS=cam.LENS*(16/9)/(W/H)
    g=march(dep,p,r,U,f,LENS,cam.SUN,GOB,SH,SC['r'],SC['U'],SC['f'],SC['p'],float(SC['scale']),NZ,t,steps,60.,JIT,.25)
    s=H/720; g=cv2.bilateralFilter(g,0,.25,2.2*s) if False else cv2.GaussianBlur(g,(0,0),1.3*s)*.75+cv2.GaussianBlur(g,(0,0),3.5*s)*.25
    T=np.exp(-dep*P['k'])[...,None]
    # sunward haze: the mist itself brightens toward the sun
    ii,jj=np.meshgrid((np.arange(W)+.5)/W-.5,(.5*H-np.arange(H)-.5)/W); D=f*LENS+ii[...,None]*r+jj[...,None]*U; D/=np.linalg.norm(D,axis=-1,keepdims=True); cs=np.clip(D@cam.SUN,0,1)[...,None]
    amb=np.array(P['amb'])*(1+.6*cs**2)+np.array(P['glow'])*(.10*cs**5+.30*cs**22)
    x=rgb*T+amb*(1-T)+np.array(P['glow'])*g[...,None]*P['ray']
    return x.astype(np.float32)
def grade(x,P=P):
    H,W=x.shape[:2]; s=H/720; x=x*P['exp']
    br=np.clip(x-.75,0,6); bl=sum(cv2.GaussianBlur(br,(0,0),q*s)*w for q,w in((6,.22),(20,.16),(60,.12))); x=x+bl
    y=aces(x*.80); l=y.mean(-1,keepdims=True)
    y=y+(1-l)**3*np.array([.004,.004,.016]); y=l+(y-l)*1.22; y=np.clip(y,0,1); y=y*(.62+.55*l**.6)
    yy,xx=np.mgrid[0:H,0:W]; v=1-.30*np.clip(((xx/W-.5)**2*1.9+(yy/H-.5)**2*1.9),0,1); y=y*v[...,None]
    return np.clip(y,0,1)**(1/2.2)
def save(f,y): cv2.imwrite(f,(np.clip(y,0,1)[...,::-1]*255+.5).astype(np.uint8))
