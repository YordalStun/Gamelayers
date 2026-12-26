# The first setup's clips in 4K, from the walk that came back from the user's PC.
#   final.py <clip> ...        walking clips and the two inside the hut      TRY=n: only n pictures, for a test      CRF=..  PRE=..
import sys,os,time; NAMES=sys.argv[1:]; A0=os.path.dirname(os.path.abspath(__file__))+'/'; S0=A0+'../'; os.environ['OW']='3840'; os.environ['BACK']=S0+'pc/in'; os.environ.setdefault('NUMBA_NUM_THREADS','3'); sys.path.insert(0,A0); sys.argv=['x']
from clips import CL
import subprocess,threading,queue,types,numpy as np,cv2; cv2.setNumThreads(2)
def comp4():      # its grading, its clock; without its one-at-a-time lock
    f=S0+'fin/comp4.py'; sys.path[:0]=[S0+'fin',S0+'hut',S0+'setup',S0+'forest']; os.chdir(S0+'forest'); c=open(f).read().replace("open(_o.path.dirname(_o.path.abspath(__file__))+'/comp.lock','w')","open('/dev/null','w')").replace('_f.flock(_lk,_f.LOCK_EX)','0').split("if __name__=='__main__':")[0]; C=types.ModuleType('comp4'); C.__dict__['__file__']=f; exec(compile(c,f,'exec'),C.__dict__); return C
C=comp4(); W,H=C.W,C.H; import fastlook as L; C.ground=lambda n:L.ground(C,n); G=lambda x:L.grade16(C,x); OUT=A0+'k4/'; ss=lambda x:(lambda v:v*v*(3-2*v))(min(1.,max(0.,x)))
def enc(o,rep,m):      # 10 bits a colour. A clip that stands still has a single full picture: each new one is a small visible jump
    k=m if rep else 60; p=f'log-level=error:keyint={k}:min-keyint={min(k,30)}:scenecut=0:open-gop=0:level-idc=5.1:colorprim=bt709:transfer=bt709:colormatrix=bt709:range=limited'+(':ipratio=1.0:pbratio=1.0' if rep else '')
    return subprocess.Popen(['ffmpeg','-hide_banner','-loglevel','error','-y','-f','rawvideo','-pix_fmt','bgr48le','-s',f'{W}x{H}','-r','30','-i','-','-vf','scale=out_color_matrix=bt709:out_range=tv:flags=lanczos+accurate_rnd+full_chroma_int,format=yuv420p10le','-c:v','libx265','-pix_fmt','yuv420p10le','-preset',os.environ.get('PRE','medium'),'-crf',os.environ.get('CRFS' if rep else 'CRF','19' if rep else '22'),'-x265-params',p,'-tag:v','hvc1','-color_primaries','bt709','-color_trc','bt709','-colorspace','bt709','-movflags','+faststart',o],stdin=subprocess.PIPE)
FADE=30
def light(name,m):      # (picture number, from which walk pictures) for picture i of the clip, still as light
    n0=CL[name][0]
    def f(i):
        n=n0+i; x=C.ground(n)
        if name=='up': x=x*(1+ss((n/30-100-C.tl.MAINNO+.75)/1.5)*.9)
        return x
    return f
STAND=None; mel=lambda x:x*x*(3-2*x)
def standing(name,m):
    import stand4; s=stand4.make(C,C.F0)(int(name[4:])); n0=CL[name][0]; assert n0==s.lo,(n0,s.lo)
    def f(i):
        x=s.at(n0+i)
        if i>=m-FADE: k=mel((i-m+FADE+1)/(FADE+1)); x=x*(1-k)+s.at(n0+i-m)*k      # the end melts into what came just before the beginning
        return x
    return f
def pic(name,i,m,rep,f):
    n0=CL[name][0]
    return G(f(i))
if __name__=='__main__':
    for name in NAMES:
        if os.path.exists(OUT+name+os.environ.get('TAG','')+'.mp4'): continue
        n0,m,rep=CL[name]; T=int(os.environ.get('TRY',0)); f=standing(name,m) if name.startswith('stop') else light(name,m); o=OUT+name+(os.environ.get('TAG','')); N=min(m,T) if T else m; e=enc(o+'.t.mp4',rep,m); t0=time.time(); q=queue.Queue(3)
        def feed():
            while (a:=q.get()) is not None: e.stdin.write(a)
        th=threading.Thread(target=feed); th.start()
        for i in ([m-3,m-2,m-1,0,1,2] if T==6 and rep else range(N)): q.put(pic(name,i,m,rep and not T,f).tobytes())
        q.put(None); th.join(); e.stdin.close(); assert e.wait()==0; os.replace(o+'.t.mp4',o+'.mp4'); print('CLIP',name,N,'pictures',round(os.path.getsize(o+'.mp4')/1e6,1),'MB',round(os.path.getsize(o+'.mp4')*8*30/N/1e6,1),'Mbit/s',round(time.time()-t0),'s',flush=True)
