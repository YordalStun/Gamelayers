# The welcome screen's clips in 4K: intro (the logo comes in), logo (it waits, repeats), leg1 (it flies past us and the walk begins, on the pictures from the user's PC).
#   open4k.py <clip> <from> <to>      pieces next to each other can run at the same time; each piece is kept nearly lossless in k4/o/
import sys,os,time,math; name,a_,b_=sys.argv[1],int(sys.argv[2]),int(sys.argv[3]); A0=os.path.dirname(os.path.abspath(__file__))+'/'; S0=A0+'../'; os.environ['OW']='3840'; os.environ['BACK']=S0+'pc/in'; os.environ.setdefault('NUMBA_NUM_THREADS','2'); sys.path.insert(0,A0)
from clips import CL
import subprocess,types,numpy as np,cv2; sys.argv=['x']; sys.path[:0]=[S0+'fin',S0+'hut',S0+'setup',S0+'forest']; os.chdir(S0+'forest'); f=S0+'fin/comp4.py'
c=open(f).read().replace("open(_o.path.dirname(_o.path.abspath(__file__))+'/comp.lock','w')","open('/dev/null','w')").replace("op.where=where","op.where=where; op.idle=lambda t:0.").replace('_f.flock(_lk,_f.LOCK_EX)','0').split("if __name__=='__main__':")[0]; C=types.ModuleType('comp4'); C.__dict__['__file__']=f; exec(compile(c,f,'exec'),C.__dict__); W,H=C.W,C.H; n0,m,rep=CL[name]; FADE=30; ss=lambda x:x*x*(3-2*x)
if name!='leg1':
    import importlib.util as iu; sp=iu.spec_from_file_location('o4',S0+'setup/open4n.py'); sys.argv=['x','none']; op=iu.module_from_spec(sp); sp.loader.exec_module(op); S_=op.S; lv0=op.leaves; op.leaves=lambda n,t:lv0(n if n<240 else 120+(n-120)%120,t); op.idle=lambda t:.20*math.sin(2*math.pi*(t-2.4)/6.)*float(S_((t-2.4)/1.2))
    q=open(S0+'setup/open4n.py').read(); q=q[q.index('def frame(n):'):q.index("    o=O+f'{OV}/")]+"    return x,bl\n"; exec(compile(q,'frame','exec'),op.__dict__)
def pic(n):
    if name=='leg1': return C.grade(C.opening(n) if n<277 else C.ground(n))
    x,bl=op.frame(n); o=np.empty((H,W,3),np.float32); C.look(x.astype(np.float32),bl.astype(np.float32),o); return o*float(S_(n/30/.7))
def get(i):
    x=pic(n0+i)
    if rep and i>=m-FADE: k=ss((i-m+FADE+1)/(FADE+1)); x=x*(1-k)+pic(n0+i-m)*k      # the end melts into what came just before the beginning
    return x
D=A0+'k4/o/'; os.makedirs(D,exist_ok=True)
for i in range(a_,b_):
    o=D+f'{name}-{i:03d}'
    if os.path.exists(o+'.mkv'): continue
    t0=time.time(); subprocess.run(['ffmpeg','-hide_banner','-loglevel','error','-y','-f','rawvideo','-pix_fmt','bgr48le','-s',f'{W}x{H}','-r','30','-i','-','-vf','scale=out_color_matrix=bt709:out_range=tv:flags=lanczos+accurate_rnd+full_chroma_int,format=yuv420p10le','-frames:v','1','-c:v','libx265','-preset','fast','-crf','6','-x265-params','log-level=error:colorprim=bt709:transfer=bt709:colormatrix=bt709:range=limited',o+'.t.mkv'],input=(np.clip(get(i),0,1)*65535+.5).astype('<u2').tobytes(),check=True); os.replace(o+'.t.mkv',o+'.mkv'); print(name,i,round(time.time()-t0,1),'s',flush=True)
