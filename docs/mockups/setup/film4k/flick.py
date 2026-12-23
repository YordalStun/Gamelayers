# flicker check: line up the frame before and after with the middle one, then see what is left over (soft patches = denoiser flicker, seen most)
import cv2,numpy as np,sys
cv2.setNumThreads(1); lo,hi=int(sys.argv[1]),int(sys.argv[2]); G=lambda n:cv2.resize(cv2.imread(f'out/{n:04d}.jpg',cv2.IMREAD_REDUCED_COLOR_2),(1280,768),interpolation=cv2.INTER_AREA)
F={n:G(n) for n in range(lo-1,hi+1)}; g={n:cv2.cvtColor(f,cv2.COLOR_BGR2GRAY) for n,f in F.items()}; Y,X=np.mgrid[0:768,0:1280].astype(np.float32); D=cv2.DISOpticalFlow_create(cv2.DISOPTICAL_FLOW_PRESET_MEDIUM)
def al(a,b): f=D.calc(g[a],g[b],None); return cv2.remap(F[b],X+f[...,0],Y+f[...,1],cv2.INTER_LINEAR,borderMode=cv2.BORDER_REPLICATE).astype(np.float32),np.hypot(f[...,0],f[...,1])
for n in range(lo,hi):
    a,m=al(n,n-1); b,_=al(n,n+1); e=F[n].astype(np.float32)-(a+b)/2; s=cv2.GaussianBlur(e,(0,0),6).mean(-1); ok=np.ones_like(s,bool); ok[:330,:620]=False; fine=np.abs(e).mean(-1)
    q=s*ok; i=np.unravel_index(np.abs(cv2.boxFilter(np.abs(q),-1,(60,60))).argmax(),q.shape)
    print(n,'soft patches avg',np.abs(q).mean().round(3),'worst 1%',np.percentile(np.abs(s[ok]),99).round(2),'fine',fine[ok].mean().round(2),'moves px(1280)',np.median(m).round(1),'worst at',i[::-1],'light',F[n].mean().round(1))
