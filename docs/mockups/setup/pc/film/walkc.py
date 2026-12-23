# The walk: any point along the path, at any moment, from the pictures in w1/ (one every 15 cm) and their depth.
import os,sys; os.environ.setdefault('NUMBA_NUM_THREADS','1'); D0=os.path.dirname(os.path.abspath(__file__))+'/'; sys.path.insert(0,D0)
import numpy as np,cv2,glob,numba as nb,fx,cam; cv2.setNumThreads(1)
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
