# builds pack/work/film/: everything that puts the clean film together, in one flat folder, from the scripts used here
import numpy as np,lzma,os,re,shutil,sys; import OpenEXR
S='/tmp/claude-0/s/624187245415/scratchpad/'; D=S+'pc/pack/work/film/'; shutil.rmtree(D,ignore_errors=True); os.makedirs(D)
def put(src,dst,*rep):
    s=open(S+src,encoding='utf-8').read()
    for a,b in rep: assert s.count(a)>=1,(src,a[:60]); s=s.replace(a,b)
    open(D+dst,'w',encoding='utf-8',newline='\n').write(s)
for f in('forest/cam.py','forest/spots.py','hut/firelook.py','setup/walk.npy','hut/walk2.npy','hut/flick.npy','hut/stops.npy','hut/hut.npy','hut/fire.npy','fin/poses.npy','fin/walkframes.npy','fin/doorframes.npy','forest/shadow_cam.npz'): shutil.copy(S+f,D)
fx=open(S+'forest/fx.py').read(); a=fx.index("GOB=np.load('gobo.npy')"); b=fx.index("_g=np.random.default_rng(5)")
open(D+'fx.py','w',newline='\n').write(fx[:a]+"D=__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/'; _u=lambda n:__import__('lzma').decompress(open(D+n,'rb').read())\nGOB=np.frombuffer(_u('gobo2.xz'),np.uint16).reshape(1024,1024).astype(np.float32)/65535*GMAX; SC=dict(np.load(D+'shadow_cam.npz')); SH=np.cumsum(np.frombuffer(_u('light.xz'),np.uint8).reshape(2,-1).T.copy().view(np.uint16).reshape(2048,2048),axis=1,dtype=np.uint16); SH=np.where(SH==65535,1e5,SH/800).astype(np.float32)\n"+fx[b:])
g=np.load(S+'setup/gobo2.npy').astype(np.float32); print('gobo',g.shape,g.min(),g.max()); assert g.min()>=0
s=open(D+'fx.py').read().replace('GMAX',repr(float(g.max())),1); open(D+'fx.py','w',newline='\n').write(s); open(D+'gobo2.xz','wb').write(lzma.compress(np.round(g/g.max()*65535).astype(np.uint16).tobytes(),preset=6))
o={}
for p in OpenEXR.File(S+'hut/shadow3.exr',separate_channels=False).parts:
    for k,v in p.channels.items(): o[k.split('.',1)[-1]]=v.pixels
z=[v for k,v in o.items() if 'Depth' in k or k=='Z'][0]; ok=z<=1e5; assert z[ok].max()*800<65000
q=np.where(ok,np.round(np.where(ok,z,0)*800),65535).astype(np.uint16); d=np.diff(q,axis=1,prepend=np.uint16(0)); open(D+'light.xz','wb').write(lzma.compress(d.view(np.uint8).reshape(-1,2).T.tobytes(),preset=6))
f=np.load(S+'hut/flame.npy'); open(D+'flame.xz','wb').write(lzma.compress(f.view(np.uint8).reshape(-1,2).T.tobytes(),preset=6)); print('flame',f.shape,f.dtype)
put('hut/firelook.py','firelook.py',("o=np.load('flame.npy').astype(np.float32)","import fx; o=np.frombuffer(fx._u('flame.xz'),np.uint8).reshape(2,-1).T.copy().view(np.float16).reshape(300,240,192).astype(np.float32)"))
w=open(S+'setup/walkc.py').read(); i=w.index("fx.GOB=np.load(D0+'gobo2.npy')"); j=w.index("Q=np.load(D0+'walk.npy')"); w=w[:i]+w[j:]; k=w.index('_E={}'); w=w[:k]; w=w.replace("os.chdir(D0+'../forest'); sys.path.insert(0,'.')","sys.path.insert(0,D0)").replace('fx,cam,spots','fx,cam'); open(D+'walkc.py','w',newline='\n').write(w)
h=open(S+'hut/hc.py').read(); i=h.index("_s=[v for k,v in fx.load(H0+'shadow3.exr')"); j=h.index("Q=np.load(H0+'walk2.npy'); wc.Q=Q"); h=h[:i]+h[j:]; h=h.replace("sys.path.insert(0,H0+'../setup'); ","sys.path.insert(0,H0); "); open(D+'hc.py','w',newline='\n').write(h)
put('fin/tl.py','tl.py',("H0=F0+'../hut/'","H0=F0"))
c=open(S+'fin/comp4.py').read(); i=c.index("W=int(os.environ.get('OW'"); j=c.index("# ---- the way out of the welcome screen"); L=c[c.index('# ---- film look (fx.grade)'):c.index('# ---- screens and mouse')]; body=c[i:j]
body=re.sub(r"F0\+f'(p|w|d|l\{k\}|l6)/",lambda m:"PIC+f'"+m[1]+"/",body); assert body.count("PIC+f'")==6,body.count("PIC+f'")
need=c[c.index('def ready(n):'):c.index("if __name__=='__main__':")].replace("F0+f'w/","PIC+f'w/").replace('F0+k','PIC+k')
open(D+'ground.py','w',encoding='utf-8',newline='\n').write("# The clean film, picture by picture: the renders, the really moving leaves in front of them, sunbeams, fire and mist. Made from comp4.py.\nimport os,sys; F0=os.path.dirname(os.path.abspath(__file__))+'/'; PIC=os.environ['PIC']+'/'; sys.path.insert(0,F0)\nimport tl,hc,numpy as np,cv2,math,OpenEXR,fx,cam; from hc import S; cv2.setNumThreads(int(os.environ.get('NUMBA_NUM_THREADS','4')))\n"+body+L+need)
for n in sorted(os.listdir(D)): print(n,os.path.getsize(D+n))
