# the real page-change code (moves.py), drawn at any window size.  Background: one widescreen picture, scaled to fill, middle kept - as the app would.
import os,sys,numpy as np,cv2; cv2.setNumThreads(1)
import ui,moves
HERE=os.path.dirname(os.path.abspath(__file__)); STAND=dict(match='game',crew='lib'); _u={}; WIDE={}; _b={}
def size(w,h):
    if (moves.W,moves.H)==(w,h) and ui.W==w: return
    yy,xx=np.mgrid[0:h,0:w].astype(np.float32)
    for m in(ui,moves): m.W,m.H,m.xx,m.yy=w,h,xx,yy
    moves.X,moves.Y=xx/w,yy/h; _b.clear()
def uip(k):
    n=(STAND.get(k,k),ui.W,ui.H)
    if n not in _u:
        if len(_u)>8: _u.pop(next(iter(_u)))
        a=cv2.imread(f'{HERE}/ui/{n[0]}_{n[1]}_{n[2]}.png',-1); assert a is not None,n; a=a.astype(np.float32)/255; a[...,:3]*=a[...,3:]; _u[n]=a
    return _u[n]
def fo(k,T):
    a=WIDE[k](T); s=max(ui.W/a.shape[1],ui.H/a.shape[0]); return cv2.warpAffine(a,np.array([[s,0,(ui.W-s*a.shape[1])/2],[0,s,(ui.H-s*a.shape[0])/2]],np.float32),(ui.W,ui.H),flags=cv2.INTER_LINEAR,borderMode=cv2.BORDER_REPLICATE)
def page(k,o): a=uip(k); r=ui.back(k,o); r=r*(1-a[...,3:])+a[...,:3]; r[:76]=o[:76]; return r
def head(o,h): a=uip('set' if h else 'lib')[:76]; b=cv2.GaussianBlur(o[:96],(0,0),6)[:76]; o[:76]=b*(1-a[...,3:])+a[...,:3]; return o
moves.fo=fo; ui.page=page; ui.head=head
def at(n,k,T,back=False):       # one moment of a page change; k 0..1
    a,b=n.split('_'); p,q=(b,a) if back else (a,b); o,sw=moves.MV[n][0](k,T,p,q,back); sw=bool(sw); sw=(not sw) if n=='lib_crew' and back else sw; g=q if sw else p; return ui.head(np.clip(o,0,1).astype(np.float32),g=='set'),sw
def rest(p,T): return ui.head(np.clip(moves.shot(p,T),0,1).astype(np.float32),p=='set')
