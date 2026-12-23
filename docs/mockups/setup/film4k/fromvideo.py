# The clean film as it comes back from the other PC (walk-*.mkv + walk.json): the light of any frame, exactly as ground() gives it.
import json,os,subprocess,numpy as np
K,TOP=50.,60.; OFF=np.float32([-.307,.826,-.576])*64      # what the way through YUV adds, the same everywhere (measured)
class Back:
    def __init__(s,d,W=3840,H=2304,ff='ffmpeg'):
        s.d,s.W,s.H,s.ff=d,W,H,ff; s.at={}; s.p=None; s.pos=None
        for f,L in json.load(open(d+'/walk.json'))['files'].items():
            i=0
            for lo,hi in L:
                for n in range(lo,hi): s.at[n]=(f,i); i+=1
    def raw(s,n):
        f,i=s.at[n]
        if s.pos!=(f,i):
            if s.p: s.p.kill(); s.p.wait()
            s.p=subprocess.Popen([s.ff,'-v','error',*(['-ss',f'{(i-.4)/30:.4f}'] if i else []),'-i',f'{s.d}/{f}','-vf','scale=in_color_matrix=bt709:in_range=pc:flags=accurate_rnd+full_chroma_int','-f','rawvideo','-pix_fmt','rgb48le','-'],stdout=subprocess.PIPE,stderr=subprocess.DEVNULL,bufsize=1<<22)
        b=s.p.stdout.read(s.W*s.H*6); assert len(b)==s.W*s.H*6,('no picture',n); s.pos=(f,i+1); return np.frombuffer(b,np.uint16).reshape(s.H,s.W,3)
    def __call__(s,n): return np.maximum((np.exp2((s.raw(n).astype(np.float32)-OFF)*(np.log2(1+K*TOP)/65535))-1)/K,0).astype(np.float32)
