# the creatures, bubbles and vent smoke, drawn into the water at their real distance; everything repeats every LP seconds
import numpy as np,cv2,math,glob,spots,water as A
LP=10.; W2=2*np.pi/LP
def lin(p): a=cv2.imread(p,-1)[...,[2,1,0,3]].astype(np.float32)/65535; a[...,:3]=a[...,:3]**2.2*a[...,3:]; return a
S={k:[lin(p) for p in sorted(glob.glob(f'sp/{k}/*.png'))] for k in('tang','shoal','jelly')}
MIP={k:[[cv2.resize(a,None,fx=.5**m,fy=.5**m,interpolation=cv2.INTER_AREA) if m else a for m in range(5)] for a in v] for k,v in S.items()}
def draw(x,D,a,k,q,kind,phase,P,size,flip=False,rot=0.,gain=1.,own=0.,alpha=1.):
    h,w=D.shape; p,r,U,f,L=A.view(q,w,h); d=np.asarray(P,np.float32)-p; z=float(d@f)
    if z<.35: return
    cx=w/2+float(d@r)/z*L; cy=h/2-float(d@U)/z*L; n=len(S[kind]); im=S[kind][int(phase*n)%n]; px=size/z*L; m=int(np.clip(math.floor(math.log2(max(1,im.shape[1]/max(px,1)))),0,4)); im=MIP[kind][int(phase*n)%n][m]; sc=px/im.shape[1]; R=int(px*im.shape[0]/im.shape[1]*.6+px*.6)+2; x0,x1,y0,y1=int(cx)-R,int(cx)+R,int(cy)-R,int(cy)+R; X0,X1,Y0,Y1=max(x0,0),min(x1,w),max(y0,0),min(y1,h)
    if X1<=X0 or Y1<=Y0 or px<1.2: return
    c,s=math.cos(rot)*sc,math.sin(rot)*sc; fl=-1 if flip else 1; H,Wd=im.shape[:2]; M=np.array([[c*fl,-s,cx-X0-(c*fl*Wd/2-s*H/2)],[s*fl,c,cy-Y0-(s*fl*Wd/2+c*H/2)]],np.float32); l=cv2.warpAffine(im,M,(X1-X0,Y1-Y0),flags=cv2.INTER_LINEAR); vis=(D[Y0:Y1,X0:X1]>z)[...,None]*alpha; T=np.exp(-z*np.array(A.W[k]['k'],np.float32)); bg=a[Y0:Y1,X0:X1]; o=x[Y0:Y1,X0:X1]; al=l[...,3:]*vis; o[:]=o*(1-al)+(l[...,:3]*vis)*T*gain+bg*al*(1-T)*(1-own)
G=np.random.default_rng(6); N=150; O=np.clip(G.normal(size=(N,3)),-2.2,2.2); PH=G.uniform(0,1,(N,4))
def shoal(x,D,a,k,q,t,n,path,spread,size,gain,kind='shoal',turns=1,off=0.):     # path(s) with s going round 0..1 once per loop
    L=[]
    for i in range(n):
        s=(t/LP*turns+off-PH[i,0]*.10)%1; c,c2=np.array(path(s)),np.array(path((s+.004)%1)); w=O[i]*spread; w=w+np.array([math.sin(W2*t*2+6.28*PH[i,1]),math.sin(W2*t+6.28*PH[i,2]),math.sin(W2*t*2+6.28*PH[i,3])])*.10*np.array(spread); L.append((c+w,c2-c,i))
    p,r,U,f,_=A.view(q,16,9)
    for P,v,i in sorted(L,key=lambda o:-o[0][1]):
        h=float(v@r); draw(x,D,a,k,q,kind,(t*2.6*(.8+.4*PH[i,1])+PH[i,2]),P,size*(.8+.4*PH[i,3]),h>0,-math.atan2(float(v@U),abs(h)+1e-6)*(1 if h>0 else -1)*.6,gain)
def jelly(x,D,a,k,q,t,L,gain,own):
    for (X,Y,Z,s,ph) in sorted(L,key=lambda o:-o[1]): u=t/LP; draw(x,D,a,k,q,'jelly',(4*u+ph)%1,(q[0]+X+.25*math.sin(2*np.pi*(u+ph)),Y,Z+.22*math.sin(2*np.pi*(u+ph*1.7))+.05*math.sin(2*np.pi*(4*u+ph)-1),),s,False,.16*math.sin(2*np.pi*(u+ph)+.6),gain,own,.9)
TOP=np.load('tops.npy'); _n=np.random.default_rng(9)
def noise(s): a=cv2.GaussianBlur(np.tile(_n.normal(size=(256,256)),(3,3)),(0,0),s)[256:512,256:512]; return (a/a.std()).astype(np.float32)
N1,N2=noise(16),noise(6); smp=lambda n,x,y:cv2.remap(n,(x%256).astype(np.float32),(y%256).astype(np.float32),cv2.INTER_LINEAR,borderMode=cv2.BORDER_WRAP)
def smoke(x,D,a,q,t):      # what pours out of a deep vent: dark, billowing, lit from below
    h,w=D.shape; p,r,U,f,L=A.view(q,w,h); jj,ii=np.mgrid[0:h,0:w].astype(np.float32)
    for n,(X,Y,Z,H) in enumerate(TOP[[3,2,1,0]]):
        d=np.array([X,Y,Z])-p; z=d@f; cx=w/2+d@r/z*L; cy=h/2-d@U/z*L; u=L/z; v=(cy-jj)/u; hh=1.5+H; v1=np.clip(v/hh,0,1); sw=.10*np.sin(v*2.2-2*np.pi*t/LP*2+n)*v1+.22*v1*v1; W_=.055+.21*v1**.8; e=(ii-cx)/u-sw; s=round(LP*.34)*256/LP*t; e=e+.10*v1**.6*smp(N1,ii/u*190+n*60,jj/u*190+s)
        b=np.clip(1-np.abs(e)/W_,0,1); b=np.where(v>-.02,b,0)*np.clip(1.05+.42*smp(N2,ii/u*150+n*90,jj/u*150+s*1.0),0,2)*(1-v1)**1.1; al=np.clip(1-np.exp(-b*2.6),0,.93)*(D>z-.15); al=cv2.GaussianBlur(al.astype(np.float32),(0,0),1.2*h/720)[...,None]
        g=np.exp(-np.maximum(v,0)*3.1)*(.75+.35*smp(N2,ii/u*150+n*90+20,jj/u*150+s)); c=np.stack([.95*g+.020,.24*g+.022,.045*g+.030],-1); x=x*(1-al)+np.maximum(c,.004)*al
    return x
SPK=_n.uniform(size=(60,5))
def sparks(x,D,q,t):       # hot specks carried up by the warm water
    h,w=D.shape; p,r,U,f,L=A.view(q,w,h); B=np.zeros((h,w),np.float32)
    for a in SPK:
        s=(t/LP*(2+int(a[0]*3))+a[1])%1; T=TOP[int(a[2]*3.99)]; d=np.array([T[0]+(a[3]-.5)*.2+.30*s*math.sin(a[4]*6+s*6),T[1],T[2]+1.9*s])-p; z=d@f; cv2.circle(B,(int((w/2+d@r/z*L)*16),int((h/2-d@U/z*L)*16)),int(16*(1.5-.7*s)*h/720),float((1-s)**.7*(.5+.5*math.sin(2*np.pi*(9*t/LP+a[4]))**2)),-1,cv2.LINE_AA,4)
    return x+(B+.8*cv2.GaussianBlur(B,(0,0),3.*h/720))[...,None]*np.array([1.5,.50,.10])
def bubbles(x,D,q,t,L_,n=14,seed=1):      # strings of small bubbles from the seabed
    g=np.random.default_rng(seed); h,w=D.shape; p,r,U,f,L=A.view(q,w,h); B=np.zeros((h,w),np.float32)
    for (X,Y,Z,H) in L_:
        for i in range(n):
            a=g.uniform(size=3); s=(t/LP*2+i/n+a[0]*.05)%1; d=np.array([q[0]+X+.10*math.sin(s*14+a[1]*6)*s,Y,Z+H*s])-p; z=d@f; ra=(.006+.016*a[2]**2)*(1+s)/z*L; c=(w/2+d@r/z*L,h/2-d@U/z*L)
            if 0<c[0]<w-1 and 0<c[1]<h-1 and D[int(c[1]),int(c[0])]>z: k=min(1,s*8)*min(1,(1-s)*5)*math.exp(-z*.10); cv2.circle(B,(int(c[0]*16),int(c[1]*16)),int(max(.6,ra)*16),float(.26*k),max(1,int(ra*.45)),cv2.LINE_AA,4); cv2.circle(B,(int((c[0]-ra*.35)*16),int((c[1]-ra*.35)*16)),int(max(.4,ra*.22)*16),float(.7*k),-1,cv2.LINE_AA,4)
    return x+cv2.GaussianBlur(B,(0,0),.75*h/720)[...,None]*np.array([.50,.80,.85])
loop=lambda x0,x1,y,z,dz=0.:(lambda s:(x0+(x1-x0)*s,y,z+dz*math.sin(2*np.pi*s)))
def life(k,q,t):
    X=float(spots.P[k][0])
    def go(x,D,a):
        x=x.astype(np.float32)
        if k=='lib': shoal(x,D,a,k,q,t,70,loop(X+11,X-11,10.5,2.7,.4),(1.6,1.,.42),.42,1.1); shoal(x,D,a,k,q,t,7,loop(X-6.5,X+6.5,5.2,.75,.15),(.9,.5,.16),.30,1.1,'tang',off=.35)
        if k=='game': shoal(x,D,a,k,q,t,60,loop(X-12,X+12,11.,3.,.5),(1.5,1.,.45),.40,1.); shoal(x,D,a,k,q,t,16,loop(X+6.,X-6.,5.0,1.75,.25),(1.1,.6,.28),.30,1.15,'tang',off=.55); shoal(x,D,a,k,q,t,5,loop(X-4.,X+4.,3.3,1.1,.1),(.5,.3,.12),.24,1.2,'tang',off=.1); x=bubbles(x,D,q,t,((1.35,5.,.3,3.2),(-2.,6.5,.4,3.5)))
        if k=='match': shoal(x,D,a,k,q,t,26,loop(X-13,X+13,12.,3.6,.4),(1.6,.8,.5),.42,.55); jelly(x,D,a,k,q,t,((-2.6,7.5,3.0,.8,.2),),.30,.3)
        if k=='crew': x=smoke(x,D,a,q,t); x=sparks(x,D,q,t).astype(np.float32); jelly(x,D,a,k,q,t,((2.3,6.2,2.05,.62,.1),(1.05,9.5,3.1,.8,.45),(3.7,9.,2.9,.7,.75),(-3.6,10.,3.6,.8,.3)),.42,.8)
        if k=='set': jelly(x,D,a,k,q,t,((1.15,3.6,1.35,.66,.0),(-1.2,5.2,2.5,.7,.35),(2.8,6.2,2.9,.8,.6),(.3,8.5,3.5,.9,.8),(-3.,9.5,3.4,.9,.15),(4.9,10.5,3.4,1.,.5),(-.4,12.5,4.7,1.,.25)),.95,.15); shoal(x,D,a,k,q,t,40,loop(X+13,X-13,13.,4.1,.4),(1.6,.8,.4),.40,1.)
        return x
    return go
def place(k,e,t,dq=(0,0,0,0,0)): q=spots.P[k]+np.array(dq,float); return A.water(k,e,q,t,LP,extra=life(k,q,t))
if __name__=='__main__':
    import sys,time; R=[]
    for k in 'lib game match crew set'.split():
        e=A.load(f'pv/{k}.exr'); t0=time.time(); y=A.grade(place(k,e,float(sys.argv[1])),A.W[k]['ex']); print(k,round(time.time()-t0,2)); R.append((y[...,::-1]*255).astype(np.uint8))
    R.append(R[0]*0); cv2.imwrite('look2.png',np.vstack([np.hstack(R[i:i+2]) for i in(0,2,4)]))
