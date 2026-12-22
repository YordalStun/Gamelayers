import sys,numpy as np,cv2,time; cv2.setNumThreads(1)
import water as A,life,ui
def crop(e): w=e['D'].shape[1]; h=e['D'].shape[0]; n=round(h*ui.W/ui.H); i=(w-n)//2; return A.fit({k:v[:,i:i+n] for k,v in e.items()},ui.W,ui.H)
E={}
def sea(k,t,d=None,dq=(0,0,0,0,0)):
    d=d or('pl' if __import__('os').path.exists(f'pl/{k}_a.exr') else 'pv')
    if (k,d) not in E: E[k,d]=crop(A.load(f'{d}/{k}'))
    return A.grade(life.place(k,E[k,d],t,dq),A.W[k]['ex'])[...,::-1].astype(np.float32)
if __name__=='__main__':
    R=[]
    for k in (sys.argv[2:] or 'lib game match crew set'.split()): t0=time.time(); f=sea(k,float(sys.argv[1])); print(k,round(time.time()-t0,2)); R.append(ui.bar(ui.full(k,f)))
    R+=[R[0]*0]*(len(R)%2); cv2.imwrite('t/look3.png',np.vstack([np.hstack(R[i:i+2]) for i in range(0,len(R),2)]))
