# page changes at other window sizes, and while the window is being dragged.  demo.py list | wide <p>/<n> | run <p>/<n> | sheet
import sys,os,math; sys.path[:0]=['rsz','.']
import numpy as np,cv2,rig,ui,moves
FPS=30; ss=ui.ss; e=lambda t:float(ss(t,0,1))
# scene: length, size from, size to, drag starts, drag ends, (change, back?, starts), caption
Z=[(2.35,(900,620),(900,620),0,0,('lib_set',False,.45),'Smallest size'),(2.35,(1440,780),(1440,780),0,0,('lib_game',False,.45),'Wide window'),(2.5,(1920,1080),(1920,1080),0,0,('game_set',False,.55),'Full screen'),
 (3.2,(1300,800),(900,890),.55,2.5,('lib_set',True,.75),'Dragged narrower and taller during the change'),(3.2,(900,620),(1500,860),.45,2.4,('lib_game',True,.75),'Dragged bigger during the change')]
def scene(i):
    t=i/FPS
    for z in Z:
        if t<z[0]: return t,z,i/FPS
        t-=z[0]
def geo(t,z): k=e((t-z[3])/(z[4]-z[3])) if z[4] else 0; w,h=[int(round((a+(b-a)*k)/2)*2) for a,b in zip(z[1],z[2])]; return w,h
N=int(sum(z[0] for z in Z)*FPS+.5)
def info(i):
    t,z,T=scene(min(i,N-1)); n,back,st=z[5]; w,h=geo(t,z); a,b=n.split('_')[::-1 if back else 1]; d=moves.MV[n][2 if back else 1]; return t,z,T,w,h,a,b,n,back,(t-st)/d
def wide(k,T,_c={}):
    x=T*15; i=int(x); f=x-i
    def g(j):
        if (k,j) not in _c:
            if len(_c)>6: _c.pop(next(iter(_c)))
            _c[k,j]=cv2.imread(f'rsz/wide/{k}_{j:03d}.jpg').astype(np.float32)/255
        return _c[k,j]
    return g(i)*(1-f)+g(i+1)*f if f>.01 else g(i)
def frame(i):
    t,z,T,w,h,a,b,n,back,k=info(i); ch=h-31; rig.size(w,ch)
    for p in(a,b): rig.WIDE[p]=lambda T,p=p:wide(p,T)
    o=rig.rest(a,T) if k<=0 else rig.rest(b,T) if k>=1 else rig.at(n,k,T,back)[0]; o=(np.clip(o,0,1)*255+.5).astype(np.uint8)
    tb=np.empty((31,w,3),np.uint8); tb[:]=ui.TB[15,500]; tb[:,:400]=ui.TB[:,:400]; tb[:,-140:]=ui.TB[:,-140:]; o=np.vstack([tb,o]); g=np.linspace(0,1,1080)[:,None,None]; D=np.broadcast_to(np.array([46,38,32])*(1-g)+np.array([27,22,18])*g,(1080,1920,3)).astype(np.uint8).copy(); y=0 if h>=1080 else 50; x=(1920-max(z[1][0],z[2][0]))//2; D[y:y+h,x:x+w]=o
    c=cv2.imread(f'rsz/cap/{Z.index(z)}.png',-1).astype(np.float32); m=c[...,3:]/255; y0=1080-c.shape[0]; D[y0:]=(D[y0:]*(1-m)+c[...,:3]*m).astype(np.uint8)
    if z[4] and z[3]-.2<t<z[4]+.3:      # the mouse holding the corner
        P=np.array([[-13,-13],[-3,-13],[-6.5,-9.5],[9.5,6.5],[13,3],[13,13],[3,13],[6.5,9.5],[-9.5,-6.5],[-13,-3]],np.float32)*1.15+[x+w,y+h]; q=(P*16).astype(np.int32); cv2.fillPoly(D,[q],(255,255,255),cv2.LINE_AA,4); cv2.polylines(D,[q],True,(20,20,20),1,cv2.LINE_AA,4)
    return D
if __name__=='__main__':
    m=sys.argv[1]
    if m=='list': print('\n'.join(sorted({f'{p} {q[3]} {q[4]-31}' for q in map(info,range(N)) for p in(q[5],q[6])})))
    if m=='wide':
        import water as A,life; p,q=map(int,sys.argv[2].split('/')); L=sorted({(k,j) for x in map(info,range(N)) for k in((x[5],) if x[9]<=0 else (x[6],) if x[9]>=1 else (x[5],x[6])) for j in(int(x[2]*15),int(x[2]*15)+1,int(x[2]*15)+2)})[p::q]; E={}
        for k,j in L:
            f=f'rsz/wide/{k}_{j:03d}.jpg'
            if os.path.exists(f): continue
            if k not in E: E.clear(); E[k]=A.load(f'pl/{k}')
            cv2.imwrite(f,np.clip(A.grade(life.place(k,E[k],j/15,(0,)*5),A.W[k]['ex'])[...,::-1]*255+.5,0,255).astype(np.uint8),[1,95])
    if m=='run':
        p,q=map(int,sys.argv[2].split('/'))
        for i in range(p,N,q): os.path.exists(f'rsz/fr/{i:04d}.jpg') or cv2.imwrite(f'rsz/fr/{i:04d}.jpg',frame(i),[1,95])
    if m=='sheet': cv2.imwrite('t/demo.png',np.vstack([np.hstack([cv2.resize(frame(int(float(t)*FPS)),(640,360),interpolation=cv2.INTER_AREA) for t in sys.argv[2+j:5+j]]) for j in range(0,len(sys.argv)-2,3)]))
