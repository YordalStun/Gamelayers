# the moving light beams for the setup background: one picture of the beams every half second of an 8 s loop
import os,sys; os.environ.setdefault('NUMBA_NUM_THREADS','2'); os.chdir('../forest'); sys.path.insert(0,'.')
import numpy as np,cv2,fx,cam; cv2.setNumThreads(1)
W,H=1280,768; e=fx.load('hq/st/lib.exr'); w=int(round(1440*W/H)); a=(2560-w)//2
C=cv2.resize(e['Combined'][:,a:a+w,:3],(W,H),interpolation=cv2.INTER_AREA); M=cv2.resize(e['Mist.Z'][:,a:a+w],(W,H),interpolation=cv2.INTER_AREA)
np.savez('../setup/base.npz',C=C,D=(np.clip(M,0,1)**2*80).astype(np.float32)); p,r,U,f=cam.basis(0.); L=cam.LENS*(16/9)/(W/H); D=(np.clip(M,0,1)**2*80).astype(np.float32); s=H/720
for i in range(int(sys.argv[1]),16,int(sys.argv[2])):
    g=fx.march(D,p,r,U,f,L,cam.SUN,fx.GOB,fx.SH,fx.SC['r'],fx.SC['U'],fx.SC['f'],fx.SC['p'],float(fx.SC['scale']),fx.NZ,i*.5,48,60.,fx.JIT,.25)
    np.save(f'../setup/g/{i:02d}.npy',(cv2.GaussianBlur(g,(0,0),1.3*s)*.75+cv2.GaussianBlur(g,(0,0),3.5*s)*.25).astype(np.float16))
print('rays',sys.argv[1])
