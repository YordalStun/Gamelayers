# the page as it sits there, gently alive, long enough to listen to
import sys,os,subprocess,numpy as np,cv2,time
from multiprocessing import get_context
import pages as P
FPS=24; L=int(3.5*FPS); X=int(.7*FPS)
def f(a): cv2.setNumThreads(1); n,i=a; return np.vstack([P.TB,np.clip(P.still(n,1+i/FPS),0,1)*255]).astype(np.float32)
def go(n):
    with get_context('fork').Pool(4) as p: F=p.map(f,[(n,i) for i in range(L+X)],chunksize=3)
    for i in range(X): w=(i+.5)/X; F[i]=F[i]*w+F[L+i]*(1-w)
    h,w=F[0].shape[:2]; o=subprocess.Popen(['ffmpeg','-y','-v','error','-f','rawvideo','-pix_fmt','bgr24','-s',f'{w}x{h}','-r',str(FPS),'-i','-','-c:v','libx264','-crf','24','-preset','medium','-pix_fmt','yuv420p',f'snd/v_{n}.mp4'],stdin=subprocess.PIPE)
    for r in range(8):
        for q in F[:L]: o.stdin.write(q.astype(np.uint8).tobytes())
    o.stdin.close(); o.wait()
if __name__=='__main__':
    for n in sys.argv[1:]: t=time.time(); go(n); print(n,round(time.time()-t),'s',os.path.getsize(f'snd/v_{n}.mp4')//1000,'kB',flush=True)
