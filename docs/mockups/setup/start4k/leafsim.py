# leafsim.py: how every single leaf moves. The logo's pieces push the air; each leaf hangs on its own stem like a small spring, with its own weight and timing. -> leafmove.npz (angles for every video frame)
import sys,numpy as np,time; sys.argv=['x','none']; exec(open('open.py').read().split("if __name__=='__main__':")[0].split("# ---- the leaves:")[0].replace("os.path.abspath(__file__)","'/tmp/claude-0/s/624187245415/scratchpad/setup/open.py'"))
Z=np.load(O+'leaves.npz'); names,mesh,MM=Z['names'],Z['mesh'],Z['M']; g=np.random.default_rng(8); FPSV,SUB,TE=30,5,8.6; dt=1/(FPSV*SUB); X=[];A=[];Sd=[];Nn=[];br=[];q=[]
for i,(m,M) in enumerate(zip(mesh,MM)):
    b,t,s=Z[f'{m}|base'],Z[f'{m}|tip'],Z[f'{m}|side']; R=M[:3,:3]/np.linalg.norm(M[:3,0]); X.append(b@M[:3,:3].T+M[:3,3]); a=(t-b); a/=np.linalg.norm(a,axis=1,keepdims=True); s=s-(s*a).sum(1,keepdims=True)*a; s/=np.linalg.norm(s,axis=1,keepdims=True)+1e-9; n=np.cross(s,a)
    A.append(a@R.T); Sd.append(s@R.T); Nn.append(n@R.T); br.append(np.full(len(b),i)); q.append(np.clip(b[:,0]/Z[f'{m}|v'][:,0].max(),0,1))
X,A,Sd,Nn,q=[np.concatenate(v).astype(np.float32) for v in (X,A,Sd,Nn,q)]; br=np.concatenate(br); n=len(X); NB=len(names); cntb=np.bincount(br,minlength=NB); print(n,'leaves on',NB,'branches')
U_=lambda lo,hi:g.uniform(lo,hi,n).astype(np.float32); w0=2*np.pi*U_(1.5,3.1); ze=U_(.11,.21); f1,f2=2*np.pi*U_(3.2,5.2),2*np.pi*U_(5.2,8.0); p1,p2,p3=U_(0,6.28),U_(0,6.28),U_(0,6.28); soft=U_(.6,1.4)
wb=2*np.pi*g.uniform(.75,1.25,NB).astype(np.float32); th=np.zeros((3,n),np.float32); dth=th.copy(); wind=np.zeros((n,3),np.float32); be=np.zeros((2,NB),np.float32); dbe=be.copy(); OUT_=[];OB=[]; k4=2*np.pi/4
Rb=np.array([M[:3,:3]/np.linalg.norm(M[:3,0]) for M in MM]); ml=g.integers(1,4,(3,n)); pb=g.uniform(0,6.28,(3,n)).astype(np.float32); pg=(X@np.array([.9,.6,.2],np.float32)); peak=0
for st in range(int(TE*FPSV)*SUB+1):
    t=st*dt
    if st%SUB==0:
        e=.55+.45*np.sin(k4*t-pg); bz=np.stack([.060*e*np.sin(k4*ml[0]*t+pb[0]),.095*e*np.sin(k4*(ml[1]+1)*t+pb[1]),.045*e*np.sin(k4*ml[2]*t+pb[2])]); OUT_.append((th+bz*soft).astype(np.float16)); OB.append(np.stack([be[0]+.006*np.sin(k4*t+pb[0][:NB]),be[1]+.005*np.sin(k4*t+pb[1][:NB])]).astype(np.float32))
    src=np.zeros_like(wind)
    for k in 'abc':
        if not LAY[k]['t0']<t<LAY[k]['t1']+.02: continue
        a0,a1=where(k,t-.008),where(k,t+.008); c0,c1=pos(*a0[:3]),pos(*a1[:3]); v=(c1-c0)/.016; sp=np.linalg.norm(v); d=X-(c0+c1)*.5; r_=np.linalg.norm(d,axis=1); inf=np.exp(-(r_/1.15)**2)+.10*np.exp(-r_/2.6); src+=inf[:,None]*(v/max(sp,1e-6)*min(sp,9.)*.75+d/(r_[:,None]+.15)*min(sp,9.)*.45)
    wind+=(src*7.-wind/.34)*dt; m=np.linalg.norm(wind,axis=1); lim=np.minimum(1,4.5/np.maximum(m,1e-6)); wind*=lim[:,None]; m*=lim; peak=max(peak,float(m.max()))
    fl=m*(np.sin(f1*t+p1)*.6+np.sin(f2*t+p2)*.4); G_=np.stack([np.tanh(.40*(wind*Nn).sum(1)+.16*fl)*1.05,np.tanh(.20*(wind*Sd).sum(1)+.26*m*np.sin(f1*1.23*t+p3))*.95,np.tanh(.30*(wind*Sd).sum(1)+.07*m*np.sin(f2*.8*t+p1))*.60])*soft
    dth+=(w0*w0*(G_-th)-2*ze*w0*dth)*dt; th+=dth*dt
    mw=np.stack([np.bincount(br,wind[:,j],NB)/cntb for j in range(3)],1); lw=np.einsum('bji,bj->bi',Rb,mw); T_=np.stack([np.tanh(lw[:,2]*.5)*.055,np.tanh(lw[:,1]*.5)*.055]); dbe+=(wb*wb*(T_-be)-2*.22*wb*dbe)*dt; be+=dbe*dt
A_=np.stack(OUT_); B_=np.stack(OB); np.savez(O+'leafmove.npz',a=A_,b=B_,q=q); dg=np.degrees(np.abs(A_[:,0].astype(np.float32)))
print('strongest wind m/s',round(peak,1)); print('time: typical / strong flap in degrees, branch dip')
for t in (.5,1.,1.4,1.7,2.,2.4,3.,4.,6.,8.): i=int(t*30); print(t,round(float(np.median(dg[i])),1),round(float(np.percentile(dg[i],98)),1),round(float(np.degrees(np.abs(B_[i]).max())),1))
