# full-quality moving water: 2560 x 1440, 30 pictures a second, 10 s that repeat exactly.  loops_hq.py <part>/<parts> <place>...   -> hq/fo/<place>/NNN.jpg  (skips finished ones)
import os,sys; os.environ['HQ']='1'; os.environ['NUMBA_NUM_THREADS']='1'
import numpy as np,cv2; cv2.setNumThreads(1)
import water as A,life
import time
while not (os.path.exists('w2_slope.npy') and os.path.getsize('w2_slope.npy')>=300*384*384*2*2): time.sleep(2)      # the light must be ready first
p,q=map(int,sys.argv[1].split('/'))
for k in sys.argv[2:]:
    os.makedirs(f'hq/fo/{k}',exist_ok=True); T=[i for i in range(p,300,q) if not os.path.exists(f'hq/fo/{k}/{i:03d}.jpg')]
    if not T: continue
    e=A.load(f'hq/{k}')
    for i in T: f=A.grade(life.place(k,e,i/30,(0,)*5),A.W[k]['ex'])[...,::-1]; o=f'hq/fo/{k}/{i:03d}.jpg'; cv2.imwrite(o+'.t.jpg',np.clip(f*255+.5,0,255).astype(np.uint8),[1,97]); os.replace(o+'.t.jpg',o)
    print('part',p,k,flush=True)
