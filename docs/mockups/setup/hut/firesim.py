# a small real flame: hot gas rising, swirling and burning out. 0.96 m wide, 1.2 m high -> flame.npy (frames, h, w), 10 s that repeat, flick.npy
import numpy as np,numba as nb,math,sys
NX,NY=192,240; DX=.005; DT=1/90; SUB=3; N=300; PRE=60; XF=30
@nb.njit(fastmath=True)
def bil(a,x,y):
    h,w=a.shape; x=min(max(x,0.),w-1.001); y=min(max(y,0.),h-1.001); i=int(x); j=int(y); u=x-i; v=y-j; return (a[j,i]*(1-u)+a[j,i+1]*u)*(1-v)+(a[j+1,i]*(1-u)+a[j+1,i+1]*u)*v
@nb.njit(fastmath=True)
def adv(a,U,V,s):
    h,w=a.shape; o=np.empty_like(a); 
    for j in range(h):
        for i in range(w): x=i-U[j,i]*s*.5; y=j-V[j,i]*s*.5; o[j,i]=bil(a,i-bil(U,x,y)*s,j-bil(V,x,y)*s)
    return o
@nb.njit(fastmath=True)
def mac(a,U,V,s):      # keeps thin tongues sharp
    f=adv(a,U,V,s); b=adv(f,U,V,-s); h,w=a.shape
    for j in range(1,h-1):
        for i in range(1,w-1):
            v=f[j,i]+.5*(a[j,i]-b[j,i]); x=int(min(max(i-U[j,i]*s,0),w-2)); y=int(min(max(j-V[j,i]*s,0),h-2)); q=(a[y,x],a[y,x+1],a[y+1,x],a[y+1,x+1]); b[j,i]=min(max(v,min(q)),max(q))
    b[0]=f[0]; b[-1]=f[-1]; b[:,0]=f[:,0]; b[:,-1]=f[:,-1]; return b
@nb.njit(fastmath=True)
def step(U,V,T,F,src,wall,s,dt,P):
    h,w=T.shape; U=adv(U,U,V,s); V=adv(V,U,V,s); T=mac(T,U,V,s); F=mac(F,U,V,s); C=np.zeros_like(T)
    for j in range(h):
        for i in range(w):
            F[j,i]=max(F[j,i]*(1-2.4*dt),src[j,i]); b=F[j,i]*3.2*dt; F[j,i]-=b*.55; T[j,i]=max(T[j,i]+b*5.5+src[j,i]*2.2*dt-(3.1*T[j,i]+1.8*T[j,i]**3+(9.*T[j,i] if j>118 else 0.))*dt,0.); V[j,i]+=(8.2*T[j,i]+.55*math.exp(-((i-w*.5)/(w*.26))**2))*dt; V[j,i]*=1-.9*dt; U[j,i]*=1-2.2*dt
    for j in range(1,h-1):
        for i in range(1,w-1): C[j,i]=(V[j,i+1]-V[j,i-1]-U[j+1,i]+U[j-1,i])*.5
    for j in range(2,h-2):      # little swirls stay alive
        for i in range(2,w-2):
            gx=(abs(C[j,i+1])-abs(C[j,i-1]))*.5; gy=(abs(C[j+1,i])-abs(C[j-1,i]))*.5; l=math.sqrt(gx*gx+gy*gy)+1e-5; U[j,i]+=.13*gy/l*C[j,i]; V[j,i]-=.13*gx/l*C[j,i]
    for j in range(h):
        for i in range(w):
            if wall[j,i]: U[j,i]=0; V[j,i]=max(V[j,i],0) if j<30 else 0
    D=np.zeros_like(T)
    for j in range(1,h-1):
        for i in range(1,w-1): D[j,i]=.5*(U[j,i+1]-U[j,i-1]+V[j+1,i]-V[j-1,i])-.012*src[j,i]
    for k in range(46):
        for j in range(1,h-1):
            for i in range(1+(j+k)%2,w-1,2): P[j,i]+=1.65*((P[j,i+1]+P[j,i-1]+P[j+1,i]+P[j-1,i]-D[j,i])*.25-P[j,i])
        P[-1]=0; P[0]=P[1]; P[:,0]=0; P[:,-1]=0
    for j in range(1,h-1):
        for i in range(1,w-1): U[j,i]-=.5*(P[j,i+1]-P[j,i-1]); V[j,i]-=.5*(P[j+1,i]-P[j-1,i])
    return U,V,T,F
g=np.random.default_rng(8); U=np.zeros((NY,NX)); V=U*0; T=U*0; F=U*0; P=U*0; wall=np.zeros((NY,NX),bool); xx=(np.arange(NX)+.5)/NX*.96-.48; yy=(np.arange(NY)+.5)*DX; o=[]; ph=g.random((14,3))*6.28; fr=g.uniform(.5,3.4,14); kx=g.uniform(4,26,14); t=0.
for n in range((PRE+N+XF)):
    for _ in range(SUB):
        t+=DT; m=sum(np.sin(kx[i]*xx+fr[i]*6.28*t*.55+ph[i,0])*np.sin(fr[i]*2.2*t+ph[i,1]) for i in range(14))/3.2; e=.8*np.clip(1-(np.abs(xx+.02*math.sin(t*1.3))/.29)**4,0,1)*np.clip(.55+.62*m,0,1.5); top=.055+.05*np.exp(-((xx+.05)/.12)**2)+.035*np.exp(-((xx-.13)/.06)**2); src=e[None]*np.exp(-((yy[:,None]-top[None])/.016)**2); U,V,T,F=step(U,V,T,F,src,wall,DT/DX if 0 else 1.,DT,P) if 0 else step(U,V,T,F,src,wall,DT/DX,DT,P)
    if n>=PRE: o.append(np.maximum(T,0).astype(np.float32))
o=np.stack(o); 
for i in range(XF): w=(i+1)/(XF+1); o[i]=o[i]*w+o[N+i]*(1-w)
o=o[:N]; f=o.sum((1,2)); f/=f.mean(); f=np.convolve(np.r_[f[-3:],f,f[:3]],np.ones(3)/3,'same')[3:-3]; np.save('flame.npy',o.astype(np.float16)); np.save('flick.npy',f); print('peak',o.max().round(2),'flicker',f.std().round(3),f.min().round(2),f.max().round(2)); col=np.where(o.max((0,2))>.25)[0]; print('tallest',col.max()*DX)
