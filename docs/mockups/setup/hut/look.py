import sys,os,numpy as np,cv2; sys.path.insert(0,'.'); import fx,OpenEXR; o=[]
for f in sys.argv[2:]:
    e=fx.load(f); c=np.minimum(e['Combined'][...,:3],12.).astype(np.float32); m=e['Mist.Z']; m=m if m.ndim==2 else m[...,0]; z=np.clip(m,0,1)**2*80; T=np.exp(-z*.030)[...,None]; A=np.array(fx.P['amb'])*1.5
    y=np.clip(fx.grade((c*T+A*(1-T)).astype(np.float32)),0,1)[...,::-1]*255; o.append(cv2.resize(y.astype(np.uint8),(960,576)))
cv2.imwrite(sys.argv[1],np.vstack(o),[1,90])
