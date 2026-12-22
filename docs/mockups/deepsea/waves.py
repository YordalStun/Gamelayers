# Real wave light: a 16 m square of sea that repeats, moving, period 10 s.  Light is bent through it and lands where it really would.
import numpy as np,cv2,numba as nb,math,os,sys
PRE='w2_' if __import__('os').environ.get('HQ') else 'w_'      # HQ: 30 a second
TILE=16.; N=768; M=384; FR=300 if __import__('os').environ.get('HQ') else 150; LP=10.; SUN=np.array([-.22,.40,.89]); SUN/=np.linalg.norm(SUN)
def field(seed=4,rough=1.):
    g=np.random.default_rng(seed); K=[]
    while len(K)<150:
        lam=np.exp(g.uniform(np.log(.42),np.log(7.))); a=g.normal()*.75+1.1; n=np.round(TILE/lam*np.array([math.cos(a),math.sin(a)])); 
        if not n.any(): continue
        k=2*np.pi*np.hypot(*n)/TILE; w=max(1,round(math.sqrt(9.81*k)*.62*LP/(2*np.pi)))*2*np.pi/LP; K.append((n[0]*2*np.pi/TILE,n[1]*2*np.pi/TILE,w,g.uniform(0,6.283),k**-1.55*g.rayleigh()))
    K=np.array(K); K[:,4]*=rough*.125/np.sqrt((K[:,4]**2*(K[:,0]**2+K[:,1]**2)).sum()/2); return K       # average slope of the surface
def slopes(K,t,n):       # every wave fits the square a whole number of times, so one fast transform draws them all
    A=np.zeros((n,n),complex); B=np.zeros((n,n),complex); q=2*np.pi/TILE
    for kx,ky,w,p,a in K: i,j=int(round(kx/q))%n,int(round(ky/q))%n; e=1j*a*np.exp(1j*(p-w*t)); A[j,i]+=e*kx; B[j,i]+=e*ky
    return (np.fft.ifft2(A).real*n*n).astype(np.float32),(np.fft.ifft2(B).real*n*n).astype(np.float32)
@nb.njit(fastmath=True)
def splat(X,Y,n,tile):
    o=np.zeros((n,n),np.float32)
    for q in range(X.size):
        a=(X.flat[q]/tile*n-.5)%n; b=(Y.flat[q]/tile*n-.5)%n; i=int(a); j=int(b); u=a-i; v=b-j; i1=(i+1)%n; j1=(j+1)%n; i%=n; j%=n; o[j,i]+=(1-u)*(1-v); o[j,i1]+=u*(1-v); o[j1,i]+=(1-u)*v; o[j1,i1]+=u*v
    return o
def caustic(K,t,depth,blur):
    R=N*2; sx,sy=slopes(K,t,R); x=(np.arange(R)+.5)*TILE/R; X,Y=np.meshgrid(x,x); h=depth*.25; o=splat((X-h*sx).astype(np.float64),(Y-h*sy).astype(np.float64),N,TILE); o/=o.mean(); p=24; o=cv2.GaussianBlur(cv2.copyMakeBorder(o,p,p,p,p,cv2.BORDER_WRAP),(0,0),blur*N/TILE)[p:-p,p:-p]; return o
def job(i):
    cv2.setNumThreads(1); K=field(); t=i*LP/FR; a=caustic(K,t,3.6,.018); b=caustic(K,t,7.5,.045); sx,sy=slopes(K,t,M); return a.astype(np.float16),b.astype(np.float16),np.stack([sx,sy],-1).astype(np.float16)
if __name__=='__main__':
    from multiprocessing import get_context
    job(0) if len(sys.argv)>1 else None
    if len(sys.argv)>1: a,b,s=job(20); cv2.imwrite('t/cau.png',np.hstack([(np.clip(q.astype(np.float32)*.28,0,1)**(1/2.2)*255) for q in(a,b)])); print(a.max(),a.astype(float).std(),b.astype(float).std(),s.astype(float).std())
    else:
        with get_context('spawn').Pool(4) as p: R=p.map(job,range(FR),chunksize=5)
        np.save(PRE+'near.npy',np.stack([r[0] for r in R])); np.save(PRE+'deep.npy',np.stack([r[1] for r in R])); np.save(PRE+'slope.npy',np.stack([r[2] for r in R])); print('saved')
