# Big moments (quadra kill, pentakill, ace) inside the normal badge: same small rounded shape, same size, same place.
# Kept simple: small claw marks count the kills (four for a quadra), the word lands on the last one, embers glow along the bottom.
import sys,math,cv2,numpy as np
from PIL import Image,ImageDraw,ImageFont
import extras as X
W,H=1520,480; CX,CY=760,224; HW,HH=600,112; RX=260        # drawn at twice the size for a 760 x 240 patch at the top of a 1280 x 720 game
ss=X.ss; TSA=[.20,.30,.40,.50,.60]; HOLD=3.2; OUT=.45
KIND={'quad':dict(word='QUADRA KILL',px=138,sp=3,n=4,pow=.72,tint=(1.15,.95,.70),ramp=[(0,0,0),(.13,.08,.01),(.62,.40,.07),(1.,.84,.38),(1.,1.,.90)],rim=(1.,.80,.35),top=(1.,1.,.98),mid=(1.,.90,.70),low=(0,0,0),dark=(0,0,0)),
      'penta':dict(word='PENTAKILL',px=146,sp=4,tint=(.75,1.15,.85),ramp=[(0,0,0),(.03,.13,.01),(.09,.58,.10),(.30,.97,.55),(.88,1.,1.)],rim=(.30,.95,.55),top=(.94,1.,1.),mid=(.50,.86,1.),low=(.04,.34,.72),dark=(.05,.10,.05)),
      'ace':dict(word='ACE',px=146,sp=14,tint=(.62,.80,1.35),ramp=[(0,0,0),(.01,.03,.30),(.03,.30,1.),(.25,.75,1.),(.85,.98,1.)],rim=(.15,.55,1.),top=(.94,.98,1.),mid=(.46,.79,1.),low=(.02,.06,.70),dark=(.03,.05,.14))}
R=np.random.default_rng(7)
def tile(n=512,octs=((8,1.),(16,.55),(32,.32),(64,.18),(128,.09)),seed=1):
    g=np.random.default_rng(seed); o=np.zeros((n,n),np.float32)
    for k,a in octs: q=np.pad(g.random((k,k)).astype(np.float32),2,mode='wrap'); m=n//k; o+=a*cv2.resize(q,None,fx=m,fy=m,interpolation=cv2.INTER_CUBIC)[2*m:2*m+n,2*m:2*m+n]
    o-=o.min(); o/=o.max(); r=np.argsort(np.argsort(o.ravel())).reshape(n,n)/(n*n); return (.5*o+.5*r).astype(np.float32)
N1,N2=tile(seed=1),tile(seed=2); yy,xx=np.mgrid[0:H,0:W].astype(np.float32); hy,hx=np.mgrid[0:H//2,0:W//2].astype(np.float32)
EDGE=(ss(xx,0,60)*ss(-xx,-W,60-W)*ss(-yy,-H,70-H))        # everything fades out before the patch ends
PILL=np.clip(HH-np.hypot(np.maximum(np.abs(xx-CX)-(HW-HH),0),yy-CY)+.5,0,1); SPILL=cv2.GaussianBlur(cv2.dilate(PILL,cv2.getStructuringElement(cv2.MORPH_ELLIPSE,(23,23))),(0,0),4)
def noi(n,x,y): return cv2.remap(n,np.mod(x,512).astype(np.float32),np.mod(y,512).astype(np.float32),cv2.INTER_LINEAR,borderMode=cv2.BORDER_WRAP)
def ramp(v,k): v=np.clip(v,0,1)*4; r=np.array(KIND[k]['ramp'],np.float32); i=np.minimum(v.astype(int),3); f=(v-i)[...,None]; return r[i]*(1-f)+r[i+1]*f
def poly(p,m=None,v=1.): m=np.zeros((H,W),np.float32) if m is None else m; cv2.fillPoly(m,[np.round(np.asarray(p)*16).astype(np.int32)],v,cv2.LINE_AA,4); return m
def add(o,c,m): m=m[...,None]; return o*(1-m)+np.concatenate([np.broadcast_to(np.asarray(c,np.float32),m.shape[:2]+(3,))*m,m],-1)
def line(G,x,y,a,b,v,w): cv2.line(G,(int(x*16),int(y*16)),(int(a*16),int(b*16)),float(v),w,cv2.LINE_AA,4)
_c={}
def base(k):        # everything that does not change from frame to frame
    if k in _c: return _c[k]
    K=KIND[k]; S0,X.S=X.S,4; wo=X.pillwoods(); X.S=S0; y0=int(60*4); fo=np.zeros((H,W,3),np.float32); fo[112:336,160:1360]=wo[y0:y0+224]; g=ss(xx,CX-60,CX+HW)[...,None]; body=np.array([.112,.066,.066])*(1-g*.55)+fo*g*.42*np.array(K['tint']); ring=np.clip(PILL-cv2.erode(PILL,cv2.getStructuringElement(cv2.MORPH_ELLIPSE,(5,5))),0,1)
    F=ImageFont.truetype('assets/font/barlow-condensed-latin-900-italic.woff',K['px']); im=Image.new('L',(W,H),0); dr=ImageDraw.Draw(im); x0=x=388
    for c in K['word']: dr.text((x,CY),c,font=F,fill=255,anchor='lm'); x+=F.getlength(c)+K['sp']
    a=np.asarray(im,np.float32)/255; ys=np.where(a.max(1)>.5)[0]; a=np.roll(a,CY-22-(ys[0]+ys[-1])//2,0); ys=np.where(a.max(1)>.5)[0]; t0,t1=ys[0],ys[-1]; tw=x-x0; tc=(x0+tw/2,(t0+t1)/2)
    v=np.clip((yy-t0)/(t1-t0),0,1)[...,None]; c=np.array(K['top'])*(1-v)+np.array(K['mid'])*v; sh=cv2.GaussianBlur(np.roll(a,5,0),(0,0),5)*.7; T=add(np.zeros((H,W,4),np.float32),(0,0,0),sh); T=X.on4(T,np.concatenate([c*a[...,None],a[...,None]],-1).astype(np.float32))
    F2=ImageFont.truetype('assets/font/barlow-condensed-latin-800-normal.woff',38); im=Image.new('L',(W,H),0); dr=ImageDraw.Draw(im); x=x0+2
    for q in f"{K.get('n',5)} KILLS  /  HIGHLIGHT SAVED": dr.text((x,CY+58),q,font=F2,fill=255,anchor='lm'); x+=F2.getlength(q)+3
    st=np.asarray(im,np.float32)/255; sub=add(np.zeros((H,W,4),np.float32),(.74,.80,.78),st); lo=X.mark(W,H,280,CY,160); _c[k]=(body.astype(np.float32),ring,T,a,sub.astype(np.float32),lo.astype(np.float32),tc); return _c[k]
def claw(i,p,grow):   # one small claw mark; p = how far it has been drawn
    x=1082+i*43; u=np.linspace(0,max(.02,p),40); g=np.random.default_rng(20+i); c=np.stack([x+30-60*u+6*np.sin(u*math.pi),CY-66+132*u],1); wd=7.2*grow*np.sin(math.pi*np.clip(u/max(p,.02),0,1)**.8)**.7*(1+.22*(g.random(40)-.5)); n=np.array([.91,.41]); return np.r_[c+n*wd[:,None],(c-n*wd[:,None])[::-1]]
CS=[[(R.uniform(.1,1),R.uniform(-.8,.8),R.uniform(160,420),R.uniform(.14,.28)) for _ in range(6)] for _ in range(5)]; EM=[(R.uniform(-1,1),R.uniform(0,1.8),R.uniform(28,55),R.uniform(0,6.28),R.uniform(1.6,2.8)) for _ in range(16)]
def patch(q,k):     # returns (solid layer, light to add), premultiplied, twice the size
    K=KIND[k]; body,ring,T,ta,sub,lo,tc=base(k); N=K.get('n',5); O=5-N; pw=K.get('pow',1.); TS=TSA[:N]; T5=TS[-1]+.06; b=q-T5; L=np.zeros((H,W,4),np.float32); G=np.zeros((H,W),np.float32); en=min(1,q/.16)*(1 if q<HOLD else max(0,1-(q-HOLD)/OUT))
    L=add(L,(0,0,0),cv2.GaussianBlur(np.roll(PILL,8,0),(0,0),12)*.38); L=X.on4(L,np.concatenate([body*PILL[...,None],PILL[...,None]],-1)*.94); n=sum(q>z for z in TS)/N*pw; E=ring*(.22+.20*n+(.40*pw*math.exp(-b*5) if b>0 else 0))
    # five small claw marks on the right: the kill count
    tear=np.zeros((H,W),np.float32)
    for i,z in enumerate(TS):
        if q<=z: continue
        a=q-z; P=claw(i+O,min(1,a/.06),1+.30*math.exp(-a*14)); poly(P,tear); m=(P[:40]+P[40:][::-1])/2; m=np.r_[m,m[::-1]]; hot=poly((P-m)*.66+m); E=np.maximum(E,hot*(.56+.55*math.exp(-a*6)+(.22*math.exp(-b*5) if b>0 else 0)))
        for u,vx,vv,lf in CS[i]:
            f=max(0,a-u*.05)/lf
            if 0<f<1: dx,dy=-.45+vx*.9,.75+.5*vx; d=vv*lf*(1-(1-f)**2)*.5; x=1082+(i+O)*43+30-60*u+dx*d; y=CY-66+132*u+dy*d*.5; ln=.05*vv*(1-f)+3; line(G,x,y,x-dx*ln,y-dy*ln*.5,.9*(1-f),2)
    L=add(L,(0,0,0),np.clip(cv2.GaussianBlur(cv2.dilate(tear,np.ones((5,5))),(0,0),1.4),0,1)*.75)
    # embers glowing low along the bottom edge
    lev=.45*n if b<0 else (.62+.38*math.exp(-b*2.2))*pw; up=np.clip((yy-(CY+34))/80,0,1); wx=xx+(noi(N2,xx*.9,yy*.8+q*130)-.5)*40; fn=.60*noi(N1,wx*1.5,yy*.9+q*210)+.40*noi(N2,wx*3.2,yy*1.8+q*320); fi=ss(up*lev*1.15-fn*.62,.0,.55)*PILL*up*.46
    L=X.on4(L,lo); E=np.maximum(E*(1-lo[...,3]),fi*(1-.95*sub[...,3]*(b>0)))
    # the word lands on the fifth kill: one short, solid hit
    s=q-(T5-.07); tl=np.zeros((H,W),np.float32)
    if s>0:
        sc=1+.26*(1-s/.07)**1.2 if s<.07 else 1-.022*math.exp(-b*13)*math.cos(b*30); w=cv2.warpAffine(T,cv2.getRotationMatrix2D(tc,0,sc),(W,H))*min(1,s/.06)*PILL[...,None]; tl=w[...,3]; E*=1-.95*tl; L=X.on4(L,w)
        if b>0: L[...,:3]+=(ta*.45*math.exp(-b*8)+ta*.38*np.exp(-((xx-.24*(CY-yy)-(250+1300*(b-.45)))/40)**2))[...,None]*(1-L[...,:3]); s2=min(1,max(0,b-.10)/.16); L=X.on4(L,sub*s2)
    for x0,d,v,ph,sz in EM:
        z=(q-.6-d)%1.8 if q>.6+d else -1
        if 0<z<1.2: f=1-z/1.2; cv2.circle(G,(int((CX+x0*(HW-90)+10*math.sin(z*4+ph))*16),int((CY+HH-14-v*z*1.6)*16)),int(16*sz*.6*f+8),float(.7*f),-1,cv2.LINE_AA,4)
    G*=1-.95*np.clip(tl+lo[...,3]+sub[...,3]*(b>0),0,1); g1=np.clip(G+.8*cv2.GaussianBlur(G,(0,0),4),0,1.2); glow=cv2.resize(cv2.GaussianBlur(cv2.resize(E,(W//4,H//4),interpolation=cv2.INTER_AREA),(0,0),6),(W,H)); A=ramp(E,k)+ramp(g1*.85,k)+(glow*(.42-.20*PILL))[...,None]*np.array(K['ramp'][2])
    if b>0: A=A+(PILL*.12*math.exp(-b*8))[...,None]*np.array(K['ramp'][3])
    A=A*(1-.8*np.clip(tl,0,1))[...,None]*(1-.85*lo[...,3:]); shx=2.4*math.exp(-b*12)*math.sin(q*70) if b>0 else 0; M=np.float32([[1,0,shx],[0,1,-6*(1-min(1,q/.16))**2]]); return cv2.warpAffine((L*EDGE[...,None]).astype(np.float32),M,(W,H))*en,cv2.warpAffine((A*EDGE[...,None]).astype(np.float32),M,(W,H))*en
def frame(t,k='penta'):
    o=X.game(1280,720,t); q=t-.35
    if not 0<q<HOLD+OUT: return o
    L,A=[cv2.resize(a.astype(np.float32),(W//2,H//2),interpolation=cv2.INTER_AREA) for a in patch(q,k)]; p=o[:H//2,RX:RX+W//2]; p=p*(1-L[...,3:])+L[...,:3]; o[:H//2,RX:RX+W//2]=1-(1-np.clip(p,0,1))*(1-np.clip(A,0,1)); return o
def job(a): cv2.setNumThreads(1); k,i=a; return (np.clip(frame(i/60,k),0,1)*255+.5).astype(np.uint8)
if __name__=='__main__':
    import multiprocessing as mp; P=lambda:mp.get_context('fork').Pool(4)
    for k in KIND: base(k)
    if sys.argv[1]=='sheet':
        k=sys.argv[2]; ts=[float(a)+.35 for a in sys.argv[3].split(',')]
        with P() as p: fr=p.map(job,[(k,int(round(t*60))) for t in ts],chunksize=1)
        fr=[f[:240,250:1030] for f in fr]; cv2.imwrite(f't/hype_{k}.png',np.vstack([np.hstack(fr[i:i+2]) for i in range(0,len(fr),2)]))
    else:
        k,sec,f=sys.argv[2],float(sys.argv[3]),sys.argv[4]; o=X.Out(f,1280,720)
        with P() as p:
            for im in p.imap(job,[(k,i) for i in range(int(sec*60))],chunksize=4): o.p.stdin.write(im.tobytes())
        o.end()
