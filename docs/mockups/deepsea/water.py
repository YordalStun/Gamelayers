# Turns a rendered place into living water: colour lost with distance, moving light nets on everything, shafts from the surface, drifting specks
import numpy as np,cv2,OpenEXR,numba as nb,math,spots
def load(f):
    o={}
    for p in OpenEXR.File(f,separate_channels=False).parts:
        for k,v in p.channels.items(): o[k.split('.',1)[-1] if '.' in k else k]=v.pixels.astype(np.float32)
    C=o['Combined'][...,:3]; m=o['Mist.Z']; m=m if m.ndim==2 else m[...,0]; N=np.stack([o['Normal.'+a] if o['Normal.'+a].ndim==2 else o['Normal.'+a][...,0] for a in 'XYZ'],-1)
    return dict(C=C,D=np.clip(m,1e-4,1)**2*80,N=N)
def fit(e,w,h): return {k:cv2.resize(v,(w,h),interpolation=cv2.INTER_AREA if v.shape[1]>w else cv2.INTER_LINEAR) for k,v in e.items()}
SUN=np.array([-.22,.40,.89]); SUN/=np.linalg.norm(SUN)
# per place: how fast each colour is lost, the water's own colour looking down / level / up, light nets, shafts, depth of the surface above, exposure
W=dict(lib=dict(k=(.110,.045,.036),lo=(.010,.11,.17),mid=(.028,.24,.33),hi=(.15,.58,.64),net=1.15,ray=.55,top=5.5,ex=1.10,sun=1.,spec=1.),
 game=dict(k=(.085,.042,.034),lo=(.004,.065,.13),mid=(.012,.17,.29),hi=(.06,.46,.60),net=.95,ray=.42,top=9.,ex=1.15,sun=.8,spec=1.),
 match=dict(k=(.20,.075,.055),lo=(.001,.016,.032),mid=(.003,.045,.080),hi=(.008,.12,.19),net=.12,ray=.16,top=26.,ex=1.35,sun=.35,spec=1.3),
 crew=dict(k=(.16,.10,.075),lo=(.0015,.008,.018),mid=(.002,.014,.032),hi=(.003,.022,.050),net=0.,ray=0.,top=60.,ex=1.25,sun=0.,spec=1.2),
 set=dict(k=(.10,.040,.030),lo=(.003,.05,.13),mid=(.008,.14,.28),hi=(.07,.42,.60),net=.5,ray=.60,top=8.,ex=1.05,sun=1.,spec=1.))
@nb.njit(fastmath=True,cache=True)
def net(x,y,t):      # the bright, wandering lines sunlight draws under waves
    # cheap ridged form: three crossing warped waves
    a=x+.42*math.sin(1.7*y+t)+.22*math.sin(2.9*x-t*2); b=y+.42*math.sin(1.5*x-t)+.22*math.sin(3.1*y+t*2)
    s=abs(math.sin(a*1.9+.6*math.sin(b*1.3+t)))*.5+abs(math.sin(b*2.1+.6*math.sin(a*1.4-t)))*.5; u=abs(math.sin((a+b)*1.3+t)); v=min(s,u*.8+.2)
    return (1-v)**5*3.2
@nb.njit(parallel=True,fastmath=True,cache=True)
def nets(D,N,p,r,U,f,L,sun,top,t):
    H,Wd=D.shape; o=np.zeros((H,Wd),np.float32)
    for j in nb.prange(H):
        for i in range(Wd):
            a=(i+.5-Wd/2)/L; b=(H/2-j-.5)/L; dx=f[0]+r[0]*a+U[0]*b; dy=f[1]+r[1]*a+U[1]*b; dz=f[2]+r[2]*a+U[2]*b; q=D[j,i]/math.sqrt(dx*dx+dy*dy+dz*dz); X=p[0]+dx*q; Y=p[1]+dy*q; Z=p[2]+dz*q; k=(top-Z)/sun[2]
            nl=max(0.,N[j,i,0]*sun[0]+N[j,i,1]*sun[1]+N[j,i,2]*sun[2]); o[j,i]=net(X+sun[0]*k,Y+sun[1]*k,t)*nl
    return o
@nb.njit(parallel=True,fastmath=True,cache=True)
def shafts(D,p,r,U,f,L,sun,top,t,steps,zmax):     # the same light, seen in the water itself
    H,Wd=D.shape; o=np.zeros((H,Wd),np.float32)
    for j in nb.prange(H):
        for i in range(Wd):
            a=(i+.5-Wd/2)/L; b=(H/2-j-.5)/L; dx=f[0]+r[0]*a+U[0]*b; dy=f[1]+r[1]*a+U[1]*b; dz=f[2]+r[2]*a+U[2]*b; q=1/math.sqrt(dx*dx+dy*dy+dz*dz); dx*=q; dy*=q; dz*=q; E=min(D[j,i],zmax)
            if dz>.01: E=min(E,(top-p[2])/dz)
            s=0.; jt=((i*37+j*91)%64)/64.
            for k in range(steps):
                e=(k+jt)/steps; d=.6+(E-.6)*e*e if E>.6 else E*e; w=(E-.6)*2*e/steps if E>.6 else 0.; X=p[0]+dx*d; Y=p[1]+dy*d; Z=p[2]+dz*d; h=(top-Z)/sun[2]; x=X+sun[0]*h; y=Y+sun[1]*h
                v=math.sin(x*1.35+.7*math.sin(y*.9+t)+t)+math.sin(x*.62-y*.8+1.3*math.sin(y*.35-t)-t)+math.sin(x*2.3+y*1.1+t)*.6; v=max(0.,v-.75); s+=v*v*w*math.exp(-d*.055-(top-Z)*.05)
            g=max(0.,dx*sun[0]+dy*sun[1]+dz*sun[2]); o[j,i]=s*(.35+.9*g**3)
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
    lo,mi,hi=[np.array(P[a],np.float32) for a in('lo','mid','hi')]; s=np.clip(up*2.0,0,1)**1.15; a=np.where(up<0,mi+(lo-mi)*np.clip(-up*2.2,0,1),mi+(hi-mi)*s)
    cs=np.clip((d*SUN).sum(-1,keepdims=True),0,1); a=a*(1+P['sun']*(.35*cs**4+1.5*cs**14)); C=e['C']
    if P['net']: C=C*(.62+P['net']*nets(D.astype(np.float32),e['N'].astype(np.float32),p,r,U,f,L,SUN.astype(np.float32),P['top'],tw)[...,None]*np.array([1.05,1.08,.95]))
    T=np.exp(-D[...,None]*np.array(P['k'],np.float32)); far=(D[...,None]>78); x=np.where(far,a,C*T+a*(1-T))
    if P['ray']: 
        S=cv2.resize(shafts(cv2.resize(D,(w//2,h//2),interpolation=cv2.INTER_NEAREST).astype(np.float32),p,r,U,f,L/2,SUN.astype(np.float32),P['top'],tw,26,34.),(w,h)); S=cv2.GaussianBlur(S,(0,0),2.2*h/720); x=x+S[...,None]*(a*.55+np.array([.05,.16,.17])*P['sun'])*P['ray']
    # the surface itself, seen from below, shimmering
    if P['top']<12:
        z=np.where(up[...,0]>.03,(P['top']-p[2])/np.maximum(up[...,0],.03),1e3); X=p[0]+d[...,0]*z; Y=p[1]+d[...,1]*z; v=np.sin(X*1.7+.8*np.sin(Y*1.1+tw)+tw)+np.sin(Y*2.1-X*.6+.7*np.sin(X*.9-tw)-tw)+.6*np.sin(X*3.9+Y*2.3+2*tw); m=np.clip(v*.5,0,2)**2*np.exp(-z*.075)*(z<D); x=x+cv2.GaussianBlur(m.astype(np.float32),(0,0),1.4*h/720)[...,None]*hi*.8*P['sun']
    if extra: x=extra(x,D,a)
    return specks(x,D,q,t,np.array(P['mid'])*1.6*P['spec']+(.010,.02,.022) if k!='crew' else (.05,.035,.03),LP)
def fb(a,s):      # wide soft blur, done small
    k=max(1,int(s/3)); h,w=a.shape[:2]
    return cv2.resize(cv2.GaussianBlur(cv2.resize(a,(max(1,w//k),max(1,h//k)),interpolation=cv2.INTER_AREA),(0,0),s/k),(w,h),interpolation=cv2.INTER_LINEAR)
def grade(x,ex=1.1):
    h,w=x.shape[:2]; s=h/720; x=x*ex; b=np.clip(x-.7,0,6); x=x+sum(fb(b.astype(np.float32),q*s)*k for q,k in((6,.25),(22,.18),(64,.14))); y=aces(x*.85); l=y.mean(-1,keepdims=True); y=l+(y-l)*1.12; yy,xx=np.mgrid[0:h,0:w]; return np.clip(y*(1-.28*np.clip(((xx/w-.5)**2+(yy/h-.5)**2)*1.9,0,1))[...,None],0,1)**(1/2.2)
if __name__=='__main__':
    import sys; R=[]
    for k in 'lib game match crew set'.split():
        e=load(f'{sys.argv[1]}/{k}.exr'); y=grade(water(k,e,spots.P[k],1.),W[k]['ex']); R.append((y[...,::-1]*255).astype(np.uint8))
    R.append(R[0]*0); cv2.imwrite('look1.png',np.vstack([np.hstack(R[i:i+2]) for i in(0,2,4)]))
