# mvcheck.py <folder> <theme> <out> <name>...: every move at five moments, and whether it begins and ends at the pages at rest
import cv2,numpy as np,os,sys,json,re
D,T,O=sys.argv[1:4]; R=[]; night=json.load(open(f'/home/user/Gamelayers/themes/{T}/theme.json'))['colours']['night']; N=np.array([int(night[i:i+2],16) for i in(5,3,1)])
for n in sys.argv[4:]:
    c=cv2.VideoCapture(f'{D}/{n}.mp4'); F=[]
    while True:
        ok,f=c.read()
        if not ok: break
        F.append(f)
    d=[float(np.abs(F[i][:900:3,::3].astype(int)-F[i-1][:900:3,::3]).mean()) for i in range(1,len(F))]; a,b=n.split('-'); s0=cv2.resize(cv2.imread(f'/home/user/Gamelayers/themes/{T}/{b}.jpg'),(400,225)); s=cv2.resize(cv2.resize(s0,(25,14),interpolation=cv2.INTER_AREA),(400,225)); g=np.interp(np.arange(225)/225,[0,.45,1],[.5,.58,.88])[:,None,None]; want=(s0*.55+s*.45)*(1-g)+N*g; end=cv2.resize(F[-1][:900],(400,225),interpolation=cv2.INTER_AREA)
    print(f'{n:18s}',len(F),'largest step %5.1f'%max(d),'end off by %.1f'%np.abs(end-want).mean(),'masks',[int(F[0][900:,:800].mean()),int(F[-1][900:,800:].mean())],round(os.path.getsize(f'{D}/{n}.mp4')/1e6,1),'MB')
    R.append(np.hstack([cv2.resize(F[round((len(F)-1)*q)],(320,270)) for q in(.12,.3,.45,.6,.8)]))
h=(len(R)+1)//2; R+=[R[0]*0]*(len(R)%2); cv2.imwrite(O,np.hstack([np.vstack(R[:h]),np.vstack(R[h:])]) if len(R)>4 else np.vstack(R),[1,82])
