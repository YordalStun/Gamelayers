# Puts it together over the real client screenshots, as one continuous take.
import numpy as np,cv2,sys,os,math,subprocess,fx,path,cam
W,H=1028,749; HD=76; NAV=220
lib=cv2.imread('shots/1-library-home.png'); sett=cv2.imread('shots/3d-settings-in-library.png')
TB=lib[0:31,8:1036].copy(); LIB=lib[31:780,8:1036].astype(np.float32)/255; SET=sett[31:780,8:1036].astype(np.float32)/255
ss=lambda x,a,b:(lambda t:t*t*(3-2*t))(np.clip((x-a)/(b-a),0,1))
NIGHT=np.array([0x1c,0x0b,0x0d],np.float32)/255; PANEL=np.array([0x2b,0x12,0x15],np.float32)/255; P2=np.array([0x36,0x18,0x1c],np.float32)/255
def ui_alpha(img):      # flat page/panel colours become see-through, everything drawn on them stays solid
    d=lambda c:np.abs(img-c).max(-1); a=np.ones(img.shape[:2],np.float32)
    n=1-ss(d(NIGHT),.012,.05); p=1-ss(d(PANEL),.012,.05); q=1-ss(d(P2),.012,.05)
    lo=np.maximum.reduce([n*(1-.50),p*(1-.74),q*(1-.84)]); return 1-lo
SA=ui_alpha(SET); LA=ui_alpha(LIB); SA[HD-1:HD+1]=.8
yy,xx=np.mgrid[0:H,0:W].astype(np.float32); X=(xx+.5)/W; Y=(yy+.5)/H
# ---- the wipe: every point turns to forest at the moment the leaf passes above/through it ----
_T=np.linspace(0,path.FALL,900); _px,_py=path.pos(_T); gw,gh=206,150
gx=(np.arange(gw)+.5)/gw; gy=(np.arange(gh)+.5)/gh; TAU=np.full((gh,gw),9.,np.float32); fx_=.5+(_px-.5)*1.24
TURN=_T[300+np.argmin(_px[300:])]
for a,b,x0,y0,y1 in zip(_T[:-1],_T[1:],range(899),_py[:-1],_py[1:]):
    l,r=sorted((fx_[x0],fx_[x0+1])); c=(gx>=l-.004)&(gx<=r+.004)
    if c.any(): m=(gy<=(9 if a>TURN else max(y0,y1)+.015))[:,None]&c[None]; TAU[m]=np.minimum(TAU[m],a)
TAU=np.minimum(TAU,path.FALL-.19+.09*gy[:,None])
def wipe(t):
    m=(TAU<=t).astype(np.float32); m=cv2.GaussianBlur(m,(0,0),6.5,borderType=cv2.BORDER_REPLICATE); m=cv2.resize(m,(W,H),interpolation=cv2.INTER_CUBIC); return ss(m,.12,.88)
# ---- forest frames ----
def exr(f,_c={}):
    if f not in _c:
        if len(_c)>4 and f.startswith('pan'): return fx.load(f)
        _c[f]=fx.load(f)
    return _c[f]
RG=np.random.default_rng(9); NM=420; MP=RG.uniform([-6,-5.2,.1],[6,7,4.2],(NM,3)); MF=RG.uniform(0,6.28,(NM,3)); MB=RG.uniform(.3,1,NM)**2
def motes(img,u,t,LP):   # pollen drifting through the beams, period LP so the loop closes
    p,r,U,f=cam.basis(u); h,w=img.shape[:2]; k=2*np.pi/LP; q=MP+np.stack([.30*np.sin(k*t+MF[:,0]),.25*np.sin(k*t+MF[:,1]),.22*np.sin(k*2*t+MF[:,2])],1)-p
    z=q@f; ok=z>.5; a=(q@r)/np.maximum(z,.1)*cam.LENS*16/9*h+w/2; b=h/2-(q@U)/np.maximum(z,.1)*cam.LENS*16/9*h
    L=np.zeros((h,w),np.float32)
    for i in np.where(ok&(a>2)&(a<w-3)&(b>2)&(b<h-3))[0]:
        s=np.clip(3.2/z[i],.55,2.6); g=MB[i]*(.65+.35*math.sin(3*k*t+MF[i,2])); cv2.circle(L,(int(a[i]*16),int(b[i]*16)),int(s*16),float(g*min(1.,1.6/s)),-1,cv2.LINE_AA,4)
    L=cv2.GaussianBlur(L,(0,0),.8)+.35*cv2.GaussianBlur(L,(0,0),3); lum=cv2.GaussianBlur(img.mean(-1),(0,0),8); return img+(L*np.clip(lum*2.2,0,1.2))[...,None]*np.array([1.,.80,.45])
LOOP=8.0
def sway(e,t):   # leaves stir: a tiny warp, stronger higher up, zero on trunks' feet
    im=e['Combined'][...,:3]; h,w=im.shape[:2]; y,x=np.mgrid[0:h,0:w].astype(np.float32); k=2*np.pi/LOOP; g=np.clip(im[...,1]-np.maximum(im[...,0]*.92,im[...,2]*1.2),0,.12)/.12; g=cv2.GaussianBlur(g,(0,0),5); a=1.5*h/656*g
    return dict(e,Combined=cv2.remap(e['Combined'],x+a*np.sin(k*2*t+x*.013+y*.009),y+a*.6*np.sin(k*3*t+x*.011),cv2.INTER_CUBIC,borderMode=cv2.BORDER_REFLECT))
def forest(u,t,name):
    e=sway(exr(name),t); x=fx.shade(e,u,t); x=motes(x,u,t,LOOP); y=fx.grade(x)[...,::-1].astype(np.float32); return cv2.resize(y,(W,H),interpolation=cv2.INTER_LANCZOS4)
# ---- falling leaf sprite ----
def sprite(f):
    a=cv2.imread(f'leafs/{int(np.clip(f,0,path.NLEAF-1)):04d}.png',-1).astype(np.float32)/255; a[...,:3]*=a[...,3:]; return a
def hero(img,t,SZ=345):   # sub-frame samples = real motion blur along the path
    if t>path.FALL: return img
    sp=sprite(round(t*60)); acc=0
    for d in(-.27,-.18,-.09,0,.09,.18,.27):
        x,y=path.pos(t+d/60); acc=acc+warp(sp,x*W,y*H,SZ)
    l=acc/7; return img*(1-l[...,3:])+l[...,:3]
def warp(sp,cx,cy,size,rot=0,flip=False):
    n=sp.shape[0]; k=size/n; c,s=math.cos(rot)*k,math.sin(rot)*k; fl=-1 if flip else 1; M=np.array([[c*fl,-s,cx-(c*fl-s)*n/2],[s*fl,c,cy-(s*fl+c)*n/2]],np.float32); return cv2.warpAffine(sp,M,(W,H),flags=cv2.INTER_LINEAR)
def scrim(fo,k): # calm the forest behind text
    b=cv2.GaussianBlur(fo,(0,0),7); m=np.where(xx<NAV,.85,.45)[...,None]*k; return (fo*(1-m)+b*m)*(1-.36*k)
# ---- the trunk is the curtain: pages change behind it ----
TR=np.array([-2.05,-3.9]); TR_R=.42
def trunk(name,u):
    """Where the near trunk is: its centre line per row (px) and a soft matte of the trunk itself."""
    p,r,U,f=cam.basis(u); L=cam.LENS*16/9*H; zz=np.linspace(-.4,7,60); q=np.stack([np.full(60,TR[0]),np.full(60,TR[1]),zz],1)-p; z=np.maximum(q@f,.05); sx=W/2+(q@r)/z*L; sy=H/2-(q@U)/z*L
    o=np.argsort(sy); cx=np.interp(np.arange(H),sy[o],sx[o]); rp=TR_R/float(z[20])*L
    m=cv2.resize(exr(name)['Mist.Z'],(W,H),interpolation=cv2.INTER_LINEAR); mt=math.sqrt((np.linalg.norm(TR-p[:2])+.2)/80); M=1-ss(m,mt+.018,mt+.055)
    d=np.abs(xx-cx[:,None])/rp; M=M*(1-ss(d,1.5,1.95)); M=cv2.GaussianBlur(cv2.medianBlur((M*255).astype(np.uint8),21).astype(np.float32)/255,(0,0),1.2);   # no stray fern specks
    w=M.sum(1); mid=np.where(w>rp*.5,(M*xx).sum(1)/np.maximum(w,1e-3),cx); mid=cv2.blur(mid.astype(np.float32)[:,None],(1,81))[:,0]
    mid=np.where((cx>-rp)&(cx<W+rp),mid,cx); return mid.astype(np.float32),M.astype(np.float32),rp
def calm(fo,k): b=cv2.GaussianBlur(fo,(0,0),7); m=.45*k; return (fo*(1-m)+b*m)*(1-.26*k)
def lay(fo,UI,A,mask,k=1.,s=None):      # a page of see-through panels over the forest, shown where mask=1
    s=scrim(fo,1.) if s is None else s; a=A[...,None]; pg=s*(1-a)+UI*a; m=(mask*k)[...,None]; o=fo*(1-m)+pg*m; o[:HD]=fo[:HD]; return o
def head(o,k): # header stays on top of everything; only its labels change
    UI,A=(SET,SA) if k else (LIB,LA); a=A[:HD,:,None]; b=cv2.GaussianBlur(o[:HD+20],(0,0),6)[:HD]*.62; o[:HD]=b*(1-a)+UI[:HD]*a; return o
def pick(u):   # nearest rendered camera frame
    if u<=1e-4: return 'plate0.exr',0.
    if u>=1-1e-4: return 'plate1.exr',1.
    j=min((abs(path.us[k]-u),k) for k in HAVE)[1]; return f'pan/{j:04d}.exr',float(path.us[j])
HAVE=[k for k in range(path.FIRST,path.LAST+1) if os.path.exists(f'pan/{k:04d}.exr')]
def library(fo): return lay(fo,LIB,LA,np.ones((H,W),np.float32),s=calm(fo,1.))
def f_lib(T): return head(library(forest(0.,T,'plate0.exr')),0)
def f_set(T): fo=forest(1.,T,'plate1.exr'); return head(lay(fo,SET,SA,np.ones((H,W),np.float32)),1)
def f_open(t,T):
    n,u=pick(float(path.u_of(t))); fo=forest(u,T,n); o=fo; k=0
    if t<path.FALL+.15:
        m=wipe(t); pg=library(fo)
        if t<path.FALL:   # the leaf's shadow falls on the page
            x,y=path.pos(t); sh=cv2.GaussianBlur(warp(sprite(round(t*60)),x*W+24,y*H+38,365)[...,3],(0,0),13)[...,None]; pg=pg*(1-.42*sh*(1-m[...,None]))
        o=pg*(1-m[...,None])+fo*m[...,None]
    if u>0:
        mid,M,rp=trunk(n,u); s=ss(xx,mid[:,None]-6,mid[:,None]+6); o=lay(o,SET,SA,s*(1-M)); k=mid[:HD].mean()<W*.72
    return hero(head(o,k),t)
CL=1.25; G=np.random.default_rng(21); GL=[(G.uniform(-.20,.20),G.uniform(.10,1.0),G.uniform(90,230),G.integers(0,150),G.uniform(-.5,.5),bool(G.random()<.5),G.uniform(0,6)) for _ in range(8)]
def f_close(t,T):
    tt=t/CL; n,u=pick(float(1-(.35*ss(tt,0,1)+.65*path.ease(tt)))); fo=forest(u,T,n); mid,M,rp=trunk(n,u); r=ss(xx,mid[:,None]-6,mid[:,None]+6)
    l=cv2.GaussianBlur(fo.max(-1),(0,0),22); g=np.minimum(1.,(.23/np.maximum(l,.02))**.85); fo=fo*(1-(M*(1-g))[...,None])   # tone down only the sunlit side of the trunk
    if u>=1: r=np.ones_like(r); M=M*0
    if u<=0: r=np.zeros_like(r); M=M*0
    o=lay(fo,SET,SA,r*(1-M)); o=lay(o,LIB,LA,(1-r)*(1-M),s=calm(fo,1.)); o=head(o,mid[:HD].mean()<W*.72 if 0<u<1 else u>=1)
    q=float(np.clip(mid.mean()/W,-.6,1.6)); L=np.zeros((H,W,4),np.float32)      # a few leaves are pulled along with it
    for dx,y,sz,f0,ro,fl,ph in GL:
        x=.5+(q-.5)*1.25+dx; yy_=y-.10*tt+.03*math.sin(ph+tt*7)
        if -.2<x<1.2: S=warp(sprite((f0+t*130)%path.NLEAF),x*W,yy_*H,sz,ro-tt*1.3,fl); L=L*(1-S[...,3:])+S
    b=max(1,int(26*ss(tt,.2,.5)*(1-ss(tt,.6,.95))))|1; L=cv2.blur(cv2.blur(L,(b,1)),(max(1,b//2)|1,1)); return o*(1-L[...,3:])+L[...,:3]*.78
# ---- one continuous take ----
F=60; SEQ=[('lib',1.4),('open',path.END),('set',4.0),('close',CL),('lib',1.6)]
def where(i):
    a=0
    for k,d in SEQ:
        n=int(round(d*F))
        if i<a+n: return k,(i-a)/F
        a+=n
TOTAL=sum(int(round(d*F)) for _,d in SEQ)
def frame(i):
    k,t=where(i); T=i/F
    if k in('lib','set'): T=(i//2*2)/F
    o=f_lib(T) if k=='lib' else f_set(T) if k=='set' else f_open(t,T) if k=='open' else f_close(t,T); return np.vstack([TB,(np.clip(o,0,1)*255+.5).astype(np.uint8)])
if __name__=='__main__':
    if len(sys.argv)>3:   # contact sheet: compose.py <cols> <out> <frames>
        c=int(sys.argv[1]); R=[frame(int(i)) for i in sys.argv[3].split(',')]; R=[cv2.resize(f,None,fx=.5,fy=.5,interpolation=cv2.INTER_AREA) for f in R] if c>1 else R; cv2.imwrite(sys.argv[2],np.vstack([np.hstack(R[a:a+c]) for a in range(0,len(R),c)]))
    else:                 # compose.py <part>/<parts> <dir>
        a,s=map(int,sys.argv[1].split('/')); os.makedirs(sys.argv[2],exist_ok=True)
        for i in range(a,TOTAL,s):
            k,_=where(i)
            if k in('lib','set') and i%2 and where(i-1)[0]==k: continue
            cv2.imwrite(f'{sys.argv[2]}/{i:04d}.png',frame(i))
