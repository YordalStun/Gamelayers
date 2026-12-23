# Forest splash, badge and big-moment badge (pentakill, ace).  forest in-game badge. Same size, text and timing as client/src/ui/overlay.cpp.   extras.py splash|badge|sheet
import sys,os,math,subprocess,numpy as np,cv2
from PIL import Image,ImageDraw,ImageFont
import pages as Q
from pages import C,ss
S=2; W0,H0=440,280; FT='/usr/share/fonts/opentype/inter/Inter-'
eo=lambda t:1-(1-min(1,max(0,t)))**3; hx=lambda c:np.array([c&255,c>>8&255,c>>16],np.float32)/255
CY,VI,PK,GO,NI,TX,MU=map(hx,(0x22D3EE,0x8B5CF6,0xEC4899,0xF5A524,0x0D0B1C,0xF1EFFA,0x9A96B8))
def poly(w,h,s,ox,oy,pts,rad,K=4):
    m=np.zeros((h*K,w*K),np.uint8); p=(np.array([[(ox+x*s)*K,(oy+y*s)*K] for x,y in pts])*16).astype(np.int32); cv2.fillPoly(m,[p],255,cv2.LINE_AA,4)
    if rad: cv2.polylines(m,[p],True,255,max(1,int(rad*s*K)),cv2.LINE_AA,4)
    return cv2.resize(m,(w,h),interpolation=cv2.INTER_AREA).astype(np.float32)/255
def mark(w,h,cx,cy,size,rot=0,op=1.):      # draw_mark(): the logo, from its real coordinates
    s=size/96; ox,oy=cx-size/2,cy-size/2; g=lambda a,b,p,q:(lambda t:a*(1-t)+b*t)(np.clip((((np.mgrid[0:h,0:w][1]-ox)/s-p[0])*(q[0]-p[0])+((np.mgrid[0:h,0:w][0]-oy)/s-p[1])*(q[1]-p[1]))/((q[0]-p[0])**2+(q[1]-p[1])**2),0,1)[...,None])
    o=np.zeros((h,w,4),np.float32)
    def put(m,c): 
        m=m[...,None]; o[...,:3]=o[...,:3]*(1-m)+c*m; o[...,3:]=o[...,3:]*(1-m)+m
    put(poly(w,h,s,ox,oy,[(24,18),(76,48),(24,78)],6),g(CY,VI,(0,0),(96,96))); put(poly(w,h,s,ox,oy,[(30.2,28.8),(63.5,48),(30.2,67.2)],4)*.45,hx(0x0B0A1A)); put(poly(w,h,s,ox,oy,[(35.4,37.8),(53.1,48),(35.4,58.2)],3),g(PK,GO,(30,30),(60,66)))
    if rot: o=cv2.warpAffine(o,cv2.getRotationMatrix2D((cx,cy),-rot,1),(w,h),flags=cv2.INTER_LINEAR)
    return o*op
def text(w,h,s,x,cy,px,wt,col,al=1.,center=False):
    im=Image.new('L',(w,h),0); d=ImageDraw.Draw(im); f=ImageFont.truetype(FT+wt+'.otf',int(px*S)); d.text((x,cy),s,font=f,fill=255,anchor='mm' if center else 'lm'); m=np.asarray(im,np.float32)[...,None]/255*al; return np.concatenate([col*m,m],-1)
def on(o,l): return o*(1-l[...,3:])+l[...,:3]
def rrect(w,h,x0,y0,x1,y1,r): yy,xx=np.mgrid[0:h,0:w].astype(np.float32)+.5; dx=np.maximum(np.maximum(x0+r-xx,xx-(x1-r)),0); dy=np.maximum(np.maximum(y0+r-yy,yy-(y1-r)),0); return np.clip(r-np.sqrt(dx*dx+dy*dy)+.5,0,1)
def leaf(w,h,f,cx,cy,size,rot=0,flip=False):
    sp=C.sprite(f); n=sp.shape[0]; k=size/n; c,s=math.cos(rot)*k,math.sin(rot)*k; fl=-1 if flip else 1; return cv2.warpAffine(sp,np.array([[c*fl,-s,cx-(c*fl-s)*n/2],[s*fl,c,cy-(s*fl+c)*n/2]],np.float32),(w,h),flags=cv2.INTER_AREA)
class Out:
    def __init__(s,f,w,h): s.p=subprocess.Popen(['ffmpeg','-y','-v','error','-f','rawvideo','-pix_fmt','bgr24','-s',f'{w}x{h}','-r','60','-i','-','-c:v','libx264','-crf','18','-preset','slow','-pix_fmt','yuv420p','-movflags','+faststart',f],stdin=subprocess.PIPE)
    def __call__(s,o): s.p.stdin.write((np.clip(o,0,1)*255+.5).astype(np.uint8).tobytes())
    def end(s): s.p.stdin.close(); s.p.wait()
# ---------- splash ----------
_fo=None
def woods(t,w,h):       # the Library's own view, drifting slowly closer
    global _fo
    if _fo is None: _fo=[Q.lit(C.exr('plate0.exr'),0.,T) for T in np.linspace(0,2.4,13)]
    f=np.clip(t/2.4*12,0,11.999); i=int(f); a=_fo[i]*(1-f+i)+_fo[i+1]*(f-i); z=1.0+.055*t/2.; W,H=C.W,C.H; vw=W*.92/z; vh=vw*h/w; cx,cy=W*.53,H*.40; M=np.array([[w/vw,0,w/2-cx*w/vw],[0,w/vw,h/2-cy*w/vw]],np.float32); return cv2.warpAffine(a,M,(w,h),flags=cv2.INTER_CUBIC,borderMode=cv2.BORDER_REFLECT)
def splash(t,total=1.8,forest=True):    # -> premultiplied RGBA card
    w,h=W0*S,H0*S; yy,xx=np.mgrid[0:h,0:w].astype(np.float32); R=rrect(w,h,1,1,w-1,h-1,18*S); al=min(1,t/.25)
    if t>total-.35: al=max(0,(total-t)/.35)
    if forest:
        fo=woods(t,w,h); lum=eo(t/.9); d=np.exp(-(((xx-w/2)/(w*.40))**2+((yy-h*.60)/(h*.46))**2)); o=fo*(.16+.62*lum)*(1-.66*d[...,None]); o=o*(1-.55*ss(yy,h*.52,h)[...,None])+NI*(.55*ss(yy,h*.52,h)[...,None])*.8
    else: o=np.ones((h,w,3),np.float32)*NI
    e=(rrect(w,h,1,1,w-1,h-1,18*S)-rrect(w,h,1+S,1+S,w-1-S,h-1-S,17*S))[...,None]; o=o*(1-.10*e)+e*(.16 if forest else .08)
    k=eo(t/.6); sz=(96+16*k)*S; m=mark(w,h,w/2,104*S,sz,-8*(1-k),k)
    if forest: sh=cv2.GaussianBlur(m[...,3],(0,0),9*S)[...,None]; o=o*(1-.55*sh); gl=np.exp(-(((xx-w/2)**2+(yy-104*S)**2)/(2*(70*S)**2)))[...,None]*eo((t-.45)/.5)*.20; o=1-(1-o)*(1-gl*np.array([.45,.78,1.]))
    o=on(o,m); ta=eo((t-.35)/.4); o=on(o,text(w,h,'Lobby Tapes',w/2,191*S,28*.96,'SemiBold',TX,ta,True)); o=on(o,text(w,h,'Version 0.1.0 build 71',w/2,224*S,13*.96,'Regular',MU if not forest else hx(0xC9CDBE),ta,True))
    p=np.clip(t/max(.1,total-.4),0,1); L=rrect(w,h,120*S,252*S,(120+200*p)*S+1,255*S,1.5*S)[...,None]; g=np.clip((xx-120*S)/(200*S),0,1)[...,None]
    c=(np.where(g<.5,CY+(VI-CY)*g*2,VI+(PK-VI)*(g*2-1)) if not forest else hx(0x5FA83A)*(1-g)+hx(0xFFD27A)*g); o=o*(1-L)+c*L
    if forest:      # one leaf drifts down, brushes the logo and settles on the loading line
        q=np.clip((t-.12)/1.12,0,1); s=q*q*(3-2*q)*.55+q*.45; x=(120+200*min(1,(t/(total-.4))))*S-4*S; lx=(300*(1-s)+0*s)*S*0+((W0*.80)*(1-s)+(300)*s)*S+math.sin(s*7.2)*(1-s)*92*S; ly=(-24+(250-9+24)*s)*S; f=int(np.clip(q*88,0,88)); rot=.45*math.sin(s*7.2+.6)*(1-s)+(1-s)*.3
        l=leaf(w,h,f,lx,ly,54*S,rot); sh=cv2.GaussianBlur(leaf(w,h,f,lx+5*S,ly+9*S,54*S,rot)[...,3],(0,0),4*S)[...,None]; o=o*(1-.40*sh); o=on(o,l)
    return np.concatenate([o*R[...,None],R[...,None]],-1).astype(np.float32)*al
def desk(w,h): yy,xx=np.mgrid[0:h,0:w].astype(np.float32); g=np.exp(-(((xx-w*.7)/(w*.6))**2+((yy-h*.1)/(h*.8))**2))[...,None]; return (np.array([.20,.155,.13])*(1-g)+np.array([.40,.31,.25])*g).astype(np.float32)
def splash_frame(t,forest,w=1280,h=800):
    b=desk(w,h); c=splash(t,2.2 if forest else 1.8,forest) if 0<=t<(2.2 if forest else 1.8) else None
    if c is None: return b
    x,y=(w-c.shape[1])//2,(h-c.shape[0])//2; sh=np.zeros((h,w),np.float32); sh[y+14:y+14+c.shape[0],x:x+c.shape[1]]=c[...,3]; b=b*(1-.45*cv2.GaussianBlur(sh,(0,0),26)[...,None]); b[y:y+c.shape[0],x:x+c.shape[1]]=on(b[y:y+c.shape[0],x:x+c.shape[1]],c); return b
# ---------- in-game badge ----------
BW,BH=300,56
_FW={}
def pillwoods():
    if S not in _FW: _FW[S]=cv2.resize(cv2.GaussianBlur(woods(0,int(BW*S),int(int(BW*.62)*S)),(0,0),1.2),(int(BW*S),int(int(BW*.62)*S)))
    return _FW[S]
def badge(t,title,det,hi,forest,hold=2.6,big=None):       # premultiplied RGBA; forest art stays inside a slightly taller window
    PT,PB,PL=28,40,46; w,h=int((BW+2*PL)*S),int((BH+PT+PB)*S); a=t/.16 if t<.16 else 1 if t<hold+.16 else max(0,1-(t-hold-.16)/.45); sl=(1-eo(t/.16))*-8*S; oy,ox=PT*S+sl,PL*S; o=np.zeros((h,w,4),np.float32)
    R=rrect(w,h,ox+S,oy+S,ox+(BW-1)*S,oy+(BH-1)*S,(BH-2)/2*S); Ri=rrect(w,h,ox+S*2.4,oy+S*2.4,ox+(BW-2.4)*S,oy+(BH-2.4)*S,(BH-4.8)/2*S); yy,xx=np.mgrid[0:h,0:w].astype(np.float32); X=(xx-ox)/(BW*S); Y=(yy-oy)/(BH*S)
    bg=np.ones((h,w,3),np.float32)*NI; e=hx(0xF5A524) if hi else VI; edge=np.ones((h,w,3),np.float32)*e
    if forest:
        fo=pillwoods(); f=np.zeros((h,w,3),np.float32); y0,x0=int(oy),int(ox); c=fo[int(60*S):int(60*S)+int(BH*S)][:h-y0]; f[y0:y0+c.shape[0],x0:x0+c.shape[1]]=c; k=ss(X,.42,1.)[...,None]*.62; bg=bg*(1-k)+f*k*.62+bg*k*.2
        b=np.exp(-((X-.95+.55*Y-(1.55-1.9*np.clip(t/1.0,0,1))*-1-.6)/.10)**2)[...,None]*.0; sw=np.clip((t-.12)/.95,0,1); ray=np.exp(-((X+.30*Y-(-.15+1.45*sw))/.075)**2)[...,None]*math.sin(math.pi*sw)*.34; bg=bg+ray*np.array([.40,.78,1.])
        g=np.clip(X*.8+Y*.2,0,1)[...,None]; edge=(hx(0x6FBF3F)*(1-g)+hx(0xFFC861)*g) if hi else (hx(0x4F9A4A)*(1-g)+hx(0xB9E07A)*g)
    if forest: back=garden(w,h,t,ox,oy,False)
    al=.92; o[...,:3]=bg*R[...,None]*al; o[...,3:]=R[...,None]*al; r=((R-Ri).clip(0,1)*.9)[...,None]; o=o*(1-r)+np.concatenate([edge,np.ones_like(r)],-1)*r
    if forest: back=big(back,ox,oy) if big else back; o=on4(back,o); fr=garden(w,h,t,ox,oy,True); fr=big(fr,ox,oy) if big else fr; sh=cv2.warpAffine(cv2.GaussianBlur(fr[...,3],(0,0),2.2*S),np.float32([[1,0,S],[0,1,3*S]]),(w,h))[...,None]*.5*R[...,None]; o[...,:3]*=1-sh; o=on4(o,fr)
    o=on4(o,mark(w,h,ox+30*S,oy+28*S,40*S)); o=on4(o,text(w,h,title,ox+58*S,oy+19*S,15*.95,'SemiBold',TX) if not big else shine(text(w,h,title,ox+58*S,oy+19.5*S,18.5,'Bold',TX),t,X,Y)); o=on4(o,text(w,h,det,ox+58*S,oy+38*S,12*.95,'Regular',MU if not forest else hx(0xBFC7B4)))
    if forest:      # a leaf lands on the right end of the pill; when the badge goes, it slips off and falls
        q=np.clip((t-.10)/.80,0,1); s=1-(1-q)**1.7; x=(BW-34)*S+ox+math.sin(s*5.2+.9)*(1-s)*46*S; y=oy+(-16+20*s)*S+S*1; rot=.55+(1-s)*.9*math.sin(s*6+1); f=int(60+s*28); fa=min(1,q*5)
        if t>hold-.1: d=t-hold+.1; x+=14*S*d+math.sin(d*5)*5*S; y+=(20*d+42*d*d)*S; rot+=d*1.6; f=int(np.clip(88-d*60,0,95))
        l=leaf(w,h,f,x,y,34*S,rot)*fa; sh=cv2.GaussianBlur(l[...,3],(0,0),2.5*S); M=np.float32([[1,0,2*S],[0,1,4*S]]); sh=(cv2.warpAffine(sh,M,(w,h))*.45)[...,None]; o[...,:3]*=1-sh; o=on4(o,l)
    return o*min(1,a)
def on4(o,l): return o*(1-l[...,3:])+l
# plants for the badge: cut out of the same scans the forest is made of, each standing on its own stem
def cuts(c,a,amin,mul=(1,1,1),th=90):
    C0=cv2.imread(c).astype(np.float32)/255*np.array(mul,np.float32); A0=cv2.resize(cv2.imread(a,0),C0.shape[1::-1]); m=(cv2.GaussianBlur(A0,(0,0),1.2)>th).astype(np.uint8); n,lab,st,_=cv2.connectedComponentsWithStats(m); o=[]
    for k in range(1,n):
        x,y,w,h,ar=st[k]
        if ar<amin or h<w*1.05: continue
        k_=(cv2.dilate((lab[y:y+h,x:x+w]==k).astype(np.uint8),np.ones((3,3)))>0)*A0[y:y+h,x:x+w].astype(np.float32)/255; im=np.dstack([np.clip(C0[y:y+h,x:x+w],0,1)*k_[...,None],k_]); f=240/h; o.append(cv2.resize(im,(max(8,int(w*f)),240),interpolation=cv2.INTER_AREA))
    return o
def bend(sp,c):     # curve a frond sideways towards its tip
    h,w=sp.shape[:2]; pad=int(abs(c)*h)+4; sp=cv2.copyMakeBorder(sp,0,0,pad,pad,cv2.BORDER_CONSTANT); y,x=np.mgrid[0:h,0:w+2*pad].astype(np.float32); return cv2.remap(sp,x-c*h*(1-y/h)**2,y,cv2.INTER_LINEAR)
def plant(o,sp,x,y,ang,L,wide=1.,lum=1.):       # stem at (x,y), pointing ang radians from straight up
    if L<1.5: return o
    h,w=sp.shape[:2]; k=L/h; c,s_=math.cos(ang),math.sin(ang); M=np.array([[c*k*wide,-s_*k,x-(c*k*wide*w/2-s_*k*h)],[s_*k*wide,c*k,y-(s_*k*wide*w/2+c*k*h)]],np.float32); l=cv2.warpAffine(sp,M,(o.shape[1],o.shape[0]),flags=cv2.INTER_AREA); l[...,:3]*=lum; return on4(o,l)
_PL=None
def plants():
    global _PL
    if _PL: return _PL
    T='assets/'; fe=cuts(T+'fern_02/textures/fern_02_diff_2k.jpg',T+'fern_02/textures/fern_02_alpha_2k.png',9000,(1.0,1.55,1.35),150); mo=cuts(T+'moss_01/textures/moss_01_diff_1k.jpg',T+'moss_01/textures/moss_01_alpha_1k.png',900,(.75,1.18,.80)); mo=[cv2.resize(m[:168],(m.shape[1],168)) for m in mo if m.shape[1]>70]; L=T+'leaf/LeafSet014/LeafSet014_2K-PNG_'; le=cuts(L+'Color.png',L+'Opacity.png',20000,(.55,.86,.70)); _PL=(fe,mo,le); print('plants',[len(a) for a in _PL]); return _PL
def rim(d):         # point on the pill's outline (badge px), clockwise from the middle of the left end; plus outward direction
    r=(BH-2)/2; a=math.pi*r/2; F=BW-2-2*r; cy=BH/2
    if d<a: q=d/r; return 1+r-r*math.cos(q),cy-r*math.sin(q),q-math.pi/2
    d-=a
    if d<F: return 1+r+d,1.,0.
    d-=F
    if d<2*a: q=d/r; return BW-1-r+r*math.sin(q),cy-r*math.cos(q),q
    d-=2*a
    if d<F: return BW-1-r-d,BH-1.,math.pi
    d-=F; q=d/r; return 1+r-r*math.sin(q),cy+r*math.cos(q),math.pi+q
PER=math.pi*(BH-2)+2*(BW-2-(BH-2)); G=np.random.default_rng(12)
gr=lambda t,a,b:(lambda q:1-(1-q)**3)(min(1,max(0,(t-a)/b)))
FERN=[(PER-19,-1.50,30,0,-.30),(PER-12,-1.28,35,1,-.32),(PER-2,-.98,31,2,-.26),(9,-.62,25,3,-.20),   # left end: arching up and out
      (PER/2+17,1.50,31,2,.30),(PER/2+9,1.26,36,3,.32),(PER/2-2,.94,30,0,.26),(PER/2-13,.58,24,1,.20)]          # right end
MOSS=sorted([(x,G.uniform(-.5,.5),G.uniform(6.5,9.5)+6.5*abs((x-150)/150)**3,int(G.integers(0,99)),G.uniform(.7,1.1)) for x in np.r_[np.linspace(13,287,92)+G.uniform(-1.5,1.5,92)]],key=lambda a:-a[2])
VINE=[(d,(1 if k%2 else -1),G.uniform(10.5,17.5),int(G.integers(0,99)),G.uniform(-.2,.2),G.uniform(.72,1.12)) for k,d in enumerate(np.arange(20,PER/2-4,8.6))]
def vy(d): return 1.5*math.sin(d*.11)+.8*math.sin(d*.27+1)
def garden(w,h,t,ox,oy,front):
    fe,mo,le=plants(); o=np.zeros((h,w,4),np.float32); sw=lambda k:.045*math.sin(t*2.1+k)
    P=lambda d,k=0.:(lambda a:(ox+(a[0]+math.sin(a[2])*k)*S,oy+(a[1]-math.cos(a[2])*k)*S,a[2]))(rim(d%PER))
    if not front:       # ferns fan out from behind both ends
        for i,(d,a,L,k,c) in enumerate(FERN): x,y,_=P(d,-7); g=gr(t,.05+.03*i,.55); o=plant(o,bend(fe[k%len(fe)],-c*1.25),x,y,a+sw(i)+(1-g)*.5*np.sign(-a),(L+7)*S*g,1.5,.80+.06*(i%4))
        return o
    for i,(d,a,L,k,b) in enumerate(MOSS): ed=max(0,27-min(d,300-d)); yb=BH-1-(27-math.sqrt(max(0,27*27-ed*ed)))+1.5; o=plant(o,mo[k%len(mo)],ox+d*S,oy+yb*S,a+sw(i)*.7+.5*((d-150)/150)**5,L*S*gr(t,.10+.006*(i%40),.4),1.45,b)
    # the vine creeps along the top from the left, its leaves opening behind the tip
    E=20+(PER/2-26)*gr(t,.08,.85); ds=np.arange(6,E,1.5); q=np.array([P(d,vy(d))[:2] for d in ds]) if len(ds)>1 else None
    if q is not None:
        for wd,c in((1.7,(.05,.13,.10)),(.9,(.13,.32,.24))): m=np.zeros((h,w),np.uint8); cv2.polylines(m,[(q*16).astype(np.int32)],False,255,max(1,round(wd*S)),cv2.LINE_AA,4); m=m[...,None]/255.; o=on4(o,np.concatenate([np.array(c)*m,m],-1).astype(np.float32))
    for i,(d,sd,L,k,j,b) in enumerate(VINE):
        if d>E: break
        x,y,n=P(d,vy(d)); g=min(1,(E-d)/34); g=g*g*(3-2*g); o=plant(o,le[k%len(le)],x,y,n+(1.0-.30*g if sd>0 else 2.05-.22*g)+j+sw(i)*1.6,L*(1. if sd>0 else .66)*S*g,.72+.28*g,b)
    return o
def game(w,h,t):        # a made-up shooter scene, only there to judge the badge on something busy
    yy,xx=np.mgrid[0:h,0:w].astype(np.float32); sk=np.array([.86,.74,.60])*(1-yy/h)[...,None]+np.array([.62,.76,.86])*(yy/h)[...,None]; o=sk.astype(np.float32); d=6*math.sin(t*.8)
    def box(pts,c): cv2.fillPoly(o,[((np.array(pts,float)*[w,h]+[d,0])*16).astype(np.int32)],c,cv2.LINE_AA,4)
    box([(-.1,.62),(1.1,.62),(1.1,1.1),(-.1,1.1)],(.44,.60,.70)); box([(-.1,.12),(.30,.27),(.30,.68),(-.1,.92)],(.40,.58,.72)); box([(1.1,.05),(.70,.25),(.70,.67),(1.1,.95)],(.30,.46,.60)); box([(.30,.33),(.46,.33),(.46,.66),(.30,.68)],(.52,.70,.82)); box([(.56,.30),(.70,.25),(.70,.67),(.56,.65)],(.46,.64,.77)); box([(.60,.44),(.655,.43),(.655,.655),(.60,.65)],(.13,.17,.22)); box([(.05,.36),(.15,.375),(.15,.62),(.05,.65)],(.17,.24,.32)); box([(.36,.58),(.45,.58),(.45,.72),(.36,.73)],(.22,.40,.56)); box([(.40,.52),(.47,.52),(.47,.62),(.40,.62)],(.26,.46,.63))
    o[:]=cv2.GaussianBlur(o,(0,0),1.1); o*= (1-.25*np.clip(((xx/w-.5)**2+(yy/h-.5)**2)*2,0,1))[...,None]
    box([(.60,1.1),(.655,.80),(.70,.79),(.86,1.1)],(.11,.12,.13)); box([(.625,.84),(.66,.795),(.676,.80),(.66,.86)],(.20,.21,.22)); c=(int(w/2),int(h/2))
    for a,b in(((8,0),(18,0)),((-8,0),(-18,0)),((0,8),(0,18)),((0,-8),(0,-18))): cv2.line(o,(c[0]+a[0],c[1]+a[1]),(c[0]+b[0],c[1]+b[1]),(.45,1.,.55),3,cv2.LINE_AA)
    return o
def badge_frame(t,forest=True,w=1280,h=720):
    o=game(w,h,t); ev=((.35,'Triple kill','Saved as a highlight',True),(4.0,'Marked','Marker added at 12:34',False)); 
    for t0,a,b,hi in ev:
        q=t-t0
        if 0<=q<3.3: l=badge(q,a,b,hi,forest); x=(w-l.shape[1])//2; y=28*S-28*S; o[y:y+l.shape[0],x:x+l.shape[1]]=on(o[y:y+l.shape[0],x:x+l.shape[1]],l)
    return o
# ---------- big moments: five kills, five blossoms, then everything bursts into bloom ----------
def shine(l,t,X,Y): g=np.clip(Y*1.6-.15,0,1)[...,None]; c=np.array([.62,.90,1.])*(1-g)+np.array([.22,.68,1.])*g; b=np.exp(-((X+.35*Y-(-.1+1.5*np.clip((t-.95)/.8,0,1)))/.05)**2)[...,None]; c=c+(1-c)*b; return np.concatenate([(c*l[...,3:]).astype(np.float32),l[...,3:]],-1)
def flower(op,ace,_c={}):       # an open blossom, drawn once per stage
    k=(int(round(op*10)),ace)
    if k in _c: return _c[k]
    n=200; y,x=(np.mgrid[0:n,0:n].astype(np.float32)-n/2+.5)/(n/2); r=np.hypot(x,y); th=np.arctan2(y,x); o=np.zeros((n,n,4),np.float32); q=k[0]/10
    for lay,(rot,R) in enumerate(((.63,.97),(0,.86))):
        for p in range(5):
            a=(th-rot-p*2*math.pi/5+math.pi)%(2*math.pi)-math.pi; L=R*(.30+.70*q); u=r/L; wd=(.16+.50*q)*np.sin(np.clip(u,0,1)*math.pi*.80+.18)**.8*(1-.10*np.exp(-(a/.05)**2)*(u>.85)); m=np.clip((wd-np.abs(np.sin(a))*np.clip(u,.02,9)*1.0)*22,0,1)*np.clip((1-u)*16,0,1)*(np.cos(a)>0); sh=.70+.30*np.clip(u,0,1)-.16*np.exp(-(a/.07)**2)+.05*np.sin(a*46); sh=sh*(.86 if lay==0 else 1.)-.12*np.clip(np.abs(a)/.6,0,1)
            ba,ti=(np.array([.10,.55,1.]),np.array([.10,.28,.98])) if ace else (np.array([.50,.86,1.]),np.array([.93,.96,1.])); c=(ba+(ti-ba)*np.clip(u*1.5-.15,0,1)[...,None])*sh[...,None]; m=m[...,None]; o=o*(1-m)+np.concatenate([c*m,m],-1)
    g=np.random.default_rng(3)
    for _ in range(26): rr=.20*q*math.sqrt(g.random())+.02; an=g.uniform(0,6.28); cv2.circle(o,(int((n/2+rr*math.cos(an)*n/2)*16),int((n/2+rr*math.sin(an)*n/2)*16)),int(16*n*.022),((.10,.72,1.,1.) if not ace else (.35,.90,1.,1.)),-1,cv2.LINE_AA,4)
    _c[k]=cv2.GaussianBlur(np.clip(o,0,1),(0,0),.8); return _c[k]
def spr(o,sp,x,y,size,rot=0.,sq=1.,al=1.):
    n=sp.shape[0]; k=size/n; c,s_=math.cos(rot)*k,math.sin(rot)*k; l=cv2.warpAffine(sp,np.array([[c*sq,-s_,x-(c*sq-s_)*n/2],[s_*sq,c,y-(s_*sq+c)*n/2]],np.float32),(o.shape[1],o.shape[0]),flags=cv2.INTER_AREA if k<.6 else cv2.INTER_LINEAR)*al; return on4(o,l)
G3=np.random.default_rng(41); SW=[(G3.uniform(0,6.28),G3.uniform(.55,1.25),G3.uniform(20,40),int(G3.integers(0,95)),G3.uniform(-3,3),G3.uniform(.6,1.2),G3.uniform(-1,1)) for _ in range(46)]; PT_=[(G3.uniform(-.62,.62),G3.uniform(0,1),G3.uniform(8,15),G3.uniform(0,6.28),G3.uniform(.7,1.3)) for _ in range(34)]; BL=[(58,1.),(103,1.12),(150,1.32),(197,1.12),(242,1.)]
T5=.84; pop=lambda x:0. if x<=0 else 1. if x>=1 else 1+2.2*(x-1)**3+1.2*(x-1)**2
def autumn(l,k): a=np.stack([l[...,1]*.10,l[...,1]*.52,np.clip(l[...,1]*1.55,0,l[...,3])],-1); return np.concatenate([l[...,:3]*(1-k)+a*k,l[...,3:]],-1)
def big_frame(t,kind,w=1280,h=720,hold=3.9):
    global S
    ace=kind=='ace'; q=t-.35; o=game(w,h,t); tot=hold+.61
    if not 0<=q<tot+.35: return o
    S0,S=S,2.5; BW_,BH_=BW*S,BH*S; cx,cy=w/2,(34+BH/2)*S; yy,xx=np.mgrid[0:h,0:w].astype(np.float32); al=min(1,q/.16)*(1 if q<hold+.16 else max(0,1-(q-hold-.16)/.45)); b=q-T5; warm=np.array([.18,.52,1.]) if ace else np.array([.42,.80,1.])
    ex=np.hypot((xx-cx)/1.9,yy-cy); f=max(0,1-b/.55)**2 if b>0 else 0
    lum=np.exp(-(ex/(120+190*min(1,max(0,b)*3)))**2)*(.62*f+(.20 if b>0 else .10*max(0,q/T5))*al)
    if b>0:       # soft shafts of light fall from the badge
        an=np.arctan2(yy-cy+60,(xx-cx)*.8); ray=(.5+.5*np.sin(an*17+q*.5))*(.5+.5*np.sin(an*29-q*.8+1)); lum=lum+ray*np.exp(-(ex/250)**2)*.42*max(0,1-b/2.6)*min(1,b*7)
        rr=60+b*620; lum=lum+np.exp(-((ex-rr)/(10+26*b))**2)*.42*max(0,1-b/.6)
    o=1-(1-o)*(1-np.clip(lum[...,None]*warm,0,1)); back=np.zeros((h,w,4),np.float32); front=np.zeros((h,w,4),np.float32)
    if b>0:       # leaves are thrown out, swing round the badge, then drift down
        for a0,sp,sz,f0,ro,br,dy in SW:
            k=b*sp; r=1-math.exp(-k*3.1); an=a0+2.7*r+.5*b; x=cx+math.cos(an)*(BW_*.36+r*BW_*.42); y=cy+math.sin(an)*(24+r*86)+dy*26*r+30*max(0,b-.55)**1.5; fa=min(1,b*9)*max(0,1-max(0,b-.8)/.9)
            if fa<=0: continue
            L=C.sprite(int((f0+q*55)%C.path.NLEAF)); L=np.concatenate([L[...,:3]*br*(.75 if math.sin(an)<0 else 1.),L[...,3:]],-1); L=autumn(L,1.) if ace else L
            if math.sin(an)<0: back=spr(back,L,x,y,sz*(1.45 if math.sin(an)<0 else 1.8),ro+q*1.8,1.,fa)
            else: front=spr(front,L,x,y,sz*1.9,ro+q*1.8,1.,fa)
    tint=(lambda l,ox,oy:(lambda x:autumn(l,ss(max(0,b)*820-np.abs(x-l.shape[1]/2),0,130)[...,None]))(np.mgrid[0:l.shape[0],0:l.shape[1]][1].astype(np.float32))) if ace else (lambda l,ox,oy:l)
    name,det=('Ace','5 kills · Saved as a highlight') if ace else ('Pentakill','5 kills · Saved as a highlight'); B=badge(q,name,det,True,True,hold,tint); bh,bw=B.shape[:2]; k=1+.09*math.exp(-max(0,b)*7)*math.sin(min(1,max(0,b)*9)*math.pi/2)*(b>0) ; ox,oy=(BW+92)*S/2,(28+BH/2)*S; l=cv2.warpAffine(B,np.float32([[k,0,cx-ox*k],[0,k,cy-oy*k]]),(w,h),flags=cv2.INTER_LINEAR)
    o=on(o,back); 
    if b>0: e=cv2.GaussianBlur(l[...,3],(0,0),13)[...,None]*(.75*f+.22*al)*.9; o=1-(1-o)*(1-np.clip(e*warm,0,1))
    o=on(o,l); fl=np.zeros((h,w,4),np.float32); gl=np.zeros((h,w),np.float32)
    for i,(x,s_) in enumerate(BL):       # one blossom for every kill
        z=(q-.24-.145*i)/.30
        if z<=0: continue
        g=pop(min(1,z)); px,py=cx+(x-150)*S*k,cy-(BH/2-1)*S*k; fl=spr(fl,flower(min(1,max(.05,z*.9)),ace),px,py,23*S*s_*g,.25*i+.5*(1-min(1,z))+.05*math.sin(q*2+i),1.,al); gl+=np.exp(-((xx-px)**2+(yy-py)**2)/(2*(15*S*s_)**2))*max(0,1-abs(z-.55)/1.1)*.85
    sh=cv2.warpAffine(cv2.GaussianBlur(fl[...,3],(0,0),5),np.float32([[1,0,2],[0,1,7]]),(w,h))[...,None]*.42*np.clip(l[...,3:],0,1); o=o*(1-sh); o=on(o,fl); o=1-(1-o)*(1-np.clip(gl[...,None]*warm,0,1)); clean=o; o=on(o,front)
    if b>0:
        L=np.zeros((h,w),np.float32)
        for x0,d,sz,ph,sp in PT_:     # petals, or sparks, keep falling for a while
            z=b-d*1.5
            if z<=0: continue
            if ace: x=cx+x0*BW_*1.05+18*math.sin(z*4+ph); y=cy-20-95*z*sp; a=max(0,1-z/1.5); cv2.circle(L,(int(x*16),int(y*16)),int(16*(1.5+1.6*a)),float(a*al),-1,cv2.LINE_AA,4)
            else:
                x=cx+x0*BW_*1.05+26*math.sin(z*2.2+ph); y=cy-BH_*.45+(48*z+10*z*z)*sp; a=min(1,z*6)*max(0,1-max(0,z-1.1)/.9)*al; p=np.zeros_like(fl)
                if a>0: c=(np.cos(z*5+ph)*.5+.6)*sz; cv2.ellipse(o,((x,y),(float(sz*1.5),float(max(2.5,c))),float(math.degrees(ph+z*2))),tuple(float(v) for v in (np.array([.90,.95,1.])*a+o[int(np.clip(y,0,h-1)),int(np.clip(x,0,w-1))]*(1-a))),-1,cv2.LINE_AA)
        if ace: L=L+.9*cv2.GaussianBlur(L,(0,0),5); o=1-(1-o)*(1-np.clip(L[...,None]*np.array([.15,.55,1.]),0,1))
    x0,x1,y0,y1=cx-(BW/2-14)*S,cx+(190-BW/2)*S,cy-BH_*.36,cy+BH_*.36; m=(ss(xx,x0-30,x0)*(1-ss(xx,x1,x1+40))*ss(yy,y0-12,y0)*(1-ss(yy,y1,y1+10)))[...,None]; o=o*(1-m)+clean*m    # nothing ever covers the words
    S=S0; return o
def _job(a): cv2.setNumThreads(1); k,i=a; o=badge_frame(i/60) if k=='badge' else big_frame(i/60,k); return (np.clip(o,0,1)*255+.5).astype(np.uint8)
def movie(k,sec,f):
    import multiprocessing as mp; plants(); C.sprite(0); woods(0,64,40); o=Out(f,1280,720)
    with mp.get_context('fork').Pool(4) as p:
        for im in p.imap(_job,[(k,i) for i in range(int(sec*60))],chunksize=4): o.p.stdin.write(im.tobytes())
    o.end()
if __name__=='__main__':
    if sys.argv[1]=='gsheet': cv2.imwrite('t/big.png',np.vstack([np.hstack([cv2.resize((np.clip(big_frame(t+.35,k),0,1)*255).astype(np.uint8)[:480],(860,322),interpolation=cv2.INTER_AREA) for t in r]) for k,r in(('penta',(.55,.95)),('penta',(1.35,2.6)),('ace',(.9,1.05)),('ace',(1.5,3.0)))])); sys.exit()
    if sys.argv[1]=='movie': movie(sys.argv[2],float(sys.argv[3]),sys.argv[4]); sys.exit()
    k=sys.argv[1]; os.makedirs('out2',exist_ok=True)
    if k=='bsheet': cv2.imwrite('t/ex.png',(np.clip(np.vstack([np.hstack([badge_frame(t)[:230,220:1060] for t in r]) for r in((.55,.8),(1.3,2.4),(3.35,5.6))]),0,1)*255).astype(np.uint8))
    if k=='sheet':
        a=np.hstack([cv2.resize(splash_frame(t,True),(640,400),interpolation=cv2.INTER_AREA) for t in(.45,.9)]); a2=np.hstack([cv2.resize(splash_frame(t,f),(640,400),interpolation=cv2.INTER_AREA) for t,f in((1.6,True),(1.2,False))]); b=np.vstack([np.hstack([badge_frame(t)[:200,320:960] for t in r]) for r in((.75,2.2),(3.25,5.6))]); cv2.imwrite('t/ex.png',(np.clip(np.vstack([a,a2,b]),0,1)*255).astype(np.uint8))
    if k=='splash':
        o=Out('out2/splash.mp4',1280,800); [o(splash_frame(i/60-.35,True)) for i in range(int(2.95*60))]; o.end(); o=Out('out2/splash-now.mp4',1280,800); [o(splash_frame(i/60-.35,False)) for i in range(int(2.5*60))]; o.end()
    if k=='badge':
        o=Out('out2/badge.mp4',1280,720); [o(badge_frame(i/60)) for i in range(int(7.6*60))]; o.end()
