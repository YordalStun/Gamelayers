# Start screen: the forest wakes up, the logo's three layers fly in between the trees and lock together; Enter flies you through the logo.   open.py <part> <parts> | open.py at <t> <t>...
import os,sys; os.environ['NUMBA_NUM_THREADS']='1'; D0=os.path.dirname(os.path.abspath(__file__)); os.chdir(D0+'/../forest'); sys.path.insert(0,'.')
import numpy as np,cv2,math,fx,cam; cv2.setNumThreads(1); O=D0+'/'
W,H=1280,768; z=np.load(O+'base.npz'); C,D=z['C'].astype(np.float32),z['D']; G=[np.load(O+f'g/{i:02d}.npy').astype(np.float32) for i in range(16)]
p,r,U,f=cam.basis(0.); FP=cam.LENS*16/9*H; ii,jj=np.meshgrid((np.arange(W)+.5-W/2)/FP,(H/2-np.arange(H)-.5)/FP); V=(f+ii[...,None]*r+jj[...,None]*U).astype(np.float32); VL=np.linalg.norm(V,axis=-1); VN=V/VL[...,None]; ZD=D/VL      # ZD = distance straight ahead
yy,xx=np.mgrid[0:H,0:W].astype(np.float32)
S=lambda x:np.clip(x,0,1)**2*(3-2*np.clip(x,0,1)); mix=lambda a,b,k:a+(b-a)*k
P=dict(fx.P); T=np.exp(-D*P['k'])[...,None]; cs=np.clip(VN@cam.SUN,0,1)[...,None]; AMB=(np.array(P['amb'])*(1+.6*cs**2)+np.array(P['glow'])*(.10*cs**5+.30*cs**22)).astype(np.float32)*(1-T); BASE=C*T
lum=C.mean(-1,keepdims=True); ALB=np.clip(C/(cv2.GaussianBlur(lum,(0,0),14)[...,None]+.02),0,2.5)*np.array([.9,1.,.85],np.float32)      # how each leaf and trunk takes the logo's light
SPR={k:(lambda a:np.dstack([a[...,2::-1]*a[...,3:],a[...,3:]]))((lambda q:np.dstack([np.where(q[...,:3]<.04,q[...,:3]/12.92,((q[...,:3]+.055)/1.055)**2.4),q[...,3]]))(cv2.imread(O+f'sp/{k}.png',-1).astype(np.float32)/255)).astype(np.float32) for k in 'abrc'}
LX,LY,ZE=640,218,3.0; HS=128*ZE/FP; PRESS=8.0; END=10.0      # where the finished logo sits, how big it is
from scipy.interpolate import PchipInterpolator as PI, CubicSpline as CS
# flight of each layer: screen place and distance along the way; b and c swoop past you before they drop into place
K=lambda u,q:(CS(u,[a[0] for a in q],bc_type='clamped'),CS(u,[a[1] for a in q],bc_type='clamped'),CS(u,[math.log(a[2]) for a in q],bc_type=((1,-1.2),(1,0.))))
GAP=.13; LAY=dict(a=dict(t0=.40,t1=1.72,yaw=1.5,col=(.26,.62,1.2),k=K((0,.55,1),[(905,395,30.),(770,300,8.),(LX,LY,ZE)])),
 b=dict(t0=.80,t1=2.04,yaw=-1.5,col=(.42,.30,1.15),k=K((0,.42,.74,1),[(420,430,28.),(350,420,7.),(445,345,2.15),(LX,LY,ZE-GAP)])),
 c=dict(t0=1.08,t1=2.36,yaw=1.7,col=(1.3,.50,.24),k=K((0,.42,.74,1),[(790,455,30.),(930,430,7.),(850,345,1.95),(LX,LY,ZE-2*GAP)])))
def idle(t): return .20*math.sin(2*math.pi*(t-2.4)/5.6)*float(S((t-2.4)/1.2))*(1-float(S((t-PRESS+.1)/.3)))      # the finished logo turns slightly, so its layers show depth
def where(k,t):
    q=LAY[k]; u=float(np.clip((t-q['t0'])/(q['t1']-q['t0']),0,1)); e=u*(1.32-.32*u*u) if u<1 else 1.; e=min(e,1.); x,y,zz=float(q['k'][0](e)),float(q['k'][1](e)),math.exp(float(q['k'][2](e))); yaw=q['yaw']*(1-e)**1.1+idle(t); on=float(S(u/.16)) if t>q['t0'] else 0.
    if u>=1:
        g=idle(t); d={'a':0,'b':1,'c':2}[k]*GAP; zz=ZE-d*math.cos(g); x=LX-d*math.sin(g)*FP/ZE      # turns around the back layer
    if t>PRESS:
        d={'c':0.,'b':.10,'a':.20}[k]; v=min(1.,max(0.,t-PRESS-d)/.92); z0=zz; zz=z0-(z0-.16)*v**1.55; ex,ey=dict(c=(-.92,.10),b=(.98,.02),a=(-.12,.95))[k]; e=v**2.3; X=mix((x-W/2)/FP*z0,ex,e); Y=mix((H/2-LY)/FP*z0,ey,e)      # each layer flies past you on its own side
        x,y=W/2+X/zz*FP,H/2-Y/zz*FP; yaw=yaw+dict(c=.35,b=-.35,a=0.)[k]*float(S(v/.6)); on=float(S((zz-.17)/.12))
    return x,y,zz,yaw,on
def pos(x,y,zz): return p+(f+(x-W/2)/FP*r+(H/2-y)/FP*U)*zz
def SHEEN(t,x): return 1+.9*np.exp(-(((xx-x)+(yy-LY)*.45-mix(-260,260,(t-2.62)/.75))/34)**2)*(2.5<t<3.5)      # one glint crosses the finished logo
def put(img,k,t,gain):      # one layer, hidden by whatever tree is in front of it, with camera-style motion blur
    A=np.zeros((H,W,4),np.float32); s0=where(k,t-.5/30); s1=where(k,t+.5/30); mv=max(abs(s0[0]-s1[0]),abs(FP*HS*(1/s0[2]-1/s1[2]))); n=1 if mv<=1.2 else int(np.clip(mv/6,5,23))
    for m in range(n):
        x,y,zz,yaw,on=where(k,t+((m+.5)/n-.5)*.5/30*1.0)
        if on<=0 or zz<.14: continue
        c=pos(x,y,zz); cr=[c+(r*math.cos(yaw)+f*math.sin(yaw))*HS*a+U*HS*b for a,b in((-1,1),(1,1),(1,-1),(-1,-1))]; pt=[((q-p)@r/((q-p)@f)*FP+W/2,H/2-(q-p)@U/((q-p)@f)*FP) for q in cr]
        if min((q-p)@f for q in cr)<.03: continue
        src=SPR['b' if k=='b' else k]; M=cv2.getPerspectiveTransform(np.float32([[0,0],[768,0],[768,768],[0,768]]),np.float32(pt)); w=abs(pt[1][0]-pt[0][0]); 
        def wp(s,w=w):
            sm=max(0.,768/max(w,6)/2.2-.5); s=cv2.GaussianBlur(s,(0,0),sm) if sm>.3 else s; return cv2.warpPerspective(s,M,(W,H),flags=cv2.INTER_LINEAR)
        L=wp(src); lock=float(S((t-LAY['b']['t1']+.12)/.3)*(1-S((t-PRESS-.02)/.22)))
        if k=='b': L[...,:3]*=.6; L*=mix(.75,.45,lock); L=L+wp(SPR['r'])*np.array([2.2,2.2,2.2,1.],np.float32)*(1-lock)
        else: L[...,:3]*=gain; L[...,:3]*=SHEEN(t,x)[...,None]
        vis=S((ZD-zz)/.35+.5) if zz>.6 else 1.; A+=L*(np.asarray(vis,np.float32)[...,None] if np.ndim(vis) else 1.)*on/n
    return img*(1-np.clip(A[...,3:],0,1))+A[...,:3]
def light(c,col,I,h=0.):      # a small lamp hanging in the mist: glow in the air plus light on the trees around it
    o=(c-p).astype(np.float32); b=VN@o; h2=np.maximum((o@o)-b*b,0); hh=np.sqrt(np.maximum((o@o)-b*b,0)+.05); air=(np.arctan((D-b)/hh)+np.arctan(b/hh))/hh/(1+h2/1.1); X=VN*D[...,None]-o; d2=(X*X).sum(-1); col=np.array(col,np.float32)
    return (col*(air*.0105*I)[...,None]+ALB*col*(I*.075/(.25+d2)*np.exp(-D*.03))[...,None]).astype(np.float32)
RG=np.random.default_rng(12); NM=520; MP=RG.uniform([-6.5,-6,-.1],[2.5,5,4.4],(NM,3)); MF=RG.uniform(0,6.28,(NM,3)); MB=RG.uniform(.3,1,NM)**2
def motes(t,zoom=1.):
    k=2*np.pi/8; q=MP+np.stack([.32*np.sin(k*t+MF[:,0]),.25*np.sin(k*t+MF[:,1]),.24*np.sin(k*2*t+MF[:,2])],1)-p; zz=q@f; ok=zz>.7; a=(q@r)/np.maximum(zz,.1)*FP+W/2; b=H/2-(q@U)/np.maximum(zz,.1)*FP; L=np.zeros((H,W),np.float32)
    for i in np.where(ok&(a>3)&(a<W-4)&(b>3)&(b<H-4))[0]:
        if ZD[int(b[i]),int(a[i])]<zz[i]: continue
        s=np.clip(2.8/zz[i],.5,2.2); cv2.circle(L,(int(a[i]*16),int(b[i]*16)),int(s*16),float(MB[i]*(.6+.4*math.sin(3*k*t+MF[i,2]))*min(1.,1.5/s)),-1,cv2.LINE_AA,4)
    return cv2.GaussianBlur(L,(0,0),.8)+.35*cv2.GaussianBlur(L,(0,0),3)
# ---- the leaves: each piece of the logo drags the air with it, the leaves it passes swing after it and settle again ----
_X=(p+VN*D[...,None]).astype(np.float32); _g=np.clip((C[...,1]-np.maximum(C[...,0]*.98,C[...,2]*1.15))/(lum[...,0]+.01),0,1); LEAF=(S((_g-.03)/.12)*(ZD<14)).astype(np.float32); NEAR=LEAF*np.clip(FP*.040/np.maximum(ZD,1.6),0,19); _K=cv2.getStructuringElement(cv2.MORPH_ELLIPSE,(25,25)); wide=lambda a:cv2.GaussianBlur(cv2.dilate(a.astype(np.float32),_K),(0,0),8)      # a leaf moves as one piece, with a margin around it
_q=np.random.default_rng(21); _n=lambda s,a:(lambda b:(b-b.mean())/b.std()*a)(cv2.resize(cv2.GaussianBlur(_q.normal(size=(H//4,W//4)).astype(np.float32),(0,0),s*1.8),(W,H),interpolation=cv2.INTER_CUBIC)); PH1,PH2,VAR=_n(11,.42),_n(7,.5),1+_n(8,.18)
WAKE=[]
for _k in 'abc':
    _t=np.arange(LAY[_k]['t0'],LAY[_k]['t1']+.02,1/30); _P=[]
    for _s in _t: a=where(_k,_s); _P.append(pos(*a[:3]))
    _P=np.array(_P); best=np.full((H,W),1e9,np.float32); tc=np.zeros((H,W),np.float32); dirx=np.zeros((H,W),np.float32); diry=np.zeros((H,W),np.float32)
    for i,c in enumerate(_P):
        d=np.sqrt(((_X-c)**2).sum(-1)); m=d<best; best[m]=d[m]; tc[m]=_t[i]; v=(_P[min(i+1,len(_P)-1)]-_P[max(i-1,0)])*15; dirx[m]=v@r; diry[m]=v@U
    n=np.sqrt(dirx**2+diry**2+4.); _a=(np.exp(-(best/1.5)**2)+.10*np.exp(-best/3.5))*NEAR; _w=cv2.GaussianBlur((_a+1e-4).astype(np.float32),(0,0),14); g=lambda a:cv2.GaussianBlur((a*(_a+1e-4)).astype(np.float32),(0,0),14)/_w
    WAKE.append((g(tc+best*.06),wide(_a),g(dirx/n),g(diry/n)))
NEARW=wide(NEAR)
def sway(x,t):      # moves the leaves in the finished picture; near leaves move further than far ones
    dx=np.zeros((H,W),np.float32); dy=dx.copy()
    for tc,a,vx,vy in WAKE:
        s=t-tc; on=S(s/.16)*np.exp(-np.maximum(s,0)/.75); w=on*a*VAR; dx+=w*(vx*np.cos(6.6*s+PH1)*1.0+.30*np.sin(12.5*s+PH2)); dy+=w*(vy*np.cos(6.6*s+PH1)*.7+.42*np.sin(9.8*s+PH2+1)-.25*np.exp(-np.maximum(s,0)/.3))
    b=2*math.pi/8; br=.05*NEARW; dx+=br*np.sin(b*3*t+PH1*2+xx*.006); dy+=br*.6*np.sin(b*2*t+PH2+xx*.004)      # and a light breeze that never stops
    ox=-dx; oy=dy; return cv2.remap(x.astype(np.float32),xx+ox,yy+oy,cv2.INTER_CUBIC,borderMode=cv2.BORDER_REFLECT),float(np.hypot(ox,oy).max())
SHADE=1-.50*np.exp(-(((xx-640)/470)**2)**1.4-(((yy-480)/215)**2)**1.3)
def beams(t): a=t/.5; i=int(a); k=S(a-i); return G[i%16]*(1-k)+G[(i+1)%16]*k
BG=None      # film.py puts the real walk here
def frame(t):
    wake=float(S((t-2.15)/1.9)); dawn=float(S((t-.1)/1.6)); q=float(S((t-PRESS)/1.5)); ray=wake*1.05*(1+.5*math.exp(-max(0,t-3.0)/1.2)*S((t-2.2)/.7))
    night=np.array([.42,.72,1.05],np.float32)*.17*dawn; x=BASE*(night*(1-wake)+wake)+AMB*(np.array([.5,.8,1.1],np.float32)*.42*dawn*(1-wake)+wake)+np.array(P['glow'],np.float32)*(beams(t)*P['ray']*ray)[...,None]
    hit=lambda a,w=.10:float(S((t-a+w)/w))*math.exp(-max(0,t-a)/.20); fl=hit(LAY['c']['t1']-.03)*1.0; F1=dict(a=hit(LAY['a']['t1']-.03)*.55,b=hit(LAY['b']['t1']-.03)*.7,c=0.); pr=float(S((t-PRESS)/.12))*math.exp(-max(0,t-PRESS-.1)/.35)
    for k in 'abc':
        X,Y,Z,yaw,on=where(k,t)
        if on>0: x=x+light(pos(X,Y,max(Z,.5)-.12),LAY[k]['col'],on*(mix(1.15,.34,float(S((t-2.3)/1.3)))+1.0*fl+F1[k]*1.4+.7*pr)*(min(1.,Z/.9)))
    x,_=sway(x,t); wk=float(S((t-PRESS)/.40)) if BG else 0.
    if wk>0: x=mix(x,BG(t),wk)+(light(pos(LX,LY,max(.5,ZE-2.2*(t-PRESS))),(.62,.5,1.),.5*(1-float(S((t-PRESS-.15)/.6)))) if t<PRESS+.75 else 0)
    m=motes(t)*(1-wk); lm=cv2.GaussianBlur(x.mean(-1),(0,0),8); x=x+(m*np.clip(lm*2.2,0,1.1))[...,None]*np.array([1.,.84,.55],np.float32)
    txt=float(S((t-2.2)/.8))*(1-float(S((t-PRESS)/.4))); x=x*(1-(1-SHADE[...,None])*txt)
    g=mix(1.35,.86,float(S((t-2.2)/.9)))+.7*fl+.5*pr+.6*(F1['a']+F1['b'])
    for k in sorted('abc',key=lambda k:-where(k,t)[2]): x=put(x,k,t,g)
    if t<2.6 or (t>PRESS and not BG):
        zm=1.045-.045*float(S(t/2.6)) if t<2.6 else 1+.42*float(np.clip((t-PRESS)/1.7,0,1))**2.1
        x=cv2.warpAffine(x.astype(np.float32),np.float32([[zm,0,(1-zm)*W*.60],[0,zm,(1-zm)*H*.47]]),(W,H),flags=cv2.INTER_CUBIC,borderMode=cv2.BORDER_REFLECT)
    y=fx.grade(np.maximum(x,0))*float(S(t/.7))*(1-float(S((t-9.45)/.5))*(BG is None))
    y=y[...,::-1]; i=int(round(t*30)); i=133 if 132<i<161 else 205 if 204<i<234 else i; o=O+f'ov/{i:03d}.png'
    if os.path.exists(o): a=cv2.imread(o,-1).astype(np.float32)/255; y=y*(1-a[...,3:])+a[...,:3]*a[...,3:]
    n=np.random.default_rng(int(t*30)).normal(0,.0035,(H,W,1)); return (np.clip(y+n,0,1)*255+.5).astype(np.uint8)
if __name__=='__main__':
    if sys.argv[1]=='at':
        F=[cv2.resize(frame(float(t)),(960,576),interpolation=cv2.INTER_AREA) for t in sys.argv[2:]]; F+= [F[-1]*0]*(len(F)%2); cv2.imwrite(O+'t.jpg',np.vstack([np.hstack(F[i:i+2]) for i in range(0,len(F),2)]),[1,90]); sys.exit()
    a,b=int(sys.argv[1]),int(sys.argv[2])
    for i in range(a,300,b):
        if not os.path.exists(O+f'f/{i:03d}.jpg'): cv2.imwrite(O+f'f/{i:03d}.jpg',frame(i/30),[1,96])
    print('part',a)
