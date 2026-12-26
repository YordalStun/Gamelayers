# Turns a rendered place into living water: colour lost with distance, moving light nets on everything, shafts from the surface, drifting specks
import numpy as np,cv2,OpenEXR,numba as nb,math,spots,os,waves
def load(f):       # f = pl/<place>: soft light and sunlight apart, so moving light only falls where the sun really reaches
    a=load1(f+'_a.exr'); a['S']=load1(f+'_s.exr')['C'] if os.path.exists(f+'_s.exr') else a['C']*0; return a
def load1(f):
    o={}
    for p in OpenEXR.File(f,separate_channels=False).parts:
        for k,v in p.channels.items(): o[k.split('.',1)[-1] if '.' in k else k]=v.pixels.astype(np.float32)
    C=o['Combined'][...,:3]; m=o['Mist.Z']; m=m if m.ndim==2 else m[...,0]; N=np.stack([o['Normal.'+a] if o['Normal.'+a].ndim==2 else o['Normal.'+a][...,0] for a in 'XYZ'],-1)
    return dict(C=C,D=np.clip(m,1e-4,1)**2*80,N=N)
def fit(e,w,h): return {k:cv2.resize(v,(w,h),interpolation=cv2.INTER_AREA if v.shape[1]>w else cv2.INTER_LINEAR) for k,v in e.items()}
SUN=np.array([-.22,.40,.89]); SUN/=np.linalg.norm(SUN)
# per place: how fast each colour is lost, the water's own colour looking down / level / up, light nets, shafts, depth of the surface above, exposure
W=dict(lib=dict(k=(.135,.050,.040),lo=(.004,.058,.105),mid=(.011,.138,.220),hi=(.042,.285,.385),net=1.,ray=.50,top=5.2,ex=1.30,sun=.8,spec=1.),
 game=dict(k=(.120,.046,.036),lo=(.003,.045,.085),mid=(.008,.115,.190),hi=(.030,.27,.37),net=1.,ray=.42,top=8.,ex=1.45,sun=.7,spec=1.),
 match=dict(k=(.17,.062,.046),lo=(.001,.014,.026),mid=(.003,.042,.066),hi=(.007,.11,.155),net=.7,ray=.34,top=17.,ex=1.75,sun=.4,spec=1.2),
 crew=dict(k=(.15,.085,.070),lo=(.0008,.0045,.008),mid=(.001,.007,.014),hi=(.001,.009,.020),net=0.,ray=0.,top=60.,ex=1.55,sun=0.,spec=1.3),
 set=dict(k=(.120,.044,.034),lo=(.002,.036,.078),mid=(.006,.100,.190),hi=(.030,.265,.40),net=1.,ray=.55,top=9.5,ex=1.30,sun=.8,spec=1.))
_L={}
def tables():
    if not _L: _L.update(near=np.load(waves.PRE+'near.npy',mmap_mode='r'),deep=np.load(waves.PRE+'deep.npy',mmap_mode='r'),slope=np.load(waves.PRE+'slope.npy',mmap_mode='r'))
    return _L
_F={}
def lightmaps(t):
    i=int(round(t*waves.FR/waves.LP))%waves.FR
    if i not in _F:
        if len(_F)>3: _F.pop(next(iter(_F)))
        T=tables(); a,b=np.array(T['near'][i],np.float32),np.array(T['deep'][i],np.float32); n=b.shape[0]; w=lambda x,q:cv2.GaussianBlur(cv2.copyMakeBorder(x,64,64,64,64,cv2.BORDER_WRAP),(0,0),q)[64:-64,64:-64]; ra=cv2.resize(np.clip(.6*w(b,5)+.4*w(b,16),0,9),(n//2,n//2),interpolation=cv2.INTER_AREA); _F[i]=(a,b,ra,np.array(T['slope'][i],np.float32))
    return _F[i]
@nb.njit(fastmath=True,cache=True)
def tap(m,x,y):
    n=m.shape[0]; a=(x/16.*n-.5)%n; b=(y/16.*n-.5)%n; i=int(a); j=int(b); u=a-i; v=b-j; i%=n; j%=n; i1=(i+1)%n; j1=(j+1)%n; return (m[j,i]*(1-u)+m[j,i1]*u)*(1-v)+(m[j1,i]*(1-u)+m[j1,i1]*u)*v
@nb.njit(parallel=True,fastmath=True,cache=True)
def nets(D,p,r,U,f,L,sun,top,A,B):
    H,Wd=D.shape; o=np.ones((H,Wd),np.float32)
    for j in nb.prange(H):
        for i in range(Wd):
            if D[j,i]>40: continue
            a=(i+.5-Wd/2)/L; b=(H/2-j-.5)/L; dx=f[0]+r[0]*a+U[0]*b; dy=f[1]+r[1]*a+U[1]*b; dz=f[2]+r[2]*a+U[2]*b; q=D[j,i]/math.sqrt(dx*dx+dy*dy+dz*dz); X=p[0]+dx*q; Y=p[1]+dy*q; Z=p[2]+dz*q; h=top-Z; k=h/sun[2]; x=X+sun[0]*k; y=Y+sun[1]*k
            m=min(1.,max(0.,(h-3.2)/3.6)); c=tap(A,x,y)*(1-m)+tap(B,x,y)*m; F=math.exp(-max(0.,D[j,i]-5.)*.045); o[j,i]=1+(c-1)*F*(1/(1+max(0.,h-8)*.10))
    return o
@nb.njit(parallel=True,fastmath=True,cache=True)
def shafts(D,p,r,U,f,L,sun,top,R,steps,zmax):     # the same bent sunlight, seen in the water itself
    H,Wd=D.shape; o=np.zeros((H,Wd),np.float32)
    for j in nb.prange(H):
        for i in range(Wd):
            a=(i+.5-Wd/2)/L; b=(H/2-j-.5)/L; dx=f[0]+r[0]*a+U[0]*b; dy=f[1]+r[1]*a+U[1]*b; dz=f[2]+r[2]*a+U[2]*b; q=1/math.sqrt(dx*dx+dy*dy+dz*dz); dx*=q; dy*=q; dz*=q; E=min(D[j,i],zmax)
            if dz>.01: E=min(E,(top-p[2])/dz)
            s=0.; jt=((i*37+j*91)%64)/64.
            for k in range(steps):
                e=(k+jt)/steps; d=E*e**1.6; w=E*1.6*e**.6/steps; X=p[0]+dx*d; Y=p[1]+dy*d; Z=p[2]+dz*d; h=(top-Z)/sun[2]; v=max(0.,tap(R,X+sun[0]*h,Y+sun[1]*h)-.92); s+=v*w*math.exp(-d*.075-(top-Z)*.085)
            g=max(0.,dx*sun[0]+dy*sun[1]+dz*sun[2]); o[j,i]=s*(.45+1.1*g**4)
    return o
@nb.njit(parallel=True,fastmath=True,cache=True)
def ceiling(D,p,r,U,f,L,sun,top,S):     # the surface from below: sky through the tilted faces of waves, a dark mirror everywhere else
    H,Wd=D.shape; o=np.zeros((H,Wd,3),np.float32); ss=3
    for j in nb.prange(H):
        for i in range(Wd):
            A0=0.;A1=0.;A2=0.
            for q in range(ss*ss):
                a=(i+(q%ss+.5)/ss-Wd/2)/L; b=(H/2-j-(q//ss+.5)/ss)/L; dx=f[0]+r[0]*a+U[0]*b; dy=f[1]+r[1]*a+U[1]*b; dz=f[2]+r[2]*a+U[2]*b; n=1/math.sqrt(dx*dx+dy*dy+dz*dz); dx*=n; dy*=n; dz*=n
                if dz<.012: continue
                e=(top-p[2])/dz
                if e>D[j,i]: continue
                x=p[0]+dx*e; y=p[1]+dy*e; gx=tap(S[:,:,0],x,y)*2.6; gy=tap(S[:,:,1],x,y)*2.6; n=1/math.sqrt(1+gx*gx+gy*gy); nx=-gx*n; ny=-gy*n; nz=n; c=dx*nx+dy*ny+dz*nz; s2=1.777*(1-c*c); fade=math.exp(-e*.060)
                if s2<1 and c>0:
                    ct=math.sqrt(1-s2); k=ct-1.333*c; tx=1.333*dx+k*nx; ty=1.333*dy+k*ny; tz=1.333*dz+k*nz; F=min(1.,ct*1.25); F=F*F*(3-2*F); g=max(0.,tx*-.30+ty*.55+tz*.78); sk=F*(.45+.45*tz+1.0*g**10+7.*g**120); A0+=sk*fade
                rx=dz-2*c*nz; A1+=fade; A2+=fade*max(0.,-rx)
            o[j,i,0]=A0/(ss*ss); o[j,i,1]=A1/(ss*ss); o[j,i,2]=A2/(ss*ss)
    return o
def aces(x): return np.clip(x*(2.51*x+.03)/(x*(2.43*x+.59)+.14),0,1)
_g=np.random.default_rng(2); NS=520; SP=_g.uniform(size=(NS,3)); SF=_g.uniform(0,6.28,(NS,4)); SB=_g.uniform(.25,1,NS)**2
def view(q,w,h): p,r,U,f=spots.basis(q); return p.astype(np.float32),r.astype(np.float32),U.astype(np.float32),f.astype(np.float32),float(spots.LENS*16/9*h)
def specks(x,D,q,t,c,LP):      # "marine snow": tiny bits drifting, period LP so clips loop
    h,w=x.shape[:2]; p,r,U,f,L=view(q,w,h); k=2*np.pi/LP; X=np.stack([(SP[:,0]-.5)*7+.22*np.sin(k*t+SF[:,0]),.6+SP[:,1]**1.5*6,(SP[:,2]-.45)*4.4+.16*np.sin(k*t+SF[:,1])+.05*np.sin(2*k*t+SF[:,2])],1); a=X[:,0]/X[:,1]*L+w/2; b=h/2-X[:,2]/X[:,1]*L; A=np.zeros((h,w),np.float32)
    for i in np.where((a>1)&(a<w-2)&(b>1)&(b<h-2))[0]:
        if D[int(b[i]),int(a[i])]<X[i,1]: continue
        s=np.clip(1.5*h/720/X[i,1]*2,.5,3.4*h/720); cv2.circle(A,(int(a[i]*16),int(b[i]*16)),int(s*16),float(SB[i]*min(1,1.1/s)*math.exp(-X[i,1]*.16)),-1,cv2.LINE_AA,4)
    A=cv2.GaussianBlur(A,(0,0),.7*h/720+.2); return x+A[...,None]*np.array(c)
def water(k,e,q,t,LP=8.,glow=1.,extra=None):   # linear light, RGB
    P=W[k]; tw=2*np.pi*t/LP; D=e['D']; h,w=D.shape; p,r,U,f,L=view(q,w,h); i,j=np.meshgrid((np.arange(w)+.5-w/2)/L,(h/2-np.arange(h)-.5)/L); d=f+i[...,None]*r+j[...,None]*U; d/=np.linalg.norm(d,axis=-1,keepdims=True); up=d[...,2:3]
    lo,mi,hi=[np.array(P[a],np.float32) for a in('lo','mid','hi')]; u=np.clip(up*2.0,0,1)**1.3; a=np.where(up<0,mi+(lo-mi)*np.clip(-up*2.0,0,1),mi+(hi-mi)*u); sn=SUN.astype(np.float32); Dd=D.astype(np.float32)
    cs=np.clip((d*SUN).sum(-1,keepdims=True),0,1); a=a*(1+P['sun']*(.30*cs**4+1.1*cs**14)); C=e['C'].astype(np.float32); N1_,N2_,RA,SL=lightmaps(t) if P['net'] else (0,0,0,0)
    if P['net']: C=C+e['S']*(1+P['net']*(nets(Dd,p,r,U,f,L,sn,P['top'],N1_,N2_)-1))[...,None]
    T=np.exp(-D[...,None]*np.array(P['k'],np.float32)); far=(D[...,None]>78); x=np.where(far,a,C*T+a*(1-T)).astype(np.float32)
    if P['top']<12: c=ceiling(Dd,p,r,U,f,L,sn,P['top'],SL); x=x+c[...,:1]*(hi*1.9+np.array([.05,.10,.10],np.float32))-x*np.clip(c[...,1:2]-c[...,2:3]*.8,0,1)*.30
    if P['ray']: S_=cv2.resize(shafts(cv2.resize(Dd,(w//2,h//2),interpolation=cv2.INTER_NEAREST),p,r,U,f,L/2,sn,P['top'],RA,44,30.),(w,h)); S_=cv2.GaussianBlur(S_,(0,0),1.6*h/720); x=x+S_[...,None]*(a*.9+np.array([.03,.12,.13],np.float32)*P['sun'])*P['ray']
    if extra: x=extra(x,D,a)
    return specks(x,D,q,t,np.array(P['mid'])*1.3*P['spec']+(.010,.02,.022) if k!='crew' else (.045,.045,.045),LP)
def fb(a,s):      # wide soft blur, done small
    k=max(1,int(s/3)); h,w=a.shape[:2]
    return cv2.resize(cv2.GaussianBlur(cv2.resize(a,(max(1,w//k),max(1,h//k)),interpolation=cv2.INTER_AREA),(0,0),s/k),(w,h),interpolation=cv2.INTER_LINEAR)
GR=np.random.default_rng(8).normal(size=(7,1100,1950)).astype(np.float32) if not os.environ.get("HQ") else np.random.default_rng(8).normal(size=(4,1440,2560)).astype(np.float32)
def grade(x,ex=1.1):
    h,w=x.shape[:2]; s=h/720; x=x*ex; b=np.clip(x-.7,0,6); x=x+sum(fb(b.astype(np.float32),q*s)*k for q,k in((6,.25),(22,.18),(64,.14))); y=aces(x*.85); l=y.mean(-1,keepdims=True); y=l+(y-l)*1.02; yy,xx=np.mgrid[0:h,0:w]; return np.clip(y*(1-.28*np.clip(((xx/w-.5)**2+(yy/h-.5)**2)*1.9,0,1))[...,None],0,1)**(1/2.2)+GR[(int(abs(float(x[h//2,w//2,1]))*1e6))%len(GR)][:h,:w,None]*.0065
if __name__=='__main__':
    import sys; R=[]
    for k in (sys.argv[2:] or 'lib game match crew set'.split()):
        e=load(f'{sys.argv[1]}/{k}'); y=grade(water(k,e,spots.P[k],1.),W[k]['ex']); R.append((y[...,::-1]*255).astype(np.uint8))
    R+=[R[0]*0]*(len(R)%2); cv2.imwrite('t/look1.png',np.vstack([np.hstack(R[i:i+2]) for i in range(0,len(R),2)]))
