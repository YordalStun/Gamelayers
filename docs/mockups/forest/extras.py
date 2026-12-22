# Forest splash and forest in-game badge. Same size, text and timing as client/src/ui/overlay.cpp.   extras.py splash|badge|sheet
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
    o=on(o,m); ta=eo((t-.35)/.4); o=on(o,text(w,h,'Game Layers',w/2,191*S,28*.96,'SemiBold',TX,ta,True)); o=on(o,text(w,h,'Version 0.1.0 build 71',w/2,224*S,13*.96,'Regular',MU if not forest else hx(0xC9CDBE),ta,True))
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
def badge(t,title,det,hi,forest):       # premultiplied RGBA; forest art stays inside a slightly taller window
    PT,PB,PL=14,34,18; w,h=(BW+2*PL)*S,(BH+PT+PB)*S; a=t/.16 if t<.16 else 1 if t<2.76 else max(0,1-(t-2.76)/.45); sl=(1-eo(t/.16))*-8*S; oy,ox=PT*S+sl,PL*S; o=np.zeros((h,w,4),np.float32)
    R=rrect(w,h,ox+S,oy+S,ox+(BW-1)*S,oy+(BH-1)*S,(BH-2)/2*S); Ri=rrect(w,h,ox+S*2.4,oy+S*2.4,ox+(BW-2.4)*S,oy+(BH-2.4)*S,(BH-4.8)/2*S); yy,xx=np.mgrid[0:h,0:w].astype(np.float32); X=(xx-ox)/(BW*S); Y=(yy-oy)/(BH*S)
    bg=np.ones((h,w,3),np.float32)*NI; e=hx(0xF5A524) if hi else VI; edge=np.ones((h,w,3),np.float32)*e
    if forest:
        fo=cv2.resize(cv2.GaussianBlur(woods(0,BW*S,int(BW*.62)*S),(0,0),1.2),(BW*S,int(BW*.62)*S)); f=np.zeros((h,w,3),np.float32); y0=int(oy); c=fo[60*S:60*S+BH*S]; f[max(0,y0):y0+BH*S,int(ox):int(ox)+BW*S]=c[:min(BH*S,h-y0)]; k=ss(X,.42,1.)[...,None]*.62; bg=bg*(1-k)+f*k*.62+bg*k*.2
        b=np.exp(-((X-.95+.55*Y-(1.55-1.9*np.clip(t/1.0,0,1))*-1-.6)/.10)**2)[...,None]*.0; sw=np.clip((t-.12)/.95,0,1); ray=np.exp(-((X+.30*Y-(-.15+1.45*sw))/.075)**2)[...,None]*math.sin(math.pi*sw)*.34; bg=bg+ray*np.array([.40,.78,1.])
        g=np.clip(X*.8+Y*.2,0,1)[...,None]; edge=(hx(0x6FBF3F)*(1-g)+hx(0xFFC861)*g) if hi else (hx(0x4F9A4A)*(1-g)+hx(0xB9E07A)*g)
    al=.92; o[...,:3]=bg*R[...,None]*al; o[...,3:]=R[...,None]*al; r=((R-Ri).clip(0,1)*.9)[...,None]; o=o*(1-r)+np.concatenate([edge,np.ones_like(r)],-1)*r
    o=on4(o,mark(w,h,ox+30*S,oy+28*S,40*S)); o=on4(o,text(w,h,title,ox+58*S,oy+19*S,15*.95,'SemiBold',TX)); o=on4(o,text(w,h,det,ox+58*S,oy+38*S,12*.95,'Regular',MU if not forest else hx(0xBFC7B4)))
    if forest:      # a leaf lands on the right end of the pill; when the badge goes, it slips off and falls
        q=np.clip((t-.10)/.80,0,1); s=1-(1-q)**1.7; x=(BW-34)*S+ox+math.sin(s*5.2+.9)*(1-s)*46*S; y=oy+(-16+20*s)*S+S*1; rot=.55+(1-s)*.9*math.sin(s*6+1); f=int(60+s*28); fa=min(1,q*5)
        if t>2.50: d=t-2.50; x+=14*S*d+math.sin(d*5)*5*S; y+=(20*d+42*d*d)*S; rot+=d*1.6; f=int(np.clip(88-d*60,0,95))
        l=leaf(w,h,f,x,y,34*S,rot)*fa; sh=cv2.GaussianBlur(l[...,3],(0,0),2.5*S); M=np.float32([[1,0,2*S],[0,1,4*S]]); sh=(cv2.warpAffine(sh,M,(w,h))*.45)[...,None]; o[...,:3]*=1-sh; o=on4(o,l)
    return o*min(1,a)
def on4(o,l): return o*(1-l[...,3:])+l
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
        if 0<=q<3.3: l=badge(q,a,b,hi,forest); x=(w-l.shape[1])//2; y=28*S-14*S; o[y:y+l.shape[0],x:x+l.shape[1]]=on(o[y:y+l.shape[0],x:x+l.shape[1]],l)
    return o
if __name__=='__main__':
    k=sys.argv[1]; os.makedirs('out2',exist_ok=True)
    if k=='sheet':
        a=np.hstack([cv2.resize(splash_frame(t,True),(640,400),interpolation=cv2.INTER_AREA) for t in(.45,.9)]); a2=np.hstack([cv2.resize(splash_frame(t,f),(640,400),interpolation=cv2.INTER_AREA) for t,f in((1.6,True),(1.2,False))]); b=np.vstack([np.hstack([badge_frame(t)[:200,320:960] for t in r]) for r in((.75,2.2),(3.25,5.6))]); cv2.imwrite('t/ex.png',(np.clip(np.vstack([a,a2,b]),0,1)*255).astype(np.uint8))
    if k=='splash':
        o=Out('out2/splash.mp4',1280,800); [o(splash_frame(i/60-.35,True)) for i in range(int(2.95*60))]; o.end(); o=Out('out2/splash-now.mp4',1280,800); [o(splash_frame(i/60-.35,False)) for i in range(int(2.5*60))]; o.end()
    if k=='badge':
        o=Out('out2/badge.mp4',1280,720); [o(badge_frame(i/60)) for i in range(int(7.6*60))]; o.end()
