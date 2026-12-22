# the way through the forest: from the start screen, forward between the trees, out into the clearing -> walk.npy (x,y,z,yaw,pitch along the way)
import numpy as np,heapq,sys; from scipy.ndimage import distance_transform_edt as edt, gaussian_filter as gf; from scipy.interpolate import CubicSpline as CS
X0,Y0,S=-14,-11,10; G=np.load('occ.npy'); G=gf((G>0).astype(float),.6)>.35; CLR=(2.0,15.6)            # middle of the clearing
yy,xx=np.mgrid[0:310,0:280]; r=np.hypot((xx/S+X0-2.3)/5.6,(yy/S+Y0-15.6)/7.0); G[r<1]=False                                  # small plants there are taken away
d=edt(~G)/S; cost=1+6*np.exp(-d/.22)+60*(d<.25)
def grid(p): return int(round((p[1]-Y0)*S)),int(round((p[0]-X0)*S))
def route(a,b):
    a,b=grid(a),grid(b); D={a:0}; P={}; q=[(0,a)]
    while q:
        c,n=heapq.heappop(q)
        if n==b: break
        if c>D[n]+1e-9: continue
        for i,j in((1,0),(0,1),(0,-1),(1,1),(1,-1),(-1,0),(-1,1),(-1,-1),(2,1),(2,-1),(1,2),(1,-2)):
            m=(n[0]+i,n[1]+j)
            if 0<=m[0]<310 and 0<=m[1]<280:
                e=c+np.hypot(i,j)*cost[m]
                if e<D.get(m,1e9): D[m]=e; P[m]=n; heapq.heappush(q,(e,m))
    o=[b]
    while o[-1]!=a: o.append(P[o[-1]])
    o=np.array(o[::-1],float); return np.c_[o[:,1]/S+X0,o[:,0]/S+Y0]
A=(-4.35,-7.1); w=route(A,(1.0,10.6)); s=np.r_[0,np.cumsum(np.hypot(*np.diff(w,axis=0).T))]; n=int(s[-1]/.05); u=np.linspace(0,s[-1],n)
P=np.c_[np.interp(u,s,w[:,0]),np.interp(u,s,w[:,1])]; k=np.array([-3.]); 
Q=np.r_[np.repeat(P[:1],60,0),P,P[-1:]+np.arange(1,61)[:,None]*(P[-1]-P[-20])/19]; Q=np.c_[gf(Q[:,0],14),gf(Q[:,1],14)][60:-60]; Q[0]=A      # rounded corners
def hgt(x,y):
    px=.9*np.sin(y*.16+.4)+.05*y-.1; dd=np.abs(x-px); h=.22*np.sin(x*.31+1)*np.cos(y*.27)+.10*np.sin(x*.9+y*.6)+.05*np.sin(x*2.1-y*1.7); b=np.clip((dd-.7)/3.2,0,1); b=b*b*(3-2*b); return h*(.25+.75*b)+.42*b+.05*np.clip(np.abs(x)-7,0,30)
g=np.array([hgt(*q) for q in Q]); z=gf(g,20)+1.42; z=z+(1.38-z[0])*np.exp(-u/2.5); L=30      # look about 1.5 m ahead, so the view turns before the feet do
ah=np.r_[Q,Q[-1:]+np.arange(1,61)[:,None]*(Q[-1]-Q[-12])/11]; v=ah[L:L+n]-Q; yaw=np.degrees(np.arctan2(v[:,0],v[:,1])); yaw=gf(yaw,16); yaw=yaw+(-3-yaw[0])*np.exp(-(u/1.6)**2)
end=np.clip((u-u[-1]+4.5)/4.5,0,1); end=end*end*(3-2*end); ty=np.degrees(np.arctan2(CLR[0]-Q[:,0],CLR[1]-Q[:,1])); yaw=yaw*(1-end)+ty*end; pit=5.5-2.5*np.clip(u/3,0,1)+3.0*end
np.save('walk.npy',np.c_[Q,z,yaw,pit,u]); dq=d[((Q[:,1]-Y0)*S).astype(int),((Q[:,0]-X0)*S).astype(int)]
print('length',round(u[-1],1),'m, closest leaf',round(dq.min(),2),'at',round(u[dq.argmin()],1),'yaw',round(yaw.min()),round(yaw.max()),'fastest turn deg/m',round(np.abs(np.diff(yaw)).max()/.05)); print([(round(float(u[i]),1),*[round(float(v),1) for v in (*Q[i],yaw[i])],round(float(dq[i]),2)) for i in range(0,n,n//14)])
import cv2; I=cv2.imread('map.png'); M=lambda x,y:(int((x+13)*38),int((18-y)*38)); I[np.where(cv2.resize(np.uint8(G),None,fx=3.8,fy=3.8,interpolation=0)[::-1][:, 38:][:1064,:912]*0>0)]=0
for y,x in np.argwhere(G):
    a,b=M(x/S+X0,y/S+Y0); cv2.circle(I,(a,b),2,(90,160,60),-1)
for i in range(0,n-1,4): cv2.line(I,M(*Q[i]),M(*Q[min(n-1,i+4)]),(60,60,255),3)
for i in range(0,n,40): t=np.radians(yaw[i]); cv2.arrowedLine(I,M(*Q[i]),M(Q[i,0]+.9*np.sin(t),Q[i,1]+.9*np.cos(t)),(0,255,255),1)
cv2.circle(I,M(*CLR),int(5.6*38),(255,200,0),2); cv2.imwrite('map2.png',I)
