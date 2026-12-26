import cv2,numpy as np,subprocess
J='drop/jhd/'; A,B=31,86; R=84; rd=lambda k:cv2.imread(J+f'{k:04d}.png',-1).astype(np.float32)/257; g=lambda x:cv2.GaussianBlur(cv2.cvtColor(x.clip(0,255).astype(np.uint8),cv2.COLOR_BGR2GRAY),(0,0),1.2)
F={k:rd(k) for k in range(A,B+1)}; m=np.full((1152,1920),255,np.uint8); m[560:940,700:1400]=0; o=cv2.SIFT_create(4000); kr,dr=o.detectAndCompute(g(F[R]),m); T={}
for k in F:
    a,d=o.detectAndCompute(g(F[k]),None if k<48 else None); q=[x for x,y in cv2.BFMatcher().knnMatch(d,dr,k=2) if x.distance<.75*y.distance]
    M,i=cv2.estimateAffinePartial2D(np.float32([a[x.queryIdx].pt for x in q]),np.float32([kr[x.trainIdx].pt for x in q]),ransacReprojThreshold=4); T[k]=M; 
    if k%6==0 or i.sum()<60: print(k,len(q),int(i.sum()),np.round(M,3).tolist())
P=np.array([T[k].ravel() for k in sorted(T)]); P=cv2.GaussianBlur(P.astype(np.float32),(1,9),0,sigmaY=1.3) ; np.save('drop/sp/T.npy',P)
W,H=1144,728; cx,cy=1035,650
for w in(2,): 
    p=subprocess.Popen(['ffmpeg','-y','-v','error','-f','rawvideo','-pix_fmt','bgr24','-s','880x560','-r','30','-i','-','-c:v','libx264','-crf','19','-preset','slow','-pix_fmt','yuv420p','-movflags','+faststart','drop/sp/splash.mp4'],stdin=subprocess.PIPE); C=[]
for n,k in enumerate(sorted(F)):
    M=P[n].reshape(2,3).astype(float); s=880/W; Q=np.array([[s,0,-(cx-W/2)*s],[0,s,-(cy-H/2)*s],[0,0,1]])@np.vstack([M,[0,0,1]]); y=cv2.warpAffine(F[k],Q[:2],(880,560),flags=cv2.INTER_AREA if 0 else cv2.INTER_LINEAR,borderMode=cv2.BORDER_REPLICATE); e=np.zeros((1152,1920),np.float32); cv2.rectangle(e,(60,60),(1860,1092),1,-1); e=cv2.warpAffine(cv2.GaussianBlur(e,(0,0),18),Q[:2],(880,560))[...,None]; s_=880/W; pl=cv2.warpAffine(F[B],np.float32([[s_,0,-(cx-W/2)*s_],[0,s_,-(cy-H/2)*s_]]),(880,560)) if n==0 else pl; y=y*e+pl*(1-e); y=y*min(1,(n+1)/5); y=y.clip(0,255).astype(np.uint8); p.stdin.write(y.tobytes())
    if k in(31,34,36,38,40,42,45,48,52,58,66,86): C.append(cv2.resize(y,(440,280)))
p.stdin.close(); p.wait(); cv2.imwrite('drop/sp/last.jpg',y,[1,92]); cv2.imwrite('drop/sp/c.jpg',np.vstack([np.hstack(C[i:i+4]) for i in(0,4,8)]))
