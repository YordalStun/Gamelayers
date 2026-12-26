# jumps.py: how much each picture differs from the next, and where that suddenly spikes
import cv2,numpy as np,glob,os,sys; cv2.setNumThreads(1)
f=sorted(glob.glob('ff/*.jpg')); p=None; D={}
for a in f:
    i=int(os.path.basename(a)[:4]); g=cv2.imread(a,cv2.IMREAD_REDUCED_GRAYSCALE_4).astype(np.float32)
    if p is not None and p[0]==i-1: D[i]=float(np.abs(g-p[1]).mean())
    p=(i,g)
k=sorted(D); bad=[]
for i in k:
    n=[D[j] for j in range(i-4,i+5) if j in D and j!=i]
    if len(n)>3 and D[i]>1.9*np.median(n)+.35: bad.append((i,round(i/30,2),round(D[i],2),round(float(np.median(n)),2)))
print(len(f),'pictures; spikes:',bad); print('strongest movement',sorted(((round(D[i],2),round(i/30,2)) for i in k),reverse=True)[:5])
