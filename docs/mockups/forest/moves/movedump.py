# The Forest page moves for the app: the forest with empty pages in it, and where each page shows.
#   movedump.py <move> <f|r> <part>/<parts>   -> hqv/move/<move>_<f|r>/NNN.jpg, NNN_m.png (old page | new page), NNN.json
import sys,os,json,numpy as np,cv2
import crewhq as Q,matchhq as M,gamehq as G,moreshq as O,comphq as C,path
from crewhq import W,H
F=60; DUR=dict(lib_game=(1.25,.85),game_match=(1.35,.9),lib_crew=(1.5,1.05),game_crew=(1.6,0),match_crew=(1.6,0),crew_match=(1.6,0),game_set=(1.2,.9),match_set=(1.45,1.0),crew_set=(1.3,1.0),lib_set=(path.END,C.CL))
NIGHT=np.array([0x0b,0x10,0x0a],np.float32)/255; GY=np.interp((np.arange(H)+.5)/H,[0,.45,1],[.50,.58,.88]).astype(np.float32)[:,None,None]
def veil(fo):      # exactly what the app lays under a page (client/src/ui/canvas.cpp)
    s=cv2.resize(cv2.resize(fo,(W//16,H//16),interpolation=cv2.INTER_AREA),(W,H),interpolation=cv2.INTER_LINEAR); x=fo*.55+s*.45; return x*(1-GY)+NIGHT*GY
for m in(Q,M,G,O,C): m.HD=0
MODE='T'; LOG={}; OLD=NEW=''
def page(n,fo,dx=0,dy=0,s=1.,cx=W/2,cy=H/2,al=1.,dim=True):
    n=n.rstrip('x') if n.endswith('x') else n; LOG[n]=[round(float(v),5) for v in(s,cx/W,cy/H,dx/W,dy/H)]
    if MODE=='T': return veil(fo)
    return np.full((H,W,3),.3 if n==(OLD if MODE=='A' else NEW) and MODE in 'AB' else 0,np.float32)
Q.page=M.page=G.page=page; G.back=lambda n,fo,**a:page(n,fo,**a); G.card=lambda o,*a,**k:o
def lay(fo,UI,A,mask,k=1.,s=None): m=(mask*k)[...,None]; return fo*(1-m)+page('lib' if UI is C.LIB else 'set',fo)*m
C.lay=lay
for m in(Q,M,G,C): m.head=lambda o,*a:o
TAPE=[]; AT=0
def tape(f):       # the forest itself is worked out once a picture, the masks come from the same one
    def g(*a,**k):
        global AT
        if MODE=='T': r=f(*a,**k); TAPE.append(r); return r
        r=TAPE[AT]; AT+=1; return r
    return g
Q.shift=tape(Q.shift); M.shift=Q.shift; NIL=np.zeros((H,W,4),np.float32)
class CV:          # leaves in front: worked out once too
    def __init__(s,**k): s.__dict__.update(k)
    def __getattr__(s,n): return getattr(cv2,n)
G.cv2=CV(GaussianBlur=tape(cv2.GaussianBlur)); GO=cv2.blur; O_blur=tape(cv2.blur)
def cheap(f): return lambda *a,**k: f(*a,**k) if MODE=='T' else NIL.copy()
G.warp=cheap(G.warp); O_warp=O.warp
Q.lit=tape(Q.lit); M.lit=G.lit=Q.lit; Q.flames=tape(Q.flames); Q.sparks=tape(Q.sparks); C.forest=tape(C.forest)
def draw(n,p,back,T):
    if n=='lib_set': return C.f_close(p*C.CL,T) if back else C.f_open(p*path.END,T)
    leaves=n=='crew_set'; O.cv2=CV(blur=O_blur) if leaves else cv2; O.warp=cheap(O_warp) if leaves else O_warp
    q=1-p if back else p; return (G if n=='lib_game' else Q if n=='lib_crew' else M if n=='match_set' else O).__dict__[n](q,T)
if __name__=='__main__':
    n,w,part=sys.argv[1:4]; back=w=='r'; d=DUR[n][back]; N=int(round(d*F)); A,B=n.split('_'); OLD,NEW=(B,A) if back else (A,B); D=f'hqv/move/{n}_{w}'; os.makedirs(D,exist_ok=True); a,s=map(int,part.split('/'))
    for i in ([int(x) for x in sys.argv[4].split(',')] if len(sys.argv)>4 else range(a,N,s)):
        f=f'{D}/{i:03d}'
        if os.path.exists(f+'.json'): continue
        p=(i+.5)/N; T=((p-1)*d)%8; R={}
        for MODE in 'T0AB':
            AT=0
            if MODE=='T': TAPE.clear(); LOG.clear()
            R[MODE]=np.asarray(draw(n,p,back,T),np.float32)
            if MODE=='T': L=dict(LOG)
        ma,mb=[np.clip((R[k]-R['0']).mean(-1)/.3,0,1) for k in 'AB']
        t=cv2.resize(np.clip(R['T'],0,1),(1600,900),interpolation=cv2.INTER_AREA); cv2.imwrite(f+'.jpg',(t*255+.5).astype(np.uint8),[1,97])
        cv2.imwrite(f+'_m.png',np.hstack([(cv2.resize(x,(800,450),interpolation=cv2.INTER_AREA)*255+.5).astype(np.uint8) for x in(ma,mb)])); json.dump(dict(p=p,old=L.get(OLD),new=L.get(NEW),a=float(ma.mean()),b=float(mb.mean())),open(f+'.json','w'))
    print('done',n,w,a,flush=True)
