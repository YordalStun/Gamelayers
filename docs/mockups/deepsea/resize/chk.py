import sys; sys.path[:0]=['rsz','.']
import numpy as np,rig,moves,water as A,life
from multiprocessing import get_context
SZ=((1028,749),(900,589),(1440,749),(1920,1049),(900,859))
W={k:A.grade(life.place(k,A.load(f'pv/{k}'),2.,(0,)*5),A.W[k]['ex'])[...,::-1].astype(np.float32) for k in 'lib game match crew set'.split()}
for k in W: rig.WIDE[k]=lambda T,k=k:W[k]
from math import exp
SW={k:(lambda k_,v=v:k_>v) for k,v in dict(lib_set=.52,lib_game=.52,game_match=.47,game_crew=.58,match_crew=.5,crew_match=.5,game_set=.49,match_set=.6,crew_set=.5,lib_crew=.5).items()}
def one(a):
    n,back,z=a; rig.size(*z); p,q=n.split('_')[::-1 if back else 1]; d=moves.MV[n][2 if back else 1]; N=round(d*60); T=2.; D=lambda x,y:float(np.abs(x[76:]-y[76:]).mean()*255); g=lambda i:rig.at(n,min(1,i/N),T+i/60,back)[0]
    hi=next(i for i in range(N+1) if SW[n](i/N)); lo=hi-1
    s=[g(i) for i in(lo-1,lo,hi,hi+1)]; return n,back,z,D(rig.rest(p,T),g(0)),D(s[1],s[2])-max(D(s[0],s[1]),D(s[2],s[3])),D(g(N),rig.rest(q,T+d))
if __name__=='__main__':
    J=[(n,b,z) for z in SZ[1:] for n in (sys.argv[1:] or moves.MV) for b in((False,True) if moves.MV[n][2] else (False,))]; bad=0
    with get_context('fork').Pool(2) as P:
        for r in P.imap_unordered(one,J,chunksize=1): x=r[3:]; f=max(x)>4; bad+=f; print(f'{r[0]+(" back" if r[1] else ""):16s} {r[2][0]}x{r[2][1]+31}  start {x[0]:.1f}  swap {x[1]:.1f}  end {x[2]:.1f}  {"SNAP" if f else "ok"}',flush=True)
    print('FINISHED',len(J),'checked,',bad,'snap',flush=True)
