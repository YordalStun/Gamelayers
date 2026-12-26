# The whole first setup on one clock, 30 pictures a second.    python tl.py -> poses.npy (where the camera is in every frame)
# 0-8 welcome (done) | benchmark | results | folders | space | start with PC | crew | hut: invite, name, by the fire | main screen.   Frames from 3000 on: the "Not now" ending
import math,numpy as np,os
F0=os.path.dirname(os.path.abspath(__file__))+'/'; H0=F0+'../hut/'; FPS=30; P0=8.0; OFF=39.2      # OFF: where film2's clock starts
ease=lambda x:(lambda q:q*q*q*(q*(6*q-15)+10))(min(1.,max(0.,x)))
IDX=[0,66,132,198,264,322,380,589,625]; Q=np.load(H0+'walk2.npy'); U=[float(Q[i,5]) for i in IDX]
LEG=[(8.0,11.3,0,1),(18.5,21.5,1,2),(25.7,28.7,2,3),(32.3,35.3,3,4),(OFF+1.3,OFF+4.3,4,5),(OFF+8.0,OFF+10.8,5,6),(OFF+16.05,OFF+22.9,6,7),(OFF+34.2,OFF+36.9,7,8)]
DOOR=(OFF+15.1,OFF+16.05); MAIN=OFF+41.2; END=OFF+45.6; NF=int(round(END*FPS)); UP=(3.4,5.7); MAINNO=5.05; ENDNO=9.2; NOBASE=3000
def ez(i,x): return ease(x) if i else (ease(.13+.87*x)-ease(.13))/(1-ease(.13))*1. if x<1 else 1.      # the first one starts with the push through the logo
def where(t):
    u=U[0]
    for i,(a,b,j,k) in enumerate(LEG):
        if t>=a: u=U[j]+(U[k]-U[j])*ez(i,min(1.,(t-a)/(b-a)))
    return u
DQ=np.array([-4.35,-7.1,1.38,-3.,5.5])-Q[0,:5]      # start exactly where the welcome screen's camera stands
def pose(u): m=Q[:,5]<39 if u<39 else Q[:,5]>=39.9; x=min(1.,u/1.2); return np.r_[np.array([np.interp(u,Q[m,5],Q[m,k]) for k in range(5)])+DQ*(1-x*x*(3-2*x)),u]
upu=lambda t:40+2*ease((t-UP[0])/(UP[1]-UP[0]))
def door(t): return 104*(lambda q:q*q*(3-2*q))(min(1.,max(0.,(t-DOOR[0])/(DOOR[1]-DOOR[0]))))
if __name__=='__main__':
    A=np.zeros((NOBASE+int(ENDNO*FPS),7)); 
    for n in range(NF): A[n]=np.r_[pose(where(n/FPS)),door(n/FPS)]
    for n in range(int(ENDNO*FPS)): A[NOBASE+n]=np.r_[pose(upu(n/FPS)),0.]
    np.save(F0+'poses.npy',A); w=[n for a,b,_,_ in LEG for n in range(int(math.ceil(a*FPS-1e-6)),int(b*FPS+1e-6)+1)]+[NOBASE+n for n in range(int(UP[0]*FPS),int(MAINNO*FPS)+39)]
    d=[n for n in range(int(DOOR[0]*FPS)+1,int(DOOR[1]*FPS)+1)]; np.save(F0+'walkframes.npy',w); np.save(F0+'doorframes.npy',d); print('film',END,'s',NF,'frames, moving',len(w),'door',len(d)); v=np.abs(np.diff([where(n/FPS) for n in range(NF)]))*30; print('fastest m/s per leg',[round(float(v[int(a*30):int(b*30)].max()),2) for a,b,_,_ in LEG])
