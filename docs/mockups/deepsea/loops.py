# every place, 10 seconds that repeat exactly, 15 pictures a second (blended between): fo/<place>/NNN.jpg (just the water, window size, no app on top)
import sys,os,time,cv2,numpy as np
from multiprocessing import get_context
import still
FPS=30; N=300
def f(a):
    k,i=a; o=f'fo/{k}/{i:03d}.jpg'
    if os.path.exists(o): return
    cv2.setNumThreads(1); cv2.imwrite(o+'.tmp.jpg',np.clip(still.sea(k,i/FPS,'pl')*255+.5,0,255).astype(np.uint8),[1,95]); os.replace(o+'.tmp.jpg',o)
if __name__=='__main__':
    for k in sys.argv[1:]:
        while not f'done {k} a' in open('t/pl.log').read() or (k!='crew' and f'done {k} s' not in open('t/pl.log').read()): time.sleep(2)
        os.makedirs(f'fo/{k}',exist_ok=True); t=time.time()
        with get_context('spawn').Pool(4) as p: p.map(f,[(k,i) for i in range(0,N,2)],chunksize=5)
        print('loop',k,round(time.time()-t),flush=True)
