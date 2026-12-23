import cv2,numpy as np,sys
a_,b_=int(sys.argv[1]),int(sys.argv[2]); R=range(a_,b_+1); A=[cv2.imread(f'fk/{i:03d}.jpg',cv2.IMREAD_REDUCED_COLOR_4) for i in R]; bad=[i for i,a in zip(R,A) if a is None or a.shape!=(576,960,3)]; print('missing or broken:',bad)
g=[a.astype(np.float32).mean(-1) for a in A]; d=np.array([np.abs(b-a).mean() for a,b in zip(g,g[1:])]); m=[float(a.mean()) for a in g]
for i in range(2,len(d)-2):
    w=np.median(np.r_[d[i-2:i],d[i+1:i+3]])
    if d[i]>1.6*w+.25: print('jump into',a_+i+1,round((a_+i+1)/30,2),'s',round(float(d[i]),2),'around',round(float(w),2))
print(a_,'-',b_,'movement',round(float(np.median(d)),2),'max',round(float(d.max()),2),'brightness',round(min(m),1),round(max(m),1)); np.save(f'chk{a_}.npy',np.array(m))
