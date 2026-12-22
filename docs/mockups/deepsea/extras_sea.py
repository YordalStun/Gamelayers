# Deep Sea splash, normal badge and big-kill badges: the approved Forest ones with the sea put in.  (run from the forest folder)  splash|badge|quad|penta|ace  [sheet]
import sys,types,math,glob,numpy as np,cv2,os
SEA=os.path.dirname(os.path.abspath(__file__)); sys.path[:0]=['.']
def rep(s,a,b): assert a in s,a; return s.replace(a,b)
s=open('extras.py').read().split("if __name__=='__main__'")[0]
s=rep(s,"hx(0x5FA83A)*(1-g)+hx(0xFFD27A)*g","hx(0x22B8D8)*(1-g)+hx(0x9BF3E6)*g"); s=rep(s,"(hx(0x6FBF3F)*(1-g)+hx(0xFFC861)*g) if hi else (hx(0x4F9A4A)*(1-g)+hx(0xB9E07A)*g)","(hx(0x1FA8C9)*(1-g)+hx(0xFFB45A)*g) if hi else (hx(0x1C7FA8)*(1-g)+hx(0x7FE3E0)*g)")
s=rep(s,"np.array([.45,.78,1.])","np.array([1.,.85,.45])"); s=rep(s,"np.array([.40,.78,1.])","np.array([.95,.85,.45])"); s=rep(s,"hx(0xC9CDBE)","hx(0xBFD6DC)"); s=rep(s,"hx(0xBFC7B4)","hx(0xB4CBD2)")
a=s.index("    if forest:      # one leaf drifts"); b=s.index("    return np.concatenate([o*R",a)
s=s[:a]+"""    if forest:      # bubbles rise, and a small fish swims at the front of the loading line
        for i,(u,v,r,ph) in enumerate(BB):
            q=(t*(.34+.22*v)+v*1.7)%1.25; bubble(o,(u*W0+5*math.sin(q*9+ph*6))*S,(1.12-q)*H0*S,(1.6+7*r**3)*S,.75*min(1,t/.3))
        x=(120+200*min(1,t/(total-.4)))*S; fish(o,x+13*S,253.5*S+1.6*S*math.sin(t*7),37*S,t,.05*math.sin(t*7+1))
"""+s[b:]
a=s.index("    if forest:      # a leaf lands"); b=s.index("    return o*min(1,a)",a)
s=s[:a]+"""    if forest:      # a little reef fish darts in, hovers by the coral, then shoots off as the badge goes
        q=np.clip((t-.10)/.75,0,1); e=1-(1-q)**2.4; x=ox+(BW-52-(1-e)*105)*S+2.2*S*math.sin(t*2.1); y=oy+(27+3.0*math.sin(t*2.9)-(1-e)*4)*S; fl=False
        if t>hold-.1: d=t-hold+.1; x+=(30*d+520*d*d)*S; y-=26*d*d*S
        if x<ox+(BW+30)*S: fish(o,x,y,33*S,t*(1.6 if q<1 or t>hold-.1 else .8),.06*math.sin(t*2.9+1),min(1,q*3)*(1 if x<ox+(BW-20)*S else max(0,1-(x-ox-(BW-20)*S)/(24*S))))
"""+s[b:]
X=types.ModuleType('extras'); X.__file__='extras.py'; sys.modules['extras']=X; exec(compile(s,'extras.py','exec'),X.__dict__); on4,plant,rim,gr,PER,BW,BH=X.on4,X.plant,X.rim,X.gr,X.PER,X.BW,X.BH
def png(p): a=cv2.imread(p,-1).astype(np.float32)/65535; a[...,:3]*=a[...,3:]; return a
FI=[png(p) for p in sorted(glob.glob(SEA+'/sp2/tang/*.png'))]; BB=np.random.default_rng(5).uniform(size=(26,4)); X.BB=BB
_v=np.linspace(-1,1,96); _x,_y=np.meshgrid(_v,_v); _r=np.hypot(_x,_y); _e=np.clip((1-_r)/.03,0,1); BU=(np.clip(np.clip((_r-.55)/.42,0,1)**2.2*.65+np.exp(-(((_x+.4)/.18)**2+((_y+.45)/.13)**2)),0,1)*_e).astype(np.float32); BU=np.dstack([BU,BU*.97,BU*.86,BU])
def st(o,sp,cx,cy,w,rot=0.,al=1.,flip=False):
    k=w/sp.shape[1]; c,n=math.cos(rot)*k,math.sin(rot)*k; h0,w0=sp.shape[:2]; fl=-1 if flip else 1; M=np.array([[c*fl,-n,cx-(c*fl*w0/2-n*h0/2)],[n*fl,c,cy-(n*fl*w0/2+c*h0/2)]],np.float32); l=cv2.warpAffine(sp,M,(o.shape[1],o.shape[0]),flags=cv2.INTER_AREA)*al
    if o.shape[2]==3: o[:]=o*(1-l[...,3:])+l[...,:3]
    else: o[:]=o*(1-l[...,3:])+l
X.bubble=lambda o,x,y,r,al=1.: st(o,BU,x,y,2*r,0,al); X.fish=lambda o,x,y,w,t,rot=0.,al=1.: st(o,FI[int(t*3.2*8)%8]*np.array([.75,1.0,1.28,1],np.float32),x,y,w,rot,al,True) if al>0 else None
CX,CY,ZM=.50,.60,1.0
def woods(t,w,h):       # the reef, drifting slowly closer
    f=np.clip(t,0,4)*15+20; i=int(f); g=lambda i:cv2.imread(f'{SEA}/fo/game/{2*i:03d}.jpg').astype(np.float32)/255; a=g(i)*(1-f+i)+g(i+1)*(f-i); H,W=a.shape[:2]; z=1.+.05*t/2; vw=W*.98/z; M=np.array([[w/vw,0,w/2-W*.5*w/vw],[0,w/vw,h/2-H*.56*w/vw]],np.float32); return cv2.warpAffine(a,M,(w,h),flags=cv2.INTER_CUBIC,borderMode=cv2.BORDER_REFLECT)
X.woods=woods
CU={k:[png(p) for p in sorted(glob.glob(f'{SEA}/sp2/cut/{k}*.png'))] for k in('stag','fan','tubes','anem','blade','brain','table')}
for k in CU: CU[k]=[a[max(0,np.where(a[...,3].max(1)>.05)[0][0]-2):int(np.where(a[...,3].max(1)>.05)[0][-1])+1] for a in CU[k]]
def rich(a): c=a[...,:3]; g=c.mean(-1,keepdims=True); a[...,:3]=np.clip((g+(c-g)*1.75)*np.array([1.0,1.12,1.30],np.float32)*1.12,0,None).clip(0,a[...,3:]); return a      # brighter, so it still reads at badge size
CU={k:[rich(a) for a in v] for k,v in CU.items()}
# what grows where: distance round the edge, lean, height, kind, which; behind the pill, then in front
BK=[(PER-22,-1.45,30,'fan',0),(PER-10,-1.10,36,'stag',0),(4,-.72,30,'stag',1),(15,-.40,23,'tubes',0),(PER/2+20,1.45,30,'tubes',1),(PER/2+8,1.10,37,'stag',2),(PER/2-6,.74,33,'fan',1),(PER/2-18,.42,22,'stag',3)]
g_=np.random.default_rng(3); FR=[]
for x in np.linspace(12,288,46): e=abs(x-150)/150; k=g_.choice(['blade','anem','stag','brain','tubes','table'],p=[.34,.22,.20,.10,.07,.07]); FR.append((x+g_.uniform(-2,2),g_.uniform(-.25,.25),(dict(blade=12,anem=6,stag=10,brain=5.5,tubes=9,table=5)[k])*g_.uniform(.75,1.15)*(1+.55*e**3),k,int(g_.integers(0,9)),g_.uniform(.8,1.1)))
def garden(w,h,t,ox,oy,front):
    S=X.S; o=np.zeros((h,w,4),np.float32); sw=lambda k:.035*math.sin(t*1.7+k)
    if not front:
        for i,(d,a,L,k,j) in enumerate(BK): x,y,n=rim(d%PER); g=gr(t,.05+.03*i,.5); sp=CU[k][j%len(CU[k])]; o=plant(o,sp,ox+(x-math.sin(n)*7)*S,oy+(y+math.cos(n)*7)*S,a+sw(i)*(2 if k=='fan' else .3),(L+7)*S*g,1.,.92)
        return o
    for i,(d,a,L,k,j,b) in enumerate(FR): ed=max(0,27-min(d,300-d)); yb=BH-1-(27-math.sqrt(max(0,27*27-ed*ed)))+2.0; o=plant(o,CU[k][j%len(CU[k])],ox+d*S,oy+yb*S,a+(sw(i)*4 if k=='blade' else sw(i)*.4)+.6*((d-150)/150)**5,L*S*gr(t,.08+.007*(i*7%40),.4),1.1,b)
    for i in range(9): q=(t*.55+i*.37)%1.3; u=(i*.41)%1; st(o,BU,ox+(16+268*u+3*math.sin(q*9+i))*S,oy+(BH-6-q*46)*S,(1.6+1.8*((i*.7)%1))*2*S,0,.8*min(1,t*3)*max(0,1-q/1.1)) if q<1.1 else 0
    return o
X.garden=garden
h=open('hype.py').read().split("if __name__=='__main__'")[0]
a=h.index("def claw("); b=h.index("CS=[["); h=h[:a]+'''def claw(i,p,grow):   # one shark tooth, bitten in from above; p = how far it is in
    x=1084+i*43; u=np.linspace(0,1,40); top=CY-50; tip=top+94*max(.05,p); y=top+(tip-top)*u; wd=20.5*(.9+.1*grow)*((1-u)**.92*.82+.18*(1-u)**4)*(1-.05*np.sin(u*math.pi*11)*(1-u)); c=x-9*u**1.7+3; return np.r_[np.stack([c-wd,y],1),np.stack([c+wd,y],1)[::-1]]
'''+h[b:]
# sea colours: quadra = shallow turquoise, pentakill = glowing deep-sea blue, ace = lava from the vent
h=rep(h,"tint=(1.15,.95,.70),ramp=[(0,0,0),(.13,.08,.01),(.62,.40,.07),(1.,.84,.38),(1.,1.,.90)],rim=(1.,.80,.35)","tint=(1.1,1.,.6),ramp=[(0,0,0),(.12,.10,.01),(.60,.56,.08),(.92,.95,.42),(1.,1.,.90)],rim=(.95,.90,.35)")
h=rep(h,"tint=(.75,1.15,.85),ramp=[(0,0,0),(.03,.13,.01),(.09,.58,.10),(.30,.97,.55),(.88,1.,1.)],rim=(.30,.95,.55),top=(.94,1.,1.),mid=(.50,.86,1.)","tint=(1.2,.8,.7),ramp=[(0,0,0),(.22,.05,.03),(.95,.30,.10),(1.,.80,.35),(1.,1.,.92)],rim=(1.,.75,.35),top=(1.,1.,.98),mid=(1.,.82,.52)")
Y=types.ModuleType('hype'); exec(compile(h,'hype.py','exec'),Y.__dict__)
def job(a):
    cv2.setNumThreads(1); k,i=a; t=i/60
    if k=='splash': f=X.splash_frame(t-.2,True)
    elif k=='badge': S0=X.S; f=badge_frame(t)
    else: f=Y.frame(t,k)
    return (np.clip(f,0,1)*255+.5).astype(np.uint8)
def badge_frame(t):
    o=X.game(1280,720,t); q=t-.35
    if not 0<q<3.2: return o
    b=X.badge(q,'Triple kill','Saved as a highlight',True,True); b=cv2.resize(b,None,fx=.5*600/600,fy=.5,interpolation=cv2.INTER_AREA) if X.S==4 else b; y0,x0=max(0,56-28*X.S+0),(1280-b.shape[1])//2; cy=56-28*X.S; c=b[-cy if cy<0 else 0:]; p=o[y0:y0+c.shape[0],x0:x0+c.shape[1]]; p[:]=p*(1-c[...,3:])+c[...,:3]; return o
SEC=dict(splash=2.9,badge=4.0,quad=4.4,penta=4.4,ace=4.4)
if __name__=='__main__':
    import multiprocessing as mp; k=sys.argv[1]
    for z in ('quad','penta','ace'): Y.base(z) if k==z else 0
    P=lambda:mp.get_context('fork').Pool(4)
    if len(sys.argv)>2:
        ts=[float(q) for q in sys.argv[2].split(',')]
        with P() as p: f=p.map(job,[(k,int(q*60)) for q in ts],chunksize=1)
        f=[a if k=='splash' else a[:210,290:990] for a in f]; cv2.imwrite(f'{SEA}/t/x_{k}.png',np.vstack([np.hstack(f[i:i+2]) for i in range(0,len(f),2)]))
    else:
        o=X.Out(f'{SEA}/out/{k}.mp4',800*1280//800 if 0 else 1280,800 if k=='splash' else 720)
        with P() as p:
            for im in p.imap(job,[(k,i) for i in range(int(SEC[k]*60))],chunksize=4): o.p.stdin.write(im.tobytes())
        o.end()
