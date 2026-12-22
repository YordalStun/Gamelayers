# Puts it together over the real client screenshots. compose.py open|close|loop <step> <out.mp4> [frames,...]
import numpy as np,cv2,sys,os,math,subprocess,fx,path,cam
from concurrent.futures import ThreadPoolExecutor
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
def scene(i):
    t=(i-(path.N-1))/path.FPS           # time runs into the loop so the join is seamless
    if i<path.FIRST: return forest(0.,t,'plate0.exr')
    if i>=path.LAST: return forest(1.,t,'plate1.exr')
    f=f'pan/{i:04d}.exr'
    if not os.path.exists(f):
        j=min((abs(k-i),k) for k in range(path.FIRST-2,path.LAST+6) if os.path.exists(f'pan/{k:04d}.exr'))[1]; f=f'pan/{j:04d}.exr'; return forest(path.us[j],t,f)
    return forest(path.us[i],t,f)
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
def shift(im,dx,dy): return cv2.warpAffine(im,np.array([[1,0,dx],[0,1,dy]],np.float32),(W,H),flags=cv2.INTER_LINEAR,borderMode=cv2.BORDER_REPLICATE)
def scrim(fo,k): # calm the forest behind text
    b=cv2.GaussianBlur(fo,(0,0),7); m=np.where(xx<NAV,.85,.45)[...,None]*k; return (fo*(1-m)+b*m)*(1-.36*k)
def header(base,cov,k):  # header never leaves; its background just turns to glass where the forest is
    k=float(k>.35); a=(LA*(1-k)+SA*k)[:HD,:,None]; ui=(LIB*(1-k)+SET*k)[:HD]; a=1-(1-a)*cov[:HD]; base[:HD]=base[:HD]*(1-a)+ui*a; return base
def settings(fo,t0,t):   # page settles in: sidebar first, then content
    kn=path.ease((t-t0)/.45); kc=path.ease((t-t0-.10)/.50); s=scrim(fo,kc); o=s
    for k,l,r,dx,dy in((kn,0,NAV,-14*(1-kn),0),(kc,NAV,W,0,12*(1-kc))):
        a=(shift(SA,dx,dy)*k)[...,None]; u=shift(SET,dx,dy); r_=o*(1-a)+u*a; z=np.zeros((H,W,1),np.float32); z[HD:,l:r]=1; o=o*(1-z)+r_*z
    return o,kc
def f_open(i):
    t=i/path.FPS; m=wipe(t)[...,None] if t<path.FALL+.15 else np.ones((H,W,1),np.float32); fo=scene(i) if m.max()>.001 else np.zeros((H,W,3),np.float32)
    page=LIB.copy(); 
    if t<path.FALL:  # the leaf's shadow falls on the page, so it feels in front of the window
        x,y=path.pos(t); sh=cv2.GaussianBlur(warp(sprite(round(t*60)),x*W+24,y*H+38,365)[...,3],(0,0),13)[...,None]; page*=1-.42*sh
    if t>=path.UI0: o,k=settings(fo,path.UI0,t)
    else: o,k=fo,0.
    edge=4*m*(1-m); o=page*(1-m)+o*m+edge*np.array([.10,.20,.24])*.35   # a breath of sunlight along the edge
    o=header(o,m,k); return hero(o,t)
# closing: a gust from the right carries leaves off and the page comes back
CL=.95; G=np.random.default_rng(21); GL=[(G.uniform(-.10,.16),G.uniform(.08,1.02),G.uniform(110,270),G.integers(0,150),G.uniform(-.5,.5),G.uniform(.9,1.15),bool(G.random()<.5),G.uniform(0,6)) for _ in range(15)]
def f_close(i):
    t=i/path.FPS; tt=t/CL; fo=forest(1.,t,'plate1.exr'); k=1-path.ease(t/.24); s=scrim(fo,k); a=(SA*k)[...,None]; o=s*(1-a)+SET*a if k>0 else fo
    q=1.18-1.42*(tt*.45+.55*path.ease(tt)); fr=q+.10*(Y-.5)+.018*np.sin(Y*7+t*5); m=ss(X,fr-.055,fr+.055)[...,None]
    o=o*(1-m)+LIB*m; o=header(o,1-m,k)
    lay=np.zeros((H,W,4),np.float32)
    for dx,y,sz,f0,r,sp,fl,ph in GL:
        x=q+dx*(.6+.6*tt)-(sp-1)*tt; yy_=y-.16*tt+.035*math.sin(ph+tt*7)
        if -.2<x<1.2: S=warp(sprite((f0+i*2.2)%path.NLEAF),x*W,yy_*H,sz,r+tt*1.4,fl); lay=lay*(1-S[...,3:])+S
    lay=cv2.blur(cv2.blur(lay,(9,1)),(7,3)); return o*(1-lay[...,3:])+lay[...,:3]   # smooth motion blur along the wind
def f_loop(i): t=i/30; fo=forest(1.,t,'plate1.exr'); return header(settings(fo,-9,0)[0],np.ones((H,W,1),np.float32),1.)
def frame(mode,i):
    o=dict(open=f_open,close=f_close,loop=f_loop,bare=lambda i:forest(1.,i/30,'plate1.exr'))[mode](i); return np.vstack([TB,(np.clip(o,0,1)*255+.5).astype(np.uint8)])
if __name__=='__main__':
    mode=sys.argv[1]
    if len(sys.argv)>4:
        F=[frame(mode,int(i)) for i in sys.argv[4].split(',')]; c=int(sys.argv[2]); F=[cv2.resize(f,None,fx=.5,fy=.5,interpolation=cv2.INTER_AREA) for f in F] if c>1 else F; cv2.imwrite(sys.argv[3],np.vstack([np.hstack(F[a:a+c]) for a in range(0,len(F),c)]))
    else:
        d=sys.argv[3]; os.makedirs(d,exist_ok=True); n={'open':path.N,'close':int(CL*60)+1,'loop':240,'bare':240}[mode]; a,st=int(sys.argv[2].split('/')[0]),int(sys.argv[2].split('/')[1])
        for i in range(a,n,st): cv2.imwrite(f'{d}/{i:04d}.png',frame(mode,i))
