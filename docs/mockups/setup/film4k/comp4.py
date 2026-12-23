# comp4.py: puts the 4K film together: real frames (w/), stops with their really moving leaves (p/, l<k>/), sunbeams, fire, screens, mouse.
#   comp4.py run <part> <parts> [lo hi]   |  comp4.py at <frame> ...  (small pictures for checks)      frames from 3000 on: the "Not now" ending
import fcntl as _f,os as _o; _lk=open(_o.path.dirname(_o.path.abspath(__file__))+'/comp.lock','w'); _f.flock(_lk,_f.LOCK_EX)      # one at a time: two next to a render need more memory than there is
import os,sys; os.environ.setdefault('NUMBA_NUM_THREADS','2'); F0=os.path.dirname(os.path.abspath(__file__))+'/'; sys.path[:0]=[F0]; import tl; sys.path.insert(0,F0+'../hut'); os.chdir(F0+'../setup'); import hc,numpy as np,cv2,math,json,time,OpenEXR,fx,cam; from hc import S; cv2.setNumThreads(2)
W=int(os.environ.get('OW','3840')); Q=W/1280; H=int(768*Q); P=fx.P; FPS=30; OFF=tl.OFF; LENS_=cam.LENS*16/9/(1280/768); yy,xx=np.mgrid[0:H,0:W].astype(np.float32); xx=(xx+.5)/Q-.5; yy=(yy+.5)/Q-.5
def rd(f):      # colour (and how solid), distance
    o={}
    for p in OpenEXR.File(f,separate_channels=False).parts: o.update({k:v.pixels for k,v in p.channels.items()})
    c=o['RGBA'] if 'RGBA' in o else o['RGB']; z=np.clip(o['Mist.Z'].astype(np.float32),1e-4,1)**2*80; c=np.minimum(c.astype(np.float32),14.)
    if c.shape[1]!=W: c=cv2.resize(c,(W,H),interpolation=cv2.INTER_AREA if c.shape[1]>W else cv2.INTER_CUBIC); z=cv2.resize(z,(W,H),interpolation=cv2.INTER_NEAREST)
    return c,z
small=lambda a:cv2.resize(a,(1280,768),interpolation=cv2.INTER_AREA) if W!=1280 else a
big=lambda a,i=cv2.INTER_LINEAR:cv2.resize(a.astype(np.float32),(W,H),interpolation=i) if W!=1280 else a
def near(z): q=W//1280; return z[:H//q*q,:W//q*q].reshape(768,q,1280,q).min((1,3)) if q>1 else z      # the closest thing in each small square: no light leaking over edges
_G={}
def rays_(key,b,z,t,steps=56):
    p,r,U,f=b; g=fx.march(z.astype(np.float32),p,r,U,f,LENS_,cam.SUN,fx.GOB,fx.SH,fx.SC['r'],fx.SC['U'],fx.SC['f'],fx.SC['p'],float(fx.SC['scale']),fx.NZ,t,steps,60.,fx.JIT,.25); s=768/720; return cv2.GaussianBlur(g,(0,0),1.3*s)*.75+cv2.GaussianBlur(g,(0,0),3.5*s)*.25
def shade(c,z,b,t,u):      # sunbeams, firelight, glowing windows, flames. The mist is already in the picture
    p,r,U,f=b; ray=float(hc.glare(u)) if u<39 else float(hc.glare(19.)); zs=near(z); g=rays_(None,b,zs,t); x=c.copy()
    if u>5.5 and u<39 or u>=39:
        V=hc.rays(b,1280,768); zz=np.minimum(zs,80.); X_=hc.hutspace(p+V*zz[...,None]); inn=((np.abs(X_[...,0])<2.62)&(X_[...,1]>.08)&(X_[...,1]<6.75)&(X_[...,2]<2.6)&(X_[...,2]>-.2)).astype(np.float32); w=hc.flick(t)*hc.warm(p,V,zz,t)
        if inn.max()>0:
            d=zz-hc.chord(p,V,zz); T=np.exp(-d*P['k'])[...,None]; cs=np.clip(V@cam.SUN,0,1)[...,None]; sun=float(hc.hazy(u if u<39 else 19.)); A=(np.array(P['amb'])*(1+.6*cs**2)+np.array(P['glow'])*(.10*cs**5+.30*cs**22)*sun)*(1-T); far=float(np.clip((-hc.hutspace(p)[1]-.4)/3.,0,1))*float(S((u-5.5)/3.)); k=(w+1.9*far*cv2.GaussianBlur(inn,(0,0),.8)).astype(np.float32); x+=np.maximum(x-big(A),0)*big(k)[...,None]
    x+=np.array(P['glow'],np.float32)*(big(g)*P['ray']*ray)[...,None]; F=hc.flames(b,z,t,W,H) if u>9 and u<39 else None
    if F is not None: x+=F.astype(np.float32)
    return (x*(hc.expo(u) if u<39 else 1.)).astype(np.float32)
bas=lambda q:tuple(np.asarray(a,np.float64) for a in cam.basis(q[:5])); PO=np.load(F0+'poses.npy'); WF=set(np.load(F0+'walkframes.npy').tolist()); DF=set(np.load(F0+'doorframes.npy').tolist()); _H={}
def keep(k,f):
    if k not in _H:
        while len(_H)>2: _H.pop(next(iter(_H)))
        _H[k]=f()
    return _H[k]
def stop(k,n,t,open_=False):      # standing still at stop k: one clean picture, every leaf in front of it really rendered for this moment
    c,z=keep((k,open_),lambda:rd(F0+f'p/{k}{"o" if open_ else ""}.exr')); f=F0+f'l{k}/{n%120:04d}.exr'
    if os.path.exists(f): lc,lz=rd(f); a=np.clip(lc[...,3:],0,1); c=c*(1-a)+lc[...,:3]; z=np.where(a[...,0]>.5,lz,z)
    elif 1<=k<=6 and not os.environ.get('NOLEAF'): raise SystemExit(f'leaves missing {f}')
    q=tl.Q[tl.IDX[k]]; return shade(c,z,bas(q),t,float(q[5]))
def film(n,t):
    c,z=rd(F0+f'w/{n:04d}.exr'); return shade(c,z,bas(PO[n]),t,float(PO[n][5]))
FE=None
def swing(n,t):      # the door opens: only its part of the picture is new in every frame
    global FE; k=tl.door(t)/104; a=stop(6,n,t); b=stop(6,n,t,True); x=a*(1-k)+b*k; f=F0+f'd/{n:04d}.exr'
    if not os.path.exists(f): return x
    c,z=[v.copy() for v in keep((6,k>.5),lambda:rd(F0+f'p/6{"o" if k>.5 else ""}.exr'))]; o={}
    for p in OpenEXR.File(f,separate_channels=False).parts: o.update({q:v.pixels for q,v in p.channels.items()})
    y1=H-int(round(.06*H)); x0=int(round(.38*W)); q=o['RGB'].astype(np.float32); h_,w_=int(round(.56*H)),int(round(.36*W)); q=cv2.resize(q,(w_,h_),interpolation=cv2.INTER_AREA) if q.shape[1]!=w_ else q; m=cv2.resize(o['Mist.Z'].astype(np.float32),(q.shape[1],q.shape[0]),interpolation=cv2.INTER_NEAREST); c[y1-q.shape[0]:y1,x0:x0+q.shape[1]]=q; z[y1-q.shape[0]:y1,x0:x0+q.shape[1]]=np.clip(m,1e-4,1)**2*80
    fl=F0+f'l6/{n%120:04d}.exr'
    if os.path.exists(fl): lc,lz=rd(fl); a_=np.clip(lc[...,3:],0,1); c=c*(1-a_)+lc[...,:3]; z=np.where(a_[...,0]>.5,lz,z)
    if FE is None: FE=cv2.GaussianBlur(((xx/1280>.385)&(xx/1280<.735)&(1-yy/768>.065)&(1-yy/768<.615)).astype(np.float32),(0,0),5*Q)[...,None]*((xx/1280>.381)&(xx/1280<.739)&(1-yy/768>.061)&(1-yy/768<.619))[...,None]
    qq=tl.Q[tl.IDX[6]]; return x*(1-FE)+shade(c,z,bas(qq),t,float(qq[5]))*FE
def ground(n):
    t=n/FPS
    if n>=3000: t-=100.; 
    if n in DF: return swing(n,t)
    if n in WF:
        x=film(n,t)
        if n>=3000: v=1-float(S((t-tl.UP[0])/.25)); return x if v<=0 else x*(1-v)+stop(6,n,t)*v
        for a,b,j,k in tl.LEG:
            if a-1e-6<=t<=b+1e-6:
                v=1-float(S((t-a)/.27)) if j else 0.; w=float(S((t-b+.27)/.27))
                if v>0: x=x*(1-v)+stop(j,n,t,j==6)*v
                if w>0: x=x*(1-w)+stop(k,n,t)*w
        return x
    if n>=3000: return stop(6,n,t)
    k=max([0]+[k for a,b,j,k in tl.LEG if t>=b-1e-6]); return stop(k,n,t)
BACK=None
if os.environ.get('BACK'):      # the clean ground as it came back from the other PC
    from fromvideo import Back; BACK=Back(os.environ['BACK']); ground=lambda n:BACK(n)
# ---- the way out of the welcome screen: the logo's three layers fly past while the walk begins ----
op=None
def opening(n):
    global op; t=n/FPS; PR=8.0
    if op is None:
        import importlib.util as iu; a_=sys.argv; sys.argv=['x','none']; sp=iu.spec_from_file_location('open4',F0+'../setup/open4n.py'); op=iu.module_from_spec(sp); sp.loader.exec_module(op); sys.argv=a_; w0=op.where; F1=op.F1K; mix=op.mix
        idle0=op.idle; op.idle=lambda t:idle0(t)*(1-float(S((t-PR+.1)/.3)))
        def where(k,t):
            x,y,zz,yaw,on=w0(k,t)
            if t>PR:
                d={'c':0.,'b':.10,'a':.20}[k]; v=min(1.,max(0.,t-PR-d)/.92); z0=zz; zz=z0-(z0-.16)*v**1.55; ex,ey=dict(c=(-.92,.10),b=(.98,.02),a=(-.12,.95))[k]; e=v**2.3; X=mix((x-640)/F1*z0,ex,e); Y=mix((384-op.LY)/F1*z0,ey,e); x,y=640+X/zz*F1,384-Y/zz*F1; yaw=yaw+dict(c=.35,b=-.35,a=0.)[k]*float(S(v/.6)); on=float(S((zz-.17)/.12))
            return x,y,zz,yaw,on
        op.where=where
    wk=float(S((t-PR)/.40)); pr=float(S((t-PR)/.12))*math.exp(-max(0,t-PR-.1)/.35); g=op.mix
    if wk<1:
        AL,d,base,amb,Bg,Bl,GL=op.leaves(n,t); ray=1.05*(1+.5*math.exp(-(t-3.)/1.2)); x=base+amb+op.GLOW*((big(op.beams(t))*(1-AL)+big(GL)*AL)*(P['ray']*ray))[...,None]; OF,CO,I=np.zeros((3,3),np.float32),np.zeros((3,3),np.float32),np.zeros(3,np.float32)
        for q,k in enumerate('abc'): X,Y,Z,yaw,on=op.where(k,t); OF[q]=op.pos(X,Y,max(Z,.5)-.12)-op.p; CO[q]=op.LAY[k]['col']; I[q]=on*(.34+.7*pr)*min(1.,Z/.9)
        x=x.astype(np.float32); op.lamps(x,op.VN,op.Dg,d,Bg,Bl,AL,OF,CO,I); x+=(op.motes(t,AL,d)*(1-wk)*np.clip(op.soft(x.mean(-1),8)*2.2,0,1.1))[...,None]*op.F3(1.,.84,.55); x*=1-(1-op.SHADE)*(1-wk); x=x*(1-wk)+ground(n)*wk if wk>0 else x
    else: x=ground(n); AL=np.zeros((H,W),np.float32); d=op.Dg; Bg=Bl=np.zeros((H,W,3),np.float32)
    if t<PR+.75: x=x.astype(np.float32); op.lamps(x,op.VN,op.Dg,d,Bg,Bl,AL,np.float32([op.pos(op.LX,op.LY,max(.5,op.ZE-2.2*(t-PR)))-op.p]),np.float32([(.62,.5,1.)]),np.float32([.5*(1-float(S((t-PR-.15)/.6)))*float(S((t-PR)/.1))]))
    x=np.ascontiguousarray(x,np.float32)
    for k in sorted('abc',key=lambda k:-op.where(k,t)[2]): op.put(x,k,t,.86+.5*pr,AL,d)
    return x
# ---- film look (fx.grade), without rounding ----
import numba as nb
@nb.njit(parallel=True,fastmath=True,cache=True)
def look(x,bl,out):
    H,W=x.shape[:2]; am=np.array([.004,.004,.016])
    for j in nb.prange(H):
        y=np.zeros(3)
        for i in range(W):
            l=0.
            for v in range(3): a=max(x[j,i,v]+bl[j,i,v],0.)*.80; y[v]=min(max(a*(2.51*a+.03)/(a*(2.43*a+.59)+.14),0.),1.); l+=y[v]/3
            g=(1-l)**3
            for v in range(3): y[v]+=g*am[v]
            t=.62+.55*max(l,0.)**.6; vg=1-.30*min(max(((i/W-.5)**2+(j/H-.5)**2)*1.9,0.),1.)
            for v in range(3): out[j,i,2-v]=min(max(min(max(l+(y[v]-l)*1.22,0.),1.)*t*vg,0.),1.)**(1/2.2)
def grade(x):
    x=np.maximum(x,0)*P['exp']; br=small(np.clip(x-.75,0,6).astype(np.float32)); s=768/720; bl=big(sum(cv2.GaussianBlur(br,(0,0),q*s)*w for q,w in((6,.22),(20,.16),(60,.12)))); o=np.empty((H,W,3),np.float32); look(x.astype(np.float32),bl,o); return o
# ---- screens and mouse: the same definitions as the two drafts ----
sa=open(F0+'../setup/film.py').read(); na=dict(A=[],S=S,math=math); exec(sa[sa.index('FPS=30; P0=8.0'):sa.index("if A and A[0]=='plan'")]+sa[sa.index('SL=lambda v'):sa.index('def dim(')],na)
def nb_(who):
    s=open(F0+'../hut/film2.py').read(); d=dict(math=math,S=S,FPS=30); exec(s[s.index('ss=lambda x'):s.index("END=T['end']")].replace("if WHO=='no'",f"if '{who}'=='no'"),d); d['WHO']=who; exec(s[s.index("END=T['end']"):s.index("key=lambda n,o")]+s[s.index("if WHO=='yes': MV="):s.index('def over(')],d); return d
NB=dict(yes=nb_('yes'),no=nb_('no')); key=lambda n,o:n+'_'+'_'.join(f'{k}{v}' for k,v in sorted(o.items())); PLAN=json.load(open(F0+'plan.json'))
def screens(n):      # (name, options, how solid, stop)
    t=n/FPS
    if n>=3000: return [(a,o,k,6) for a,o,k,_ in NB['no']['panels'](t-100)]
    o=[]; SG=na['SEG']; R0=na['RUN0']
    for i in range(4):
        a,b,c=SG[i]; nx=SG[i+1][0]; k=float(S((t-b+1.05)/.8)*(1-S((t-nx)/.32)))
        if k<=0: continue
        if i==0 and R0<=t<R0+.35: o+=[('ask',dict(hot=1.0,down=0),1-float(S((t-R0)/.22)),1),(*na['panel'](0,t),float(S((t-R0-.08)/.25)),1)]
        else: o.append((*na['panel'](i,min(t,c-1e-3)),k,i+1))
    if t>OFF+1.7: o+=[(a,q,k,s+4) for a,q,k,s in NB['yes']['panels'](t-OFF) if a!='spc']
    return o
_P={}
def png(n,o):
    k=key(n,o)
    if k not in PLAN: k=key(n,dict(hot=0.0,down=0))
    if k not in _P:
        if len(_P)>3: _P.pop(next(iter(_P)))
        a=cv2.imread(F0+f'pq/{k}.png',-1).astype(np.float32)/255; a=a if a.shape[1]==W else cv2.resize(a,(W,H),interpolation=cv2.INTER_AREA); a[...,:3]*=a[...,3:]; _P[k]=a
    return _P[k]
def stand(k,b):      # a screen stands 2.1 m in front of its stop: where its corners are from here (1280 wide numbers)
    p0,r0,U0,f0=cam.basis(tl.Q[tl.IDX[k],:5]); p,r,U,f=b; L=cam.LENS*16/9*768; o=[]
    for x,y in((0,0),(1280,0),(1280,768),(0,768)):
        X=p0+(f0+(x-640)/L*r0+(384-y)/L*U0)*2.1-p; c=X@f
        if c<=.12: return None
        o.append((X@r/c*L+640,384-X@U/c*L))
    return cv2.getPerspectiveTransform(np.float32([[0,0],[1280,0],[1280,768],[0,768]]),np.float32(o))
SC=np.diag([Q,Q,1.]); x1,y1=np.meshgrid(np.arange(1280,dtype=np.float32),np.arange(768,dtype=np.float32)); dim=lambda cx,cy,sx,sy:np.exp(-(((x1-cx)/sx)**2)**1.4-(((y1-cy)/sy)**2)**1.3)
DIM=dict(ask=(dim(640,400,470,330),.42),res=(dim(640,380,520,370),.46),dir=(dim(640,380,560,350),.48),spc=(dim(640,400,560,400),.52),pc=(dim(640,400,470,330),.42),crew=(np.maximum(dim(640,60,620,140)*.9,dim(640,690,420,110)*.6),.55),code=(dim(1020,360,300,330),.45),acc=(dim(1020,360,300,350),.45),inn=(dim(640,190,470,230),.62)); DIM['run']=DIM['ask']
CUR=cv2.imread(F0+'cur.png',-1).astype(np.float32)/255; CUR=CUR if W==3840 else cv2.resize(CUR,None,fx=Q/3,fy=Q/3,interpolation=cv2.INTER_AREA); CUR[...,:3]*=CUR[...,3:]
def cursor(n):
    t=n/FPS
    if n>=3000: return NB['no']['cursor'](t-100)
    return na['cursor'](t) if t<41. else NB['yes']['cursor'](t-OFF)
over=lambda y,a,k:y*(1-a[...,3:]*k)+a[...,:3]*k; MB={}
def mainpage(who):
    if who not in MB: MB[who]=[(lambda a:a if a.shape[1]==W else cv2.resize(a,(W,H),interpolation=cv2.INTER_AREA))(cv2.imread(F0+f'm/{q}.png').astype(np.float32)/255) for q in('bg','page_'+who)]
    return MB[who]
def frame(n):
    t=n/FPS; no=n>=3000; tt=t-100 if no else t; M_=tl.MAINNO if no else tl.MAIN; END=tl.ENDNO if no else tl.END; ss=NB['yes']['ss']; q=ss((tt-M_)/1.25)
    if q<1:
        x=opening(n) if n<277 else ground(n); mv=n in WF; b=bas(PO[n]); L=[]
        for a,o,k,i in screens(n):
            M=stand(i,b) if mv and not no else None
            if mv and not no and M is None: continue
            L.append((a,o,k,M))
        for a,o,k,M in L: g,s=DIM[a]; g=g if M is None else cv2.warpPerspective(g,M,(1280,768)); x=x*(1-big(g)*s*k)[...,None]
        lift=ss((tt-M_+.75)/1.5); x=x*(1+lift*(.9 if no else .55)); y=grade(x)
        if n<260 and os.path.exists(F0+f'../setup/ov4/{n:03d}.png'): a=cv2.imread(F0+f'../setup/ov4/{n:03d}.png',-1).astype(np.float32)/255; a=a if a.shape[1]==W else cv2.resize(a,(W,H),interpolation=cv2.INTER_AREA); a[...,:3]*=a[...,3:]; y=over(y,a,1.)
        for a,o,k,M in L: a=png(a,o); a=a if M is None else cv2.warpPerspective(a,SC@M@np.linalg.inv(SC),(W,H),flags=cv2.INTER_AREA if False else cv2.INTER_LINEAR); y=over(y,a,k)
    if q>0:
        MBx=mainpage('no' if no else 'yes'); p=ss((tt-M_-.95)/.55); m=MBx[0]*(1-p)+MBx[1]*p; m=np.clip(m*(1+.55*(1-ss((tt-M_)/1.7))),0,1); y=m if q>=1 else y*(1-q)+m*q
    cx,cy,on=cursor(n)
    if on>0:      # the mouse, placed to a fraction of a pixel
        h_,w_=CUR.shape[:2]; X,Y=int(math.floor(cx*Q)),int(math.floor(cy*Q)); c=cv2.warpAffine(CUR,np.float32([[1,0,cx*Q-X],[0,1,cy*Q-Y]]),(w_+1,h_+1)); X0,Y0,X1,Y1=max(X,0),max(Y,0),min(X+w_+1,W),min(Y+h_+1,H)
        if X1>X0 and Y1>Y0: y[Y0:Y1,X0:X1]=over(y[Y0:Y1,X0:X1],c[Y0-Y:Y1-Y,X0-X:X1-X],on)
    y=y*(1-ss((tt-END+.5)/.5)); g=np.random.default_rng(n).standard_normal((H,W),np.float32)*.0035; return (np.clip(y+g[...,None],0,1)*255+.5).astype(np.uint8)
def ready(n):      # is everything this frame needs there yet?
    if BACK: return n in BACK.at or not need(n)
    if n in WF and not os.path.exists(F0+f'w/{n:04d}.exr'): return False
    try: ks=need(n)
    except Exception: return False
    return all(os.path.exists(F0+k) for k in ks)
def need(n):
    t=n/FPS; no=n>=3000; M_=tl.MAINNO+100 if no else tl.MAIN
    if t>=M_+1.25: return []
    o=[]; lay=lambda k,op_=False:[f'p/{k}{"o" if op_ else ""}.exr']+([f'l{k}/{n%120:04d}.exr'] if k<=6 else [])
    if n in DF: return lay(6)+lay(6,True)+([f'd/{n:04d}.exr'] if 0<tl.door(t)<104 else [])
    if n in WF:
        if no: return lay(6) if t-100-tl.UP[0]<.25 else []
        for a,b,j,k in tl.LEG:
            if a-1e-6<=t<=b+1e-6: return (lay(j,j==6) if j and t-a<.27 else [])+(lay(k) if t-b+.27>0 else [])
    if no: return lay(6)
    k=max([0]+[k for a,b,j,k in tl.LEG if t>=b-1e-6]); return lay(k)
if __name__=='__main__':
    if sys.argv[1]=='at':
        F=[]
        for a in sys.argv[2:]: t0=time.time(); F.append(cv2.resize(frame(int(a)),(960,576),interpolation=cv2.INTER_AREA)); print(a,round(time.time()-t0,1),'s',flush=True)
        F+=[F[-1]*0]*(len(F)%2) if len(F)>1 else []; cv2.imwrite(F0+f'c{os.environ.get("TAG","")}.jpg',np.vstack([np.hstack(F[i:i+2]) for i in range(0,len(F),2)]) if len(F)>1 else F[0],[1,90])
    else:
        a,m=int(sys.argv[2]),int(sys.argv[3]); lo,hi=(int(sys.argv[4]),int(sys.argv[5])) if len(sys.argv)>5 else (240,tl.NF); os.makedirs(F0+'out',exist_ok=True); L=[n for n in range(lo,hi) if n%m==a or m==1]; L=[n for n in L if not os.path.exists(F0+f'out/{n:04d}.jpg') and ready(n)]; print(len(L),'frames ready to put together',flush=True)
        for n in L: t0=time.time(); o=F0+f'out/{n:04d}'; cv2.imwrite(o+'.t.jpg',frame(n),[cv2.IMWRITE_JPEG_QUALITY,97,cv2.IMWRITE_JPEG_SAMPLING_FACTOR,cv2.IMWRITE_JPEG_SAMPLING_FACTOR_444]); os.replace(o+'.t.jpg',o+'.jpg'); print('frame',n,round(time.time()-t0,1),flush=True)
