# Big moments (pentakill, ace) inside the normal badge: same small rounded shape, same size, same place.
# Five claw slashes, one per kill, then the word slams in, the bark catches fire and thorns grow round the rim.
import sys,math,cv2,numpy as np
from PIL import Image,ImageDraw,ImageFont
import extras as X
W,H=1520,480; CX,CY=760,224; HW,HH=600,112; RX=260        # drawn at twice the size for a 760 x 240 patch at the top of a 1280 x 720 game
ss=X.ss; TS=[.20,.34,.47,.59,.70]; T5=.92; HOLD=3.95; OUT=.5
KIND={'penta':dict(word='PENTAKILL',px=184,sp=5,cuts=(-.24,.27),ramp=[(0,0,0),(.03,.13,.01),(.09,.58,.10),(.30,.97,.55),(.88,1.,1.)],rim=(.30,.95,.55),top=(.90,.98,1.),mid=(.36,.80,1.),low=(.04,.34,.72),dark=(.05,.10,.05)),
      'ace':dict(word='ACE',px=192,sp=22,cuts=(.20,),ramp=[(0,0,0),(.01,.03,.30),(.03,.30,1.),(.25,.75,1.),(.85,.98,1.)],rim=(.15,.55,1.),top=(.95,1.,1.),mid=(.40,.80,1.),low=(.02,.06,.70),dark=(.03,.05,.14))}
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
    K=KIND[k]; b=cv2.rotate(cv2.imread('assets/tex/jolcham_oak_bark_01_diff.jpg'),cv2.ROTATE_90_CLOCKWISE); d=cv2.rotate(cv2.imread('assets/tex/jolcham_oak_bark_01_disp.jpg',0),cv2.ROTATE_90_CLOCKWISE); f=1240/b.shape[1]; b,d=[cv2.resize(a,(1240,int(a.shape[0]*f)),interpolation=cv2.INTER_AREA)[200:440].astype(np.float32)/255 for a in(b,d)]
    B=np.zeros((H,W,3),np.float32); D=np.ones((H,W),np.float32); B[CY-120:CY+120,CX-620:CX+620]=b; D[CY-120:CY+120,CX-620:CX+620]=d; lum=np.clip((B.mean(-1,keepdims=True)-.12)*1.5,0,1); body=lum*np.array(K['dark'])*2.6+np.array([.032,.032,.036]); body=body*(.60+.40*ss(np.abs(yy-CY),40,112)[...,None])
    crack=np.clip(1-ss(D,np.quantile(d,.03),np.quantile(d,.19)),0,1)*PILL; ring=np.clip(PILL-cv2.erode(PILL,cv2.getStructuringElement(cv2.MORPH_ELLIPSE,(9,9))),0,1)
    F=ImageFont.truetype('assets/font/barlow-condensed-latin-900-italic.woff',K['px']); im=Image.new('L',(W,H),0); dr=ImageDraw.Draw(im); x0=x=388
    for c in K['word']: dr.text((x,CY),c,font=F,fill=255,anchor='lm'); x+=F.getlength(c)+K['sp']
    a=np.asarray(im,np.float32)/255; ys=np.where(a.max(1)>.5)[0]; a=np.roll(a,CY-20-(ys[0]+ys[-1])//2,0); ys=np.where(a.max(1)>.5)[0]; t0,t1=ys[0],ys[-1]; tw=x-x0; tc=(x0+tw/2,(t0+t1)/2); cut=np.zeros((H,W),np.float32)
    for s in K['cuts']: u=np.linspace(0,1,24); c=np.stack([tc[0]+s*tw+50-100*u+10*np.sin(u*3.1),t0-6+(t1-t0+12)*u],1); wv=5.5*np.sin(np.pi*np.clip(u,.02,.98))**.6; poly(np.r_[c+np.c_[wv,wv*0],(c-np.c_[wv,wv*0])[::-1]],cut)
    a=a*(1-cut); gr=noi(N1,xx*.35,yy*5)*.16-.08; v=np.clip((yy-t0)/(t1-t0)+gr*.6,0,1)[...,None]; tp,md,lw=[np.array(K[q]) for q in('top','mid','low')]; c=np.where(v<.5,tp*(1-v*2)+md*v*2,lw*(2-v*2)+md*(v*2-1))*(1+gr[...,None])
    hi=np.clip(a-np.roll(np.roll(a,4,0),2,1),0,1)[...,None]; sh=np.clip(a-np.roll(np.roll(a,-4,0),-2,1),0,1)[...,None]; c=(c+(1-c)*hi*.85)*(1-sh*.6); out=cv2.GaussianBlur(cv2.dilate(a,np.ones((15,15))),(0,0),2); T=add(np.zeros((H,W,4),np.float32),(.01,.015,.01),out); T=X.on4(T,np.concatenate([np.clip(c,0,1)*a[...,None],a[...,None]],-1).astype(np.float32))
    F2=ImageFont.truetype('assets/font/barlow-condensed-latin-800-normal.woff',42); im=Image.new('L',(W,H),0); dr=ImageDraw.Draw(im); x=x0+2
    for q in '5 KILLS  /  HIGHLIGHT SAVED': dr.text((x,CY+76),q,font=F2,fill=255,anchor='lm'); x+=F2.getlength(q)+3
    st=np.asarray(im,np.float32)/255; sub=add(np.zeros((H,W,4),np.float32),(.01,.015,.01),cv2.GaussianBlur(cv2.dilate(st,np.ones((11,11))),(0,0),3)*.9); sub=add(sub,(.93,.97,.96),st); lg=X.mark(W,H,280,CY,160); lo=add(np.zeros((H,W,4),np.float32),(.01,.015,.01),cv2.GaussianBlur(cv2.dilate(lg[...,3],np.ones((13,13))),(0,0),5)*.85); lo=X.on4(lo,lg); _c[k]=(body.astype(np.float32),crack,ring,T,a,cut,sub.astype(np.float32),lo.astype(np.float32),tc); return _c[k]
def claw(i,p,grow):   # one slash: a long tapered tear with ragged edges; p = how far it has been drawn
    x=CX+(i-2)*206; u=np.linspace(0,max(.02,p),40); g=np.random.default_rng(20+i); c=np.stack([x+82-164*u+16*np.sin(u*math.pi),CY-136+272*u],1); wd=(14+2*(i==2))*grow*np.sin(math.pi*np.clip(u/max(p,.02),0,1)**.75)**.7*(1+.35*(g.random(40)-.5)); n=np.array([.85,.53]); return np.r_[c+n*wd[:,None],(c-n*wd[:,None])[::-1]]
def brambles(g):        # thorny vines creep round the rim from both ends and meet in the middle
    P=[]; U=np.random.default_rng(4)
    for d0 in(0.,X.PER/2):
        for s in(-1,1):
            n=90; E=X.PER/4*.99*g; ds=np.linspace(0,E,n); q=np.array([X.rim((d0+s*d)%X.PER) for d in ds]); off=(1.1*np.sin(ds*.33+d0)+.6*np.sin(ds*.71+s))*4; nn=np.stack([np.sin(q[:,2]),-np.cos(q[:,2])],1); c=np.stack([160+q[:,0]*4,112+q[:,1]*4],1)+nn*off[:,None]; wd=8.5*(1-(ds/max(E,1e-3))**3*.8)*min(1,.4+g)
            P.append(np.r_[c+nn*wd[:,None],(c-nn*wd[:,None])[::-1]]); t=np.gradient(c,axis=0); t/=np.linalg.norm(t,axis=1)[:,None]+1e-6
            for j,d in enumerate(np.arange(5,X.PER/4*.99,10.6)):
                L=U.uniform(24,36)*(1.18 if j%3==0 else .82); z=min(1,(E-d)/9)
                if z<=0: continue
                m=min(n-1,int(d/max(E,1e-3)*(n-1))); w=wd[m]; P.append(np.array([c[m]-t[m]*w*1.4+nn[m]*w*.5,c[m]+nn[m]*(w+L*z)+t[m]*L*.55*z,c[m]+t[m]*w*1.4+nn[m]*w*.5]))
    return P
SP=[(R.uniform(0,6.283),R.uniform(.35,1.),R.uniform(.5,1.1),R.uniform(1.,2.6)) for _ in range(110)]; EM=[(R.uniform(-1,1),R.uniform(0,1.6),R.uniform(60,120),R.uniform(0,6.28),R.uniform(2.,4.2)) for _ in range(60)]
CS=[[(R.uniform(0,1),R.uniform(-.9,.9),R.uniform(250,700),R.uniform(.16,.34)) for _ in range(18)] for _ in range(5)]
def patch(q,k):     # returns (solid layer, light to add), premultiplied, twice the size
    K=KIND[k]; body,crack,ring,T,ta,cut,sub,lo,tc=base(k); b=q-T5; L=np.zeros((H,W,4),np.float32); G=np.zeros((H,W),np.float32); en=min(1,q/.15); drop=-(1-en)**2*240
    amp=sum(5*math.exp(-(q-z)*17) for z in TS if q>z)+(12*math.exp(-b*9) if b>0 else 0); shx,shy=amp*math.sin(q*71),amp*.8*math.cos(q*57+1)
    L=add(L,(0,0,0),cv2.GaussianBlur(np.roll(PILL,10,0),(0,0),14)*.45); L=X.on4(L,np.concatenate([body*PILL[...,None],PILL[...,None]],-1)*.97)
    heat=.25+.25*sum(q>z for z in TS)/5+(.45*math.exp(-b*1.8)+.14 if b>0 else 0); E=crack*heat*(.45+.75*noi(N2,xx*.7+q*22,yy*.7-q*30))*.8; tear=np.zeros((H,W),np.float32); core=np.zeros((H,W),np.float32)
    for i,z in enumerate(TS):
        if q<=z: continue
        a=q-z; P=claw(i,min(1,a/.055),1+.35*math.exp(-a*14)-.12*min(1,a*3)); poly(P,tear); m=(P[:40]+P[40:][::-1])/2; m=np.r_[m,m[::-1]]; hot=poly((P-m)*.62+m); core=np.maximum(core,hot*(.62+.75*math.exp(-a*6)))
        for u,vx,vv,lf in CS[i]:
            f=max(0,a-u*.05)/lf
            if 0<f<1: dx,dy=-.45+vx*.9,.75+.5*vx; d=vv*lf*(1-(1-f)**2)*.5; x=CX+(i-2)*206+82-164*u+dx*d; y=CY-136+272*u+dy*d*.5; ln=.06*vv*(1-f)+3; line(G,x,y,x-dx*ln,y-dy*ln*.5,1.1*(1-f),2)
    tear*=SPILL; core*=SPILL; L=add(L,(0,0,0),np.clip(cv2.GaussianBlur(cv2.dilate(tear,np.ones((7,7))),(0,0),1.6),0,1)*.92*SPILL); E=np.maximum(E*(1-tear),core*(1. if b<0 else .74)*(.72+.4*noi(N1,xx*.9,yy*.9-q*160)))
    # the word slams down, always inside the badge
    s=q-(T5-.10); tl=np.zeros((H,W),np.float32); keepT=0
    if s>0:
        sc=1+1.1*(1-s/.10) if s<.10 else 1-.05*math.exp(-b*11)*math.cos(b*32); al=min(1,s/.06); rot=lambda e:cv2.getRotationMatrix2D(tc,0,sc+e); w=cv2.warpAffine(T,rot(0),(W,H))*al
        if s<.10: w=(w+sum(cv2.warpAffine(T,rot(e*.018),(W,H))*al for e in range(1,14)))/14
        w*=PILL[...,None]; tl=w[...,3]; E=E*(1-.94*tl); 
    # fire: rises inside the badge and licks out over the top edge
    lev=(.34+.10*sum(q>z for z in TS)/5) if b<0 else .60+.60*math.exp(-b*1.5); src=cv2.GaussianBlur(cv2.resize(PILL*.62*en,(W//2,H//2),interpolation=cv2.INTER_AREA),(0,0),1.6); wob=(noi(N2,hx*1.5,hy*1.2+q*170)-.5)*26; ht=np.zeros_like(src)
    for j in range(16): ht=np.maximum(ht,cv2.remap(src,(hx+wob*(j/15)**.8).astype(np.float32),(hy+j*3.0).astype(np.float32),cv2.INTER_LINEAR)*(1-j/16))
    ht=cv2.resize(ht,(W,H),interpolation=cv2.INTER_CUBIC); wx=xx+(noi(N2,xx*.9,yy*.8+q*260)-.5)*46; fn=.50*noi(N1,wx*2.0,yy*.95+q*430)+.32*noi(N2,wx*3.8,yy*1.8+q*620)+.18*noi(N1,wx*7.5,yy*3.6+q*820)
    fo=ss(ht*lev*1.5-fn*.95,.0,.30)*np.clip(ht*1.9,0,1); fo=fo**1.15*(.46+.62*np.clip(ht,0,1)**1.2)*(1-PILL)*(yy<CY); up=np.clip((yy-(CY-150))/270,0,1)**1.3; fi=ss(up*min(lev,.80)*1.35-fn*.86,.0,.42)*PILL*(.30+.45*up)*(1 if b>0 else .55); fl=np.maximum(fo,fi*(1-.96*np.clip(tl*1.2,0,1))); L=add(L,(0,0,0),np.clip(fo*1.9,0,.88)); E=np.maximum(E,fi*(1-tear)*(1-.96*np.clip(tl*1.2,0,1)))
    L=X.on4(L,lo); E*=1-lo[...,3]; E=np.maximum(E,ring*(.35+.35*heat+(.5*math.exp(-b*5) if b>0 else 0)))
    if s>0:
        L=X.on4(L,w)
        if b>0:
            E=np.maximum(E,cut*PILL*(.82+.16*math.sin(q*9))); sw=np.exp(-((xx-.24*(CY-yy)-(200+1500*(b-.35)))/34)**2)+.6*np.exp(-((xx-.24*(CY-yy)-(200+1500*(b-1.9)))/26)**2); L[...,:3]+=(sw*ta*.55+ta*.7*math.exp(-b*9))[...,None]*(1-L[...,:3]); s2=min(1,max(0,b-.12)/.12); sl=cv2.warpAffine(sub,np.float32([[1,0,-40*(1-s2)**2],[0,1,0]]),(W,H))*s2; E*=1-sl[...,3]; L=X.on4(L,sl)
    # thorns round the rim
    if b>-.02:
        m=np.zeros((H,W),np.float32); [poly(p,m) for p in brambles(1-(1-min(1,(b+.02)/.42))**3)]; lit=np.clip(m-np.roll(np.roll(m,4,0),1,1),0,1); L=add(L,(.030,.042,.040),m); L[...,:3]+=(lit*(.50+.5*math.exp(-b*3)))[...,None]*np.array(K['rim'])*.75; E*=1-m*.9; fl*=1-m*.55
    if b>0:
        for a,v,sq,sz in SP:
            lf=.30+.55*sq
            if b<lf: d=620*v*(1-math.exp(-b*4.2))/4.2; f=b/lf; x=CX+math.cos(a)*(HW*.86+d); y=CY+math.sin(a)*(HH*.8+d*.55)+90*b*b; ln=60*v*math.exp(-b*3.4)+3; line(G,x,y,x-math.cos(a)*ln,y-math.sin(a)*ln*.5,(1-f)*1.1,2+(sz>2.25))
    for x0,d,v,ph,sz in EM:
        z=(q-.5-d)%1.6 if q>.5+d else -1
        if 0<z<.85: f=1-z/.85; cv2.circle(G,(int((CX+x0*(HW-40)+14*math.sin(z*5+ph))*16),int((CY-HH-v*z)*16)),int(16*sz*.6*f+8),float(.95*f),-1,cv2.LINE_AA,4)
    G*=1-.95*np.clip(tl+lo[...,3]*.8,0,1); g1=np.clip(G+1.1*cv2.GaussianBlur(G,(0,0),4),0,1.2); glow=cv2.resize(cv2.GaussianBlur(cv2.resize(np.maximum(E,fl*.8),(W//4,H//4),interpolation=cv2.INTER_AREA),(0,0),8),(W,H)); A=ramp(E*1.05,k)+ramp(fo*(fl/np.maximum(fo,1e-6)).clip(0,1)*.98,k)+ramp(g1*.9,k)+(glow*(.62-.36*PILL))[...,None]*np.array(K['ramp'][2])
    if b>0: A=A+((np.exp(-((yy-CY)/(8+40*math.exp(-b*9)))**2-((xx-CX)/520)**2)*.55*math.exp(-b*8)+PILL*.22*math.exp(-b*9)))[...,None]*np.array(K['ramp'][3]); A=A*(1-.72*np.clip(tl,0,1)*(1-cut))[...,None]*(1-.85*lo[...,3:])
    if q>HOLD: d=min(1.,(q-HOLD)/OUT); nn=.75*noi(N1,xx*.75,yy*.75)+.25*(np.abs(xx-CX)/660); e=ss(nn,d*1.25-.14,d*1.25-.02); ed=np.exp(-((nn-(d*1.25-.03))/.035)**2)*np.clip(L[...,3]*1.4,0,1); L=L*e[...,None]; A=A*(e[...,None]*(1-d))+ramp(ed*(1-d**3),k)
    M=np.float32([[1,0,shx],[0,1,shy+drop]]); return cv2.warpAffine(L*EDGE[...,None],M,(W,H))*en,cv2.warpAffine((A*EDGE[...,None]).astype(np.float32),M,(W,H))*en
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
