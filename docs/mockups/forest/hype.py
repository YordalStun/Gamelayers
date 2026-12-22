# Big moments (pentakill, ace): five claw slashes, one per kill, then the word slams in and everything catches fire.
import sys,os,math,cv2,numpy as np
from PIL import Image,ImageDraw,ImageFont
import extras as X
W,H=1280,720; CX,CY=640,186; ss=X.ss
TS=[.20,.34,.47,.59,.70]; T5=.94; HOLD=3.95; OUT=.6
KIND={'penta':dict(word='PENTAKILL',px=150,hw=345,ramp=[(0,0,0),(.03,.13,.01),(.09,.58,.10),(.30,.97,.55),(.88,1.,1.)],rim=(.30,.95,.55),top=(.90,.98,1.),mid=(.36,.80,1.),low=(.04,.34,.72),dark=(.05,.10,.05)),
      'ace':dict(word='ACE',px=172,hw=238,ramp=[(0,0,0),(.01,.03,.30),(.03,.30,1.),(.25,.75,1.),(.85,.98,1.)],rim=(.15,.55,1.),top=(.95,1.,1.),mid=(.40,.80,1.),low=(.02,.06,.70),dark=(.03,.05,.14))}
R=np.random.default_rng(7)
def tile(n=512,octs=((8,1.),(16,.55),(32,.32),(64,.18),(128,.09)),seed=1):
    g=np.random.default_rng(seed); o=np.zeros((n,n),np.float32)
    for k,a in octs: q=np.pad(g.random((k,k)).astype(np.float32),2,mode='wrap'); m=n//k; o+=a*cv2.resize(q,None,fx=m,fy=m,interpolation=cv2.INTER_CUBIC)[2*m:2*m+n,2*m:2*m+n]
    o-=o.min(); o/=o.max(); r=np.argsort(np.argsort(o.ravel())).reshape(n,n)/(n*n); return (.5*o+.5*r).astype(np.float32)
N1,N2=tile(seed=1),tile(seed=2); yy,xx=np.mgrid[0:H,0:W].astype(np.float32); hy,hx=np.mgrid[0:H//2,0:W//2].astype(np.float32)
def noi(n,x,y): return cv2.remap(n,np.mod(x,512).astype(np.float32),np.mod(y,512).astype(np.float32),cv2.INTER_LINEAR,borderMode=cv2.BORDER_WRAP)
def ramp(v,k): v=np.clip(v,0,1)*4; r=np.array(KIND[k]['ramp'],np.float32); i=np.minimum(v.astype(int),3); f=(v-i)[...,None]; return r[i]*(1-f)+r[i+1]*f
def poly(p,m=None,v=1.): m=np.zeros((H,W),np.float32) if m is None else m; cv2.fillPoly(m,[np.round(np.asarray(p)*16).astype(np.int32)],v,cv2.LINE_AA,4); return m
def add(o,c,m): m=m[...,None]; return o*(1-m)+np.concatenate([np.broadcast_to(np.asarray(c,np.float32),m.shape[:2]+(3,))*m,m],-1)
_c={}
def base(k):        # everything that does not change from frame to frame
    if k in _c: return _c[k]
    K=KIND[k]; hw=K['hw']; sk=.24; ax=xx-CX+(yy-CY)*sk; ay=yy-CY; plate=np.zeros((H,W),np.float32)
    for sd in(-1,1):
        row=noi(N1,yy*0+(37 if sd>0 else 211),yy*6.1)*.6+noi(N2,ax*.10,yy*13)*.4; e=hw-34+128*np.clip(row-.30,0,1)**1.35*(1-.45*(ay/74)**2); plate=np.maximum(plate,np.clip((e-ax*sd)*.8,0,1)*(ax*sd>=-1))
    plate*=np.clip((72+13*(noi(N2,xx*1.1,yy*0+90)-.5)+7*(noi(N1,xx*5,yy*.6)-.5)-np.abs(ay)-np.clip(np.abs(ax)-hw+40,0,99)*.34)*.8,0,1)
    b=cv2.rotate(cv2.imread('assets/tex/jolcham_oak_bark_01_diff.jpg'),cv2.ROTATE_90_CLOCKWISE); d=cv2.rotate(cv2.imread('assets/tex/jolcham_oak_bark_01_disp.jpg',0),cv2.ROTATE_90_CLOCKWISE); f=900/b.shape[1]; b,d=[cv2.resize(a,(900,int(a.shape[0]*f)),interpolation=cv2.INTER_AREA)[:240].astype(np.float32)/255 for a in(b,d)]
    B=np.zeros((H,W,3),np.float32); D=np.zeros((H,W),np.float32); y0,x0=CY-120,CX-450; B[y0:y0+240,x0:x0+900]=b; D[y0:y0+240,x0:x0+900]=(d-d.min())/(np.ptp(d)+1e-6); lum=B.mean(-1,keepdims=True); lum=np.clip((lum-.12)*1.5,0,1); e=plate-cv2.erode(plate,np.ones((5,5))); up=np.clip(plate-np.roll(plate,3,0),0,1); body=lum*np.array(K['dark'])*3.2+np.array([.035,.035,.04]); body=body*(.55+.45*ss(np.abs(yy-CY),30,80)[...,None])+up[...,None]*np.array(K['rim'])*.30
    crack=np.clip(1-ss(D,np.quantile(D[y0:y0+240,x0:x0+900],.03),np.quantile(D[y0:y0+240,x0:x0+900],.20)),0,1)*plate
    # the word: heavy letters, metal-like, with two claw cuts through them
    F=ImageFont.truetype('assets/font/barlow-condensed-latin-900-italic.woff',K['px']); wd=K['word']; sp=5 if k=='penta' else 20; im=Image.new('L',(W,H),0); dr=ImageDraw.Draw(im); tw=sum(F.getlength(c) for c in wd)+sp*(len(wd)-1); x=CX-tw/2-4
    for c in wd: dr.text((x,CY),c,font=F,fill=255,anchor='lm'); x+=F.getlength(c)+sp
    a=np.asarray(im,np.float32)/255; ys=np.where(a.max(1)>.5)[0]; a=np.roll(a,CY-(ys[0]+ys[-1])//2,0); ys=np.where(a.max(1)>.5)[0]; t0,t1=ys[0],ys[-1]
    cut=np.zeros((H,W),np.float32)
    for s in((-.27,.30) if k=='penta' else (-.22,.30)): u=np.linspace(0,1,24); c=np.stack([CX+s*tw+58-116*u+10*np.sin(u*3.1),t0-8+(t1-t0+16)*u],1); wv=5.2*np.sin(np.pi*np.clip(u,.02,.98))**.6; poly(np.r_[c+np.c_[wv,wv*0],(c-np.c_[wv,wv*0])[::-1]],cut)
    a=a*(1-cut); v=np.clip((yy-t0)/(t1-t0),0,1); gr=noi(N1,xx*.35,yy*5)*.16-.08; v2=np.clip(v+gr*.6,0,1)[...,None]; c=np.where(v2<.5,np.array(K['top'])*(1-v2*2)+np.array(K['mid'])*v2*2,np.array(K['low'])*(1-(v2-.5)*2)**1+np.array(K['mid'])*(v2-.5)*2); c=c*(1+gr[...,None])
    rim=np.clip(a-np.roll(np.roll(a,3,0),2,1),0,1)[...,None]; sh=np.clip(a-np.roll(np.roll(a,-3,0),-2,1),0,1)[...,None]; c=c+(1-c)*rim*.85; c=c*(1-sh*.6); out=cv2.GaussianBlur(cv2.dilate(a,np.ones((13,13))),(0,0),1.5); T=np.concatenate([np.array([.01,.015,.01])*out[...,None],out[...,None]],-1).astype(np.float32); T=X.on4(T,np.concatenate([np.clip(c,0,1)*a[...,None],a[...,None]],-1).astype(np.float32))
    # small line underneath, on its own little shard
    F2=ImageFont.truetype('assets/font/barlow-condensed-latin-800-normal.woff',27); im=Image.new('L',(W,H),0); dr=ImageDraw.Draw(im); s='5 KILLS   /   HIGHLIGHT SAVED'; w2=sum(F2.getlength(q)+2.2 for q in s); x=CX-w2/2+18-22; tx0=x
    for q in s: dr.text((x,CY+103),q,font=F2,fill=255,anchor='lm'); x+=F2.getlength(q)+2.2
    st=np.asarray(im,np.float32)/255; h2=w2/2+44; tab=poly([(CX+q-22-y*sk,CY+103+y) for q,y in((-h2,-19),(h2+14,-19),(h2,-3),(h2+20,19),(-h2+12,19),(-h2-14,4))]); sub=add(np.zeros((H,W,4),np.float32),np.array(K['dark'])*.5,tab*.94); S0,X.S=X.S,2.5
    try: sub=X.on4(sub,X.mark(W,H,tx0-24,CY+103,11*2.5))
    finally: X.S=S0
    sub=add(sub,(.93,.97,.96),st); _c[k]=(plate,body.astype(np.float32),crack,T,a,cut,sub,D); return _c[k]
def claw(i,k,p,grow):   # one slash: a long tapered tear with ragged edges; p = how far it has been drawn
    st=KIND[k]['hw']*2*.86/5; x=CX+(i-2)*st; u=np.linspace(0,max(.02,p),40); g=np.random.default_rng(20+i); c=np.stack([x+78-156*u+16*np.sin(u*math.pi),CY-128+252*u+(6,-8,4,-6,8)[i]],1); wd=(11.5+2*(i==2))*grow*np.sin(math.pi*np.clip(u/max(p,.02),0,1)**.75)**.8*(1+.35*(g.random(40)-.5)); n=np.array([.85,.53]); return np.r_[c+n*wd[:,None],(c-n*wd[:,None])[::-1]]
def vine(p0,a,L,curl,g,seed,w0=9.,th=True):  # a thorny whip that shoots out
    n=46; gg=np.random.default_rng(seed); s=np.linspace(0,1,n)*g; an=a+curl*s**1.6+.22*np.sin(s*9+seed); st=L*g/(n-1); c=np.array(p0)+np.cumsum(np.stack([np.cos(an),np.sin(an)],1)*st,0); nn=np.stack([-np.sin(an),np.cos(an)],1); wd=w0*(1-np.linspace(0,1,n)**1.3)*(.35+.65*g)+.4; P=[np.r_[c+nn*wd[:,None],(c-nn*wd[:,None])[::-1]]]
    if th:
        for j in range(3,n-3,3): sd=1 if (j//3)%2 else -1; q=c[j]; t=np.array([math.cos(an[j]),math.sin(an[j])]); L2=(wd[j]*1.5+9)*gg.uniform(.8,1.25); P.append(np.array([q+t*wd[j]*.9+nn[j]*sd*wd[j]*.6,q+nn[j]*sd*(wd[j]+L2)+t*L2*.75,q-t*wd[j]*.9+nn[j]*sd*wd[j]*.6]))
    return P,c
def antler(s,g,k):       # the forest king's antlers rise behind the word
    P=[]; main,c=vine((CX+s*(KIND[k]['hw']-175),CY-52),-math.pi/2+s*1.50,290,-s*.52,g,3,13,False); P+=main
    for j,(f,L,da) in enumerate(((.20,48,-1.15),(.42,68,-1.0),(.63,62,-.9),(.82,40,-.76))):
        if g>f: q=c[int(f*45/max(g,.01)*1.) if f<g else -1]; P+=vine(q,-math.pi/2+s*(1.50+da)+(-s*.52*f**1.6)*.4,L,-s*.42,min(1,(g-f)/(1-f)*1.6),5+j,8.5,False)[0]
    return P
SP=[(R.uniform(0,6.283),R.uniform(.35,1.)**1.2,R.uniform(.5,1.15),R.uniform(1.,2.6)) for _ in range(150)]; EM=[(R.uniform(-1,1),R.uniform(0,2.6),R.uniform(45,120),R.uniform(0,6.28),R.uniform(1.2,2.8)) for _ in range(90)]
CS=[[(R.uniform(0,1),R.uniform(-.9,.9),R.uniform(250,820),R.uniform(.18,.42)) for _ in range(20)] for _ in range(5)]
def frame(t,k='penta'):
    o=X.game(W,H,t); q=t-.35
    if not 0<=q<HOLD+OUT+.1: return o
    K=KIND[k]; plate,body,crack,T,ta,cut,sub,D=base(k); b=q-T5; L=np.zeros((H,W,4),np.float32); G=np.zeros((H,W),np.float32); F=np.zeros((H,W),np.float32); sc=1.
    en=min(1,q/.15); drop=-(1-en)**2*250
    hit=[max(0,q-a) for a in TS]; amp=sum(5.5*math.exp(-a*17) for a,z in zip(hit,TS) if q>z)+(19*math.exp(-b*8.5) if b>0 else 0)+(7*math.exp(-(q-.15)*18) if q>.15 else 0); shx,shy=amp*math.sin(q*71),amp*.8*math.cos(q*57+1)
    # smoke and shade behind, so it reads on a bright map
    pu=(1-math.exp(-max(0,b)*4)) if b>0 else 0; n=noi(N2,hx*.8+q*14,hy*1.1+q*46); r=np.hypot((hx-CX/2)/(K['hw']*.62+95*pu),(hy-CY/2)/(62+38*pu)); smoke=np.clip(1.3-r,0,1)*ss(n+.55*(1-r),.25,.85)*(.52*en+.30*pu*math.exp(-max(0,b)*.9)); smoke=cv2.resize(smoke,(W,H))
    # thorns whip out from both ends, antlers rise (pentakill)
    if b>-.03:
        g=1-(1-min(1,(b+.03)/.30))**3; sway=.03*math.sin(q*2.3); m=np.zeros((H,W),np.float32); V=[]
        if k=='penta':
            for s in(-1,1): V+=antler(s,1-(1-min(1,(b+.03)/.38))**3,k)
        for j,(y,a,Ln,cu) in enumerate(((-34,-.62,250,.95),(-6,-.12,300,-.75),(26,.34,235,-1.25),(50,.75,175,-1.5)) if k=='penta' else ((-44,-.95,215,.9),(-22,-.42,300,.75),(2,.02,330,-.7),(28,.42,270,-1.1),(52,.85,190,-1.4))):
            for s in(-1,1): an=a+sway*(j+1); V+=vine((CX+s*(K['hw']-30),CY+y),an if s>0 else math.pi-an,Ln,cu if s>0 else -cu,g,11+j*2+(s>0))[0]
        for p in V: poly(p,m)
        rim=np.clip(m-np.roll(np.roll(m,3,0),0,1),0,1); under=np.clip(m-np.roll(m,-3,0),0,1); L=add(L,(.035,.045,.045),m); L[...,:3]+=(rim*(.55+.6*math.exp(-max(0,b)*3)))[...,None]*np.array(K['rim'])*.62+(under*.22)[...,None]*np.array(K['rim'])*.5; F=np.maximum(F,m*.27)
    # the bark slab
    M=np.float32([[1,0,0],[0,1,drop]]); mv=(lambda a:cv2.warpAffine(a,M,(W,H))) if drop<-.5 else (lambda a:a); pl=mv(plate); L=X.on4(L,np.concatenate([mv(body)*pl[...,None],pl[...,None]],-1)*.97)
    heat=.25+.25*sum(q>z for z in TS)/5+(.45*math.exp(-b*1.8)+.12 if b>0 else 0); cr=mv(crack)*heat*(.45+.75*noi(N2,xx*.7+q*22,yy*.7-q*30)); E=cr*.75
    # five claws
    tear=np.zeros((H,W),np.float32); core=np.zeros((H,W),np.float32)
    for i,z in enumerate(TS):
        if q<=z: continue
        a=q-z; p=min(1,a/.055); gr=1+.35*math.exp(-a*14)-.12*min(1,a*3); P=claw(i,k,p,gr); poly(P,tear); hot=np.zeros((H,W),np.float32); c0=P.mean(0); poly((P-np.r_[P[:40]*.5+P[40:][::-1]*.5,(P[:40]*.5+P[40:][::-1]*.5)[::-1]])*.62+np.r_[P[:40]*.5+P[40:][::-1]*.5,(P[:40]*.5+P[40:][::-1]*.5)[::-1]],hot); core=np.maximum(core,hot*(.62+.75*math.exp(-a*6)))
        for u,vx,vv,lf in CS[i]:   # sparks thrown off the claw
            if a<lf+u*.05:
                f=max(0,a-u*.05)/lf
                if f<=0: continue
                st=K['hw']*2*.86/5; x0=CX+(i-2)*st+78-156*u; y0=CY-128+252*u; dx,dy=-.45+vx*.9,.75+.5*vx; d=vv*lf*(1-(1-f)**2)*.5; x,y=x0+dx*d,y0+dy*d*.55+130*(f*lf)**2*3; ln=.05*vv*(1-f)+2; cv2.line(G,(int(x*16),int(y*16)),(int((x-dx*ln)*16),int((y-dy*ln*.55)*16)),float(1.1*(1-f)),1,cv2.LINE_AA,4)
    L=add(L,(.0,.0,.0),np.clip(cv2.GaussianBlur(cv2.dilate(tear,np.ones((5,5))),(0,0),1.2),0,1)*.92); dim=1. if b<0 else .72; E=np.maximum(E*(1-tear),core*dim*(.72+.4*noi(N1,xx*.9,yy*.9-q*160)))
    # the word slams down
    s=q-(T5-.10)
    tl=None
    if s>0:
        sc=1+1.5*(1-min(1,s/.10))**1.0 if s<.10 else 1-.05*math.exp(-b*11)*math.cos(b*32); al=min(1,s/.07); m=cv2.getRotationMatrix2D((CX,CY),0,sc); tl=cv2.warpAffine(T,m,(W,H),flags=cv2.INTER_LINEAR)*al
        if s<.10: tl=(tl+sum(cv2.warpAffine(T,cv2.getRotationMatrix2D((CX,CY),0,sc+e*.018),(W,H))*al for e in range(1,14)))/14
        E=E*(1-.94*tl[...,3]); L=X.on4(L,tl); Tm=cv2.warpAffine(ta,m,(W,H)); F=np.maximum(F,Tm*(b>0))
        if b>0:
            E=np.maximum(E,cut*plate*(.75+.3*math.sin(q*9))); sw=np.exp(-((xx-.24*(CY-yy)-(CX-520+1500*(b-.35)))/34)**2)+.6*np.exp(-((xx-.24*(CY-yy)-(CX-520+1500*(b-1.9)))/26)**2); L[...,:3]+=(sw*ta*.55+ta*.8*math.exp(-b*9))[...,None]*(1-L[...,:3])
            s2=min(1,max(0,b-.16)/.14); sl=cv2.warpAffine(sub,np.float32([[1,0,-46*(1-s2)**2],[0,1,0]]),(W,H))*s2; E*=1-sl[...,3]; L=X.on4(L,sl)
    # fire licks up from the slab and the letters
    lev=(.30+.10*sum(q>z for z in TS)/5)*en if b<0 else .62+.62*math.exp(-b*1.5)
    src=np.maximum(F,pl*.62*en); src=cv2.GaussianBlur(cv2.resize(src,(W//2,H//2),interpolation=cv2.INTER_AREA),(0,0),1.6); wob=(noi(N2,hx*1.5,hy*1.2+q*170)-.5)*34+(noi(N1,hx*4,hy*3+q*300)-.5)*12; ht=np.zeros_like(src); st=5.6 if k=='ace' else 5.0
    for j in range(20): ht=np.maximum(ht,cv2.remap(src,(hx+wob*(j/19)**.8).astype(np.float32),(hy+st*j*.8).astype(np.float32),cv2.INTER_LINEAR)*(1-j/20))
    ht=cv2.resize(ht,(W,H),interpolation=cv2.INTER_CUBIC); wx=xx+(noi(N2,xx*.9,yy*.8+q*260)-.5)*46; fn=.50*noi(N1,wx*2.3,yy*.85+q*430)+.32*noi(N2,wx*4.4,yy*1.7+q*620)+.18*noi(N1,wx*8.5,yy*3.6+q*820); fl=ss(ht*lev*1.5-fn*.95,.0,.30)*np.clip(ht*1.9,0,1); fl=fl**1.15*(.46+.62*np.clip(ht,0,1)**1.2); keep=1-.90*np.clip((tl[...,3] if tl is not None else 0)+pl*.80,0,1); fl=fl*keep; L=add(L,(0,0,0),np.clip(fl*1.9,0,.88)*(1-(np.clip(tl[...,3]*1.2,0,1) if tl is not None else 0)))      # fire is solid enough to show on a bright sky
    # sparks and embers
    if b>0:
        for a,v,sq_,sz in SP:
            lf=.45+.75*sq_
            if b>lf: continue
            d=900*v*(1-math.exp(-b*3.4))/3.4*1.25; x=CX+math.cos(a)*(K['hw']*.75+d); y=CY+math.sin(a)*(45+d*.42)+160*b*b; f=b/lf; ln=70*v*math.exp(-b*3.4)+2; cv2.line(G,(int(x*16),int(y*16)),(int((x-math.cos(a)*ln)*16),int((y-math.sin(a)*ln*.42)*16)),float((1-f)*1.1),1+(sz>2.25),cv2.LINE_AA,4)
    for x0,d,v,ph,sz in EM:
        z=(q-.5-d)%2.6 if q>.5+d else -1
        if 0<z<1.5: x=CX+x0*(K['hw']+90)+16*math.sin(z*4+ph); y=CY-40-v*z; f=1-z/1.5; cv2.circle(G,(int(x*16),int(y*16)),int(16*sz*.62*f+6),float(.95*f),-1,cv2.LINE_AA,4)
    g1=np.clip(G+1.1*cv2.GaussianBlur(G,(0,0),3.2),0,1.2)
    glow=cv2.resize(cv2.GaussianBlur(cv2.resize(np.maximum(np.maximum(E,fl*.8),(tl[...,3] if tl is not None else 0)*(.16+.34*math.exp(-max(0,b)*6))*(b>0)),(W//4,H//4),interpolation=cv2.INTER_AREA),(0,0),9),(W,H))
    burst=0
    if b>0: burst=np.exp(-((yy-CY)/(5+26*math.exp(-b*9)))**2-((xx-CX)/(260+620*min(1,b*6)))**2)*.60*math.exp(-b*8)+np.exp(-(np.hypot((xx-CX)/2.3,yy-CY)/150)**2)*.22*math.exp(-b*8)
    A=L[...,3:]; add_=ramp(np.clip(E*1.05,0,1),k)+ramp(fl*.95,k)*1.0+ramp(np.clip(g1*.9,0,1),k)+glow[...,None]*np.array(K['ramp'][2])*(.50-.24*pl[...,None])+(burst if b>0 else 0*yy)[...,None]*np.array(K['ramp'][3])
    add_=add_*(1-.72*np.clip(cv2.warpAffine(ta,cv2.getRotationMatrix2D((CX,CY),0,sc),(W,H))*(b>0),0,1)[...,None]) if b>0 else add_
    # burns away at the end
    if q>HOLD: d=min(1.,(q-HOLD)/OUT); nn=.72*N_big()+.28*(np.abs(xx-CX)/620); e=ss(nn,d*1.25-.14,d*1.25-.02); ed=np.exp(-((nn-(d*1.25-.03))/.035)**2)*np.clip(A[...,0]*1.4,0,1); L=L*e[...,None]; add_=add_*(e[...,None]*(1-d*.6))+ramp(ed*(1-d**3),k); smoke=smoke*(1-d); A=L[...,3:]
    M=np.float32([[1,0,shx],[0,1,shy]]); L=cv2.warpAffine(L,M,(W,H)); add_=cv2.warpAffine(add_.astype(np.float32),M,(W,H))
    o=o*(1-smoke[...,None]*np.array([.80,.84,.86])); o=o*(1-L[...,3:])+L[...,:3]; return 1-(1-np.clip(o,0,1))*(1-np.clip(add_,0,1))
_n=[]
def N_big():
    if not _n: _n.append(noi(N1,xx*.8,yy*.8))
    return _n[0]
def job(a): cv2.setNumThreads(1); k,i=a; return (np.clip(frame(i/60,k),0,1)*255+.5).astype(np.uint8)
if __name__=='__main__':
    import multiprocessing as mp; P=lambda:mp.get_context('fork').Pool(4)
    for k in KIND: base(k)
    if sys.argv[1]=='sheet':
        k=sys.argv[2]; ts=[float(a)+.35 for a in sys.argv[3].split(',')]
        with P() as p: fr=p.map(job,[(k,int(round(t*60))) for t in ts],chunksize=1)
        fr=[cv2.resize(f[:400,140:1140],(860,344),interpolation=cv2.INTER_AREA) for f in fr]; cv2.imwrite(f't/hype_{k}.png',np.vstack([np.hstack(fr[i:i+2]) for i in range(0,len(fr),2)]))
    else:
        k,sec,f=sys.argv[2],float(sys.argv[3]),sys.argv[4]; o=X.Out(f,W,H)
        with P() as p:
            for im in p.imap(job,[(k,i) for i in range(int(sec*60))],chunksize=4): o.p.stdin.write(im.tobytes())
        o.end()
