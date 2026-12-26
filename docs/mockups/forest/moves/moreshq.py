# The page moves of Forest that hide the change with weather, fire or leaves, in 1920 x 1080 (from pages.py; pixel sizes x 1.44)
import math,numpy as np,cv2
import crewhq as Q,matchhq as M,spots,path
from crewhq import W,H,K,ss,xx,yy,warp,sprite,ease,smp,N1,N2,N3,proj,FP,place
from matchhq import night
R_=1.44; x_,y_=xx/R_,yy/R_; HD=0
Q.PL.update(game='hq/st/game.exr',match='hq/st/match.exr')
G2=np.random.default_rng(8); _=[(G2.uniform(0,6.28),G2.uniform(.0,.75),G2.uniform(260,520),G2.integers(0,95),G2.uniform(-3,3)) for _ in range(20)]; FF=G2.uniform(0,1,(34,6)); EM=G2.uniform(0,1,(110,4))
GU=[(G2.normal(0,.16),G2.uniform(-.05,1.08),G2.uniform(70,270)*(1.0 if G2.random()<.8 else 1.7),G2.integers(0,95),G2.uniform(-3,3),bool(G2.random()<.5),G2.uniform(0,6.28),G2.uniform(.55,1.1)) for _ in range(120)]; GU.sort(key=lambda a:a[2])
ONE=np.ones((H,W),np.float32)
def page(n,fo,**a): return Q.page(n,fo,**a)
def over(o,pg,m): return Q.over(o,pg,m)
def flies(o,t,k,conv=None,c=0.):
    if k<=0: return o
    L=np.zeros((H,W),np.float32)
    for a in FF:
        x=W*(a[0]+.05*math.sin(t*(.6+a[2])+a[3]*6)); y=100+(H-100)*(a[1]+.06*math.sin(t*(.5+a[4])+a[5]*6)); g=(.35+.65*math.sin(t*(1.6+a[2]*1.5)+a[5]*6)**2)*np.clip(k*1.8-a[3]*.8,0,1); r=R_*(2.0+1.4*a[4])
        if conv is not None:
            s=ss(c*1.35-.35*a[2],0,1); an=(1-s)*3.2*(a[3]-.2); dx,dy=x-conv[0],y-conv[1]; m=1-s; x=conv[0]+m*(dx*math.cos(an)-dy*math.sin(an)); y=conv[1]+m*(dx*math.sin(an)+dy*math.cos(an)); g=max(g,s)
        cv2.circle(L,(int(x*16),int(y*16)),int(r*16),float(g),-1,cv2.LINE_AA,4)
    L=L+1.1*cv2.GaussianBlur(L,(0,0),5*R_)+1.6*cv2.GaussianBlur(L,(0,0),14*R_); return 1-(1-np.clip(o,0,1))*(1-np.clip(L[...,None]*np.array([.22,.92,.86]),0,1))
def game_match(p,T):
    d=ss(p,.0,.42); g=ss(p,.40,.62); dq=lambda s:(0,0,-.16*s,0,-2.0*s); fo=0
    if g<1: a=place('game',T,dq(ease(p*.8)*1.2)); fo=night(a,d,.30)*(1-.35*d); sw=np.clip(ss(p*1.75-.35*(xx+yy)/(W+H),.0,.36),0,1)[...,None]; fo=a*(1-sw)+fo*sw
    if g>0: b=night(place('match',T,(0,0,.10*(1-ease(p)),0,1.6*(1-ease(p)))),1.); b=b*(.65+.35*ss(p,.6,1)); fo=b if g>=1 else fo*(1-g)+b*g
    o=fo; pa,pb=1-ss(p,.14,.44),ss(p,.55,.95)
    if pa>0: o=over(o,page('game',fo),pa*ONE)
    if pb>0: o=over(o,page('match',fo,dy=16*R_*(1-ss(p,.55,1))),pb*ONE)
    return flies(o,T,math.sin(math.pi*min(1,p))**.7)
def fogsheet(t,s=1.): return .5+.23*smp(N3,x_*.20*s-t*46,y_*.30*s+t*5)+.10*smp(N1,x_*.33*s-t*85,y_*.45*s)+.018*smp(N2,x_*.5*s-t*120,y_*.6*s)
def game_crew(p,T):
    k=ss(p,.0,.5); g=ss(p,.46,.60); f1=1.6*k**2.6; f2=.9*(1-ss(p,.5,1.))**2.2; fo=0
    if g<1: fo=place('game',T,(0,.35*ease(p),0,0,0),fog=f1 if p>0 else 0)
    if g>0: b=place('crew',T,(0,-.40*(1-ease(p)),0,2.0*(1-ease(p)),0),fog=f2); fo=b if g>=1 else fo*(1-g)+b*g
    o=fo; F=fogsheet(p*1.5); fr=1.45-2.3*ss(p,.02,.52); ma=1-ss((1-xx/W)*-1+1-fr+.45*(F-.5)*2,-.42,.30)
    if p<.56: o=over(o,page('game',fo),ma*(1-ss(p,.40,.56)))
    q=ss(p,.62,.98)
    if q>0: o=over(o,page('crew',fo),np.clip(ss(q*1.5-F*.62,.0,.5),0,1))
    d=np.clip((ss(p,.05,.48)*(1-ss(p,.55,.93)))*1.25*(F+.45)*np.clip(1.25-ma,0,1)**.8 if p<.56 else (1-ss(p,.55,.95))*1.25*(F+.45),0,.97)[...,None]; x0,y0,_=proj(FP+[0,0,.5],spots.P['crew']); gl=np.exp(-((xx-x0)**2+(yy-y0)**2)/(2*(250*R_)**2))[...,None]*ss(p,.40,.62); n=ss(p,.35,.75)
    col=np.array([.45,.485,.46])*(1-n)+np.array([.20,.19,.19])*n; col=col*(.75+.45*(F[...,None]-.2))+gl*np.array([.05,.24,.52]); return o*(1-d)+col.astype(np.float32)*d
def match_crew(p,T):
    x0,y0,_=proj(FP+[0,0,.35],spots.P['crew']); ig=ss(p,.50,.62); r=ss(p,.52,1.)**1.25*1500; fo=0; g=ss(p,.28,.46)
    if g<1: fo=night(place('match',T,(0,0,0,-3*ease(p),0)),1.)*(1-.45*g)
    if g>0: b=place('crew',T,(0,.0,0,1.5*(1-ease(p)),0),fire=ig); fo=b if g>=1 else fo*(1-g)+b*g
    o=fo; pa=1-ss(p,.08,.40)
    if pa>0: o=over(o,page('match',fo),pa*ONE)
    R=np.sqrt((xx-x0)**2+(yy-y0)**2)/R_+22*(smp(N3,x_*.3,y_*.3+T*60)); o=over(o,page('crew',fo),1-ss(R,r-420,r)) if p>.52 else o
    ring=np.exp(-((R-r+60)/170)**2)*ss(p,.52,.58)*(1-ss(p,.60,.88)); o=o+(ring[...,None]*np.array([.02,.09,.22]))*(1-np.clip(o,0,1)); fl=math.exp(-((p-.56)/.05)**2); o=o+fl*np.exp(-((xx-x0)**2+(yy-y0)**2)/(2*(210*R_)**2))[...,None]*np.array([.35,.72,1.])
    return flies(o,T,ss(p,.0,.22)*(1-ss(p,.53,.60)),(x0,y0),ss(p,.10,.54))
def crew_match(p,T):
    x0,y0,_=proj(FP+[0,0,.2],spots.P['crew']); g=ss(p,.55,.86); F=smp(N1,x_*.62,y_*.62)*.5+smp(N2,x_*.8,y_*.8)*.28+smp(N3,x_*.5,y_*.5)*.35; R=(np.sqrt(((xx-x0)*.82)**2+(yy-y0)**2)/R_-10)/900+.085*F; f=-.14+1.32*np.clip(p/.76,0,1)**1.25; d=R-f
    fo=0
    if g<1: fo=place('crew',T,(0,0,0,2.0*ease(p),0),fire=1-.75*ss(p,.35,.8),fl=(1+.5*math.sin(math.pi*min(1,p*2)))*(1-ss(p,.45,.85)))
    if g>0: b=night(place('match',T,(0,0,.08*(1-ease(p)),0,0)),1.); fo=b if g>=1 else fo*(1-g)+b*g
    o=over(fo,page('match',fo),ss(-d,.10,.30)*ss(p,.30,.7))
    if p<.97: ch=ss(d,.0,.10)[...,None]; pg=page('crew',fo)*(.25+.75*ch); o=over(o,pg,ss(d,-.006,.006)); e1=np.exp(-(d/.010)**2)*(1.05+.35*smp(N2,x_*2,y_*2+T*200)); e2=np.exp(-(np.abs(d)/.045)); gl=np.clip(e1,0,1.3)[...,None]*np.array([.18,.60,1.])+e2[...,None]*np.array([.0,.10,.34]); o=1-(1-np.clip(o,0,1))*(1-np.clip(gl,0,1))
    L=np.zeros((H,W),np.float32)
    for a in EM:
        b=(p*1.25-a[2]*.95)/.42
        if 0<b<1: an=a[0]*6.28; rr=(a[2]*.92)*900*R_; x=x0+math.cos(an)*rr*1.2+40*R_*math.sin(b*5+a[3]*6); y=y0-abs(math.sin(an))*rr-150*R_*b*(.4+a[1]); cv2.circle(L,(int(x*16),int(y*16)),int(16*R_*(2.3-1.5*b)*(0.6+a[3])),float((1-b)),-1,cv2.LINE_AA,4)
    L=L+.8*cv2.GaussianBlur(L,(0,0),4*R_); return 1-(1-np.clip(o,0,1))*(1-np.clip(L[...,None]*np.array([.12,.48,1.]),0,1))
def streak(o,x0,y0,k):
    b=np.clip(o-.42,0,1)*1.6; b=cv2.resize(b,(W//4,H//4),interpolation=cv2.INTER_AREA); Mm=lambda s:np.array([[s,0,x0/4*(1-s)],[0,s,y0/4*(1-s)]],np.float32)
    for s in(1.04,1.08,1.17,1.36): b=(b+cv2.warpAffine(b,Mm(s),(W//4,H//4),borderMode=cv2.BORDER_REPLICATE)*.98)/1.85
    return o+cv2.resize(b,(W,H),interpolation=cv2.INTER_CUBIC)*k
def game_set(p,T):
    k=math.exp(-((p-.47)/.20)**2); g=ss(p,.38,.56); sx=W*(1.05-1.0*p) ; sy=H*.16; fo=0
    if g<1: s=ss(p,0,.56)**1.6; fo=place('game',T,(.25*s,0,0,18*s,2*s))
    if g>0: s=(1-ss(p,.38,1.))**1.7; b=place('set',T,(-.30*s,0,0,-17*s,2*s)); fo=b if g>=1 else fo*(1-g)+b*g
    o=fo; pa,pb=1-ss(p,.10,.36),ss(p,.60,.92)
    if pa>0: o=over(o,page('game',fo,dx=-520*R_*1.3*ss(p,0,.47)**1.6),pa*ONE)
    if pb>0: o=over(o,page('set',fo,dx=190*R_*1.3*(1-ss(p,.5,1))**2),pb*ONE)
    v=int(120*4*1.87*abs(ss(p+.012,0,1)-ss(p-.012,0,1))*k)|1; o=cv2.blur(o,(v,1)) if v>3 else o
    if k>.01:
        o=streak(o,sx,sy,.42*k); r=np.sqrt((xx-sx)**2+((yy-sy)*1.1)**2)/R_; w=(np.exp(-(r/(110+330*k))**2)*.62*k+k**3*.19)[...,None]; o=1-(1-np.clip(o,0,1))*(1-np.clip(w*np.array([.60,.86,1.]),0,1))
    return o
def crew_set(p,T):
    F=.05*np.sin(yy/H*7+1)+.03*np.sin(yy/H*17+p*9); fr=-.42+2.06*ss(p*.94+.03,0,1); m=1-ss(xx/W+F,fr-.10,fr+.10)
    if m.min()<1: a=place('crew',T,(0,0,0,-1.5*ease(p),0),lean=.55*ss(p,.02,.3)); o1=over(a,page('crew',a),ONE)
    if m.max()>0: b=place('set',T,(-.12*(1-ease(p)),0,0,-1.5*(1-ease(p)),0)); o2=over(b,page('set',b),ONE)
    Mk=m[...,None]; o=o1 if m.max()<=0 else o2 if m.min()>=1 else o1*(1-Mk)+o2*Mk; L=np.zeros((H,W,4),np.float32)
    for dx,y,sz,f0,ro,fl,ph,br in GU:
        x=fr+dx
        if not -.22<x<1.22: continue
        S=warp(sprite((f0+p*70)%path.NLEAF),x*W,(y+.05*math.sin(ph+p*8)-.06*(x-.5)+.10*(x-.5)**2)*H,sz*R_,ro+p*3,fl); S[...,:3]*=br*.72; L=L*(1-S[...,3:])+S
    L=cv2.blur(cv2.blur(L,(37,1)),(19,1)); return o*(1-L[...,3:])+L[...,:3]
