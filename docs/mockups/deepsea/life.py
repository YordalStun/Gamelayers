# the creatures, bubbles and vent smoke, drawn into the water at their real distance; everything repeats every LP seconds
import numpy as np,cv2,math,glob,spots,water as A
LP=10.; W2=2*np.pi/LP
def lin(p): a=cv2.imread(p,-1)[...,[2,1,0,3]].astype(np.float32)/65535; a[...,:3]=a[...,:3]**2.2*a[...,3:]; return a
S={k:[lin(p) for p in sorted(glob.glob(f'sp2/{k}/*.png'))] for k in('tang','chro','shoal','jelly')}
MIP={k:[[cv2.resize(a,None,fx=.5**m,fy=.5**m,interpolation=cv2.INTER_AREA) if m else a for m in range(5)] for a in v] for k,v in S.items()}
def draw(x,D,a,k,q,kind,phase,P,size,flip=False,rot=0.,gain=1.,own=0.,alpha=1.):
    h,w=D.shape; p,r,U,f,L=A.view(q,w,h); d=np.asarray(P,np.float32)-p; z=float(d@f)
    if z<.35: return
    cx=w/2+float(d@r)/z*L; cy=h/2-float(d@U)/z*L; n=len(S[kind]); im=S[kind][int(phase*n)%n]; px=size/z*L; m=int(np.clip(math.floor(math.log2(max(1,im.shape[1]/max(px,1)))),0,4)); im=MIP[kind][int(phase*n)%n][m]; sc=px/im.shape[1]; R=int(px*im.shape[0]/im.shape[1]*.6+px*.6)+2; x0,x1,y0,y1=int(cx)-R,int(cx)+R,int(cy)-R,int(cy)+R; X0,X1,Y0,Y1=max(x0,0),min(x1,w),max(y0,0),min(y1,h)
    if X1<=X0 or Y1<=Y0 or px<1.2: return
    c,s=math.cos(rot)*sc,math.sin(rot)*sc; fl=-1 if flip else 1; H,Wd=im.shape[:2]; M=np.array([[c*fl,-s,cx-X0-(c*fl*Wd/2-s*H/2)],[s*fl,c,cy-Y0-(s*fl*Wd/2+c*H/2)]],np.float32); l=cv2.warpAffine(im,M,(X1-X0,Y1-Y0),flags=cv2.INTER_LINEAR); vis=(D[Y0:Y1,X0:X1]>z)[...,None]*alpha; T=np.exp(-z*np.array(A.W[k]['k'],np.float32)); bg=a[Y0:Y1,X0:X1]; o=x[Y0:Y1,X0:X1]; al=l[...,3:]*vis; o[:]=o*(1-al)+(l[...,:3]*vis)*T*gain+bg*al*(1-T)*(1-own)
G=np.random.default_rng(6); N=260; O=np.clip(G.normal(size=(N,3)),-2.2,2.2); PH=G.uniform(0,1,(N,4))
def shoal(x,D,a,k,q,t,n,path,spread,size,gain,kind='shoal',turns=1,off=0.):     # path(s) with s going round 0..1 once per loop
    L=[]
    for i in range(n):
        s=(t/LP*turns+off-PH[i,0]*.10)%1; c,c2=np.array(path(s)),np.array(path((s+.004)%1)); w=O[i]*spread; w=w+np.array([math.sin(W2*t*2+6.28*PH[i,1]),math.sin(W2*t+6.28*PH[i,2]),math.sin(W2*t*2+6.28*PH[i,3])])*.10*np.array(spread); L.append((c+w,c2-c,i))
    p,r,U,f,_=A.view(q,16,9)
    for P,v,i in sorted(L,key=lambda o:-o[0][1]):
        h=float(v@r); draw(x,D,a,k,q,kind,(t*2.6*(.8+.4*PH[i,1])+PH[i,2]),P,size*(.8+.4*PH[i,3]),h>0,-math.atan2(float(v@U),abs(h)+1e-6)*(1 if h>0 else -1)*.6,gain)
H0=np.random.default_rng(12); HV=H0.normal(size=(200,3)); HP=H0.uniform(size=(200,6))
def hover(x,D,a,k,q,t,C,kind='tang',size=.115):      # reef fish hold their place over the coral, each darting about on its own small path
    p,r,U,f,_=A.view(q,16,9); L=[]; X=float(spots.P[k][0]); n0=0 if kind=='tang' else 90
    for c,(cx,cy,cz,sx,sy,sz,n) in enumerate(C):
        for i in range(n):
            u=(i+n0+c*37)%200; ph=HP[u]; w=W2*t; s1,s2=1+int(ph[0]*2),1+int(ph[1]*3); P=np.array([X+cx+HV[u,0]*sx*.6+.28*math.sin(s1*w+6.28*ph[2])+.07*math.sin(3*w+6.28*ph[3]),cy+HV[u,1]*sy*.6,cz+HV[u,2]*sz*.6+.09*math.sin(s2*w+6.28*ph[3])]); vx=.28*s1*math.cos(s1*w+6.28*ph[2])+.21*math.cos(3*w+6.28*ph[3])+.30*(1 if ph[4]>.35 else -1); L.append((P,vx,ph))
    for P,vx,ph in sorted(L,key=lambda o:-o[0][1]): turn=min(1.,abs(vx)/.16); draw(x,D,a,k,q,kind,(t*(2+int(ph[5]*2))*8/8+ph[1])%1,P,size*(.65+.5*ph[5])*(.45+.55*turn),vx>0,.10*math.sin(W2*t+6.28*ph[0]),1.)
def jelly(x,D,a,k,q,t,L,gain,own):
    for (X,Y,Z,s,ph) in sorted(L,key=lambda o:-o[1]): u=t/LP; draw(x,D,a,k,q,'jelly',(4*u+ph)%1,(q[0]+X+.25*math.sin(2*np.pi*(u+ph)),Y,Z+.22*math.sin(2*np.pi*(u+ph*1.7))+.05*math.sin(2*np.pi*(4*u+ph)-1),),s,False,.16*math.sin(2*np.pi*(u+ph)+.6),gain,own,.9)
TOP=np.load('tops.npy'); _n=np.random.default_rng(9)
def noise(s): a=cv2.GaussianBlur(np.tile(_n.normal(size=(256,256)),(3,3)),(0,0),s)[256:512,256:512]; return (a/a.std()).astype(np.float32)
N1,N2=noise(16),noise(6); smp=lambda n,x,y:cv2.remap(n,(x%256).astype(np.float32),(y%256).astype(np.float32),cv2.INTER_LINEAR,borderMode=cv2.BORDER_WRAP)
def smoke(x,D,a,q,t):      # what pours out of a deep vent: dark, billowing, lit from below
    h,w=D.shape; p,r,U,f,L=A.view(q,w,h); jj,ii=np.mgrid[0:h,0:w].astype(np.float32)
    for n,(X,Y,Z,H) in enumerate(TOP[[3,2,1,0]]):
        d=np.array([X,Y,Z])-p; z=d@f; cx=w/2+d@r/z*L; cy=h/2-d@U/z*L; u=L/z; v=(cy-jj)/u; hh=1.5+H; v1=np.clip(v/hh,0,1); sw=.10*np.sin(v*2.2-2*np.pi*t/LP*2+n)*v1+.22*v1*v1; W_=.055+.21*v1**.8; e=(ii-cx)/u-sw; s=round(LP*.34)*256/LP*t; e=e+.10*v1**.6*smp(N1,ii/u*190+n*60,jj/u*190+s)
        n1=smp(N2,ii/u*150+n*90,jj/u*150+s); n2=smp(N2,ii/u*330+n*40,jj/u*330+s*2); b=np.clip(1-np.abs(e)/W_,0,1); b=b*np.clip((v+.03)/.10,0,1)*np.clip(1.30+.26*n1+.26*n2,.25,2.4)*(1-v1)**.8; al=np.clip(1-np.exp(-b*4.2),0,.96)*(D>z-.25); al=cv2.GaussianBlur(al.astype(np.float32),(0,0),.9*h/720)[...,None]
        lit=np.clip(.45+.32*(smp(N2,ii/u*150+n*90-3,jj/u*150+s-3)-n1)+.20*n2-.35*np.clip((e)/W_,-1,1),0,1.4)      # light from the right picks out the billows
        g=np.exp(-np.maximum(v,0)*4.2)*np.clip(.6+.4*n1,0,2); c=np.stack([.030*lit+.42*g,.031*lit+.085*g,.033*lit+.012*g],-1)*np.exp(-v1*.6)[...,None]; x=x*(1-al)+np.maximum(c,.0008)*al
    return x
SPK=_n.uniform(size=(16,5))
def sparks(x,D,q,t):       # hot specks carried up by the warm water
    h,w=D.shape; p,r,U,f,L=A.view(q,w,h); B=np.zeros((h,w),np.float32)
    for a in SPK:
        s=(t/LP*(2+int(a[0]*3))+a[1])%1; T=TOP[int(a[2]*3.99)]; d=np.array([T[0]+(a[3]-.5)*.2+.30*s*math.sin(a[4]*6+s*6),T[1],T[2]+1.9*s])-p; z=d@f; cv2.circle(B,(int((w/2+d@r/z*L)*16),int((h/2-d@U/z*L)*16)),int(16*(1.5-.7*s)*h/720),float((1-s)**.7*(.5+.5*math.sin(2*np.pi*(9*t/LP+a[4]))**2)),-1,cv2.LINE_AA,4)
    return x+(B+.8*cv2.GaussianBlur(B,(0,0),3.*h/720))[...,None]*np.array([.75,.17,.03])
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
        if k=='lib': shoal(x,D,a,k,q,t,120,loop(X+12,X-12,9.5,2.5,.4),(1.7,1.1,.42),.21,1.); shoal(x,D,a,k,q,t,26,loop(X-7.,X+7.,6.4,.95,.15),(1.0,.6,.22),.12,1.,'chro',off=.35); hover(x,D,a,k,q,t,((-4.4,7.0,1.35,1.,.5,.42,26),(5.0,7.6,1.45,1.,.5,.42,22)))
        if k=='game': shoal(x,D,a,k,q,t,150,loop(X-12,X+12,11.,3.1,.5),(1.7,1.,.45),.20,1.); hover(x,D,a,k,q,t,((-2.6,5.6,1.55,1.3,.7,.42,46),(3.2,5.6,1.5,1.2,.7,.40,40),(.6,8.6,1.9,1.3,.8,.45,40))); hover(x,D,a,k,q,t,((-1.2,6.6,1.9,1.6,.9,.40,34),(4.6,7.6,2.3,1.4,.9,.45,30)),'chro',.105); bub=bubbles(x,D,q,t,((-2.,6.5,.4,3.5),),9); x=bub.astype(np.float32)
        if k=='match': shoal(x,D,a,k,q,t,110,loop(X-13,X+13,11.5,3.7,.4),(1.7,.9,.55),.24,.75); hover(x,D,a,k,q,t,((-1.4,6.6,1.2,1.2,.7,.3,14),),'chro',.11)
        if k=='crew': x=smoke(x,D,a,q,t); x=sparks(x,D,q,t).astype(np.float32); jelly(x,D,a,k,q,t,((4.3,10.5,3.9,.85,.1),),.10,.75)
        if k=='set': jelly(x,D,a,k,q,t,((1.35,4.4,1.75,.62,.0),(-.75,6.0,2.9,.66,.35),(2.35,7.2,3.5,.72,.6),(.35,9.5,3.3,.8,.8),(-2.2,10.5,4.6,.8,.15)),.80,.06); shoal(x,D,a,k,q,t,90,loop(X+13,X-13,12.,4.1,.4),(1.7,.9,.4),.20,1.)
        return x
    return go
def place(k,e,t,dq=(0,0,0,0,0)): q=spots.P[k]+np.array(dq,float); return A.water(k,e,q,t,LP,extra=life(k,q,t))
if __name__=='__main__':
    import sys,time; R=[]
    for k in (sys.argv[2:] or 'lib game match crew set'.split()):
        e=A.load(f'pv/{k}'); t0=time.time(); y=A.grade(place(k,e,float(sys.argv[1])),A.W[k]['ex']); print(k,round(time.time()-t0,2)); R.append((y[...,::-1]*255).astype(np.uint8))
    R+=[R[0]*0]*(len(R)%2); cv2.imwrite('t/look2.png',np.vstack([np.hstack(R[i:i+2]) for i in range(0,len(R),2)]))
