# every leaf on its own stem, for any frame: the same calm breeze as the welcome screen once the logo has settled; repeats every 4 seconds (120 frames)
import numpy as np
class Leaves:
    def __init__(L,s,file,which=None):
        Z=np.load(file); names=[str(n) for n in Z['names']]; mesh=[str(m) for m in Z['mesh']]; MM=Z['M']; I=range(len(names)) if which is None else [int(i) for i in Z[which]]; g=np.random.default_rng(8); NB=len(names); cnt=[len(Z[f'{m}|base']) for m in mesh]; n=sum(cnt); off=np.r_[0,np.cumsum(cnt)]; L.k4=2*np.pi/4
        L.ml=g.integers(1,4,(3,n)); L.pb=g.uniform(0,6.28,(3,n)).astype(np.float32); L.soft=g.uniform(.6,1.4,n).astype(np.float32); L.pB=g.uniform(0,6.28,(2,NB)); X=np.concatenate([Z[f'{m}|base']@M[:3,:3].T+M[:3,3] for m,M in zip(mesh,MM)]); L.pg=(X@np.array([.9,.6,.2])).astype(np.float32); L.J=[]; L.names=[names[i] for i in I]
        for i in I:
            mn=mesh[i]; o=s.objects[names[i]]; me=o.data.copy(); o.data=me; v=Z[f'{mn}|v'].astype(np.float32); lf=Z[f'{mn}|leaf']; b=Z[f'{mn}|base'].astype(np.float32); a=Z[f'{mn}|tip']-b; a/=np.linalg.norm(a,axis=1,keepdims=True); sd=Z[f'{mn}|side'].astype(np.float32); sd=sd-(sd*a).sum(1,keepdims=True)*a; sd/=np.linalg.norm(sd,axis=1,keepdims=True)+1e-9; q=np.clip(b[:,0]/v[:,0].max(),0,1); L.J.append((i,me,v,lf,b,a,sd,np.cross(sd,a),slice(off[i],off[i+1]),np.where(lf>=0,q[np.maximum(lf,0)],np.clip(v[:,0]/v[:,0].max(),0,1))))
    def pose(L,n):
        t=(n%120)/30; k=L.k4; e=.55+.45*np.sin(k*t-L.pg); an=(np.stack([.060*e*np.sin(k*L.ml[0]*t+L.pb[0]),.095*e*np.sin(k*(L.ml[1]+1)*t+L.pb[1]),.045*e*np.sin(k*L.ml[2]*t+L.pb[2])])*L.soft).astype(np.float32)
        def rot(ax,an): x,y,z=ax.T; c_,s_=np.cos(an),np.sin(an); q=1-c_; return np.stack([np.stack([q*x*x+c_,q*x*y-s_*z,q*x*z+s_*y],-1),np.stack([q*x*y+s_*z,q*y*y+c_,q*y*z-s_*x],-1),np.stack([q*x*z-s_*y,q*y*z+s_*x,q*z*z+c_],-1)],1).astype(np.float32)
        for i,me,v,lf,b,a,sd,nn,sl,w in L.J:
            th=an[:,sl]; R=rot(sd,th[0])@rot(a,th[1])@rot(nn,th[2]); g=lf>=0; u=v.copy(); l=lf[g]; u[g]=b[l]+np.einsum('nij,nj->ni',R[l],v[g]-b[l]); bv,bh=(.006*np.sin(k*t+L.pB[0][i]))*w,(.005*np.sin(k*t+L.pB[1][i]))*w; x,y,z=u.T; x1=x*np.cos(bh)-y*np.sin(bh); y1=x*np.sin(bh)+y*np.cos(bh); u=np.stack([x1*np.cos(bv)-z*np.sin(bv),y1,x1*np.sin(bv)+z*np.cos(bv)],1); me.vertices.foreach_set('co',u.astype(np.float32).ravel()); me.update()
