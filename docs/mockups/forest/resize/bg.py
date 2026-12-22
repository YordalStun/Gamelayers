# wide forest behind the resizing demo: bg.py <plate.exr> <frames>   (the approved look: calmed behind text)
import sys,numpy as np,cv2; cv2.setNumThreads(1); sys.path.insert(0,'.')
from multiprocessing import get_context
import fx,cam
from compose3 import motes
f,n=sys.argv[1],int(sys.argv[2]); E=fx.load(f); E={k:cv2.resize(E[k][...,:3] if E[k].ndim==3 and k=='Combined' else E[k],(1600,900),interpolation=cv2.INTER_AREA) for k in('Combined','Mist.Z')}
def go(i):
    import os
    if os.path.exists(f'rs/bg/{i:03d}.jpg'): return
    cv2.setNumThreads(1); T=1+i/5; x=fx.shade(E,0.,T,steps=30); x=motes(x,0.,T,8.); y=np.clip(fx.grade(x)[...,::-1],0,1).astype(np.float32); b=cv2.GaussianBlur(y,(0,0),7); y=(y*.55+b*.45)*.78; cv2.imwrite(f'rs/bg/{i:03d}.jpg',(np.clip(y,0,1)*255).astype(np.uint8),[1,93])
if __name__=='__main__':
    import os; os.makedirs('rs/bg',exist_ok=True)
    with get_context('fork').Pool(4) as p: p.map(go,range(n),chunksize=1)
