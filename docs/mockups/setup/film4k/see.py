# see.py <out.jpg> <file.exr> [x0,x1,y0,y1 as parts] [flames frame t]: a rendered picture with the film look
import sys; sys.path.insert(0,'.'); import numpy as np,cv2,OpenEXR,fx
o={}
for p in OpenEXR.File(sys.argv[2],separate_channels=False).parts: o.update({k:v.pixels for k,v in p.channels.items()})
x=[o[k] for k in('RGB','RGBA','ViewLayer.Combined','Combined') if k in o][0][...,:3].astype(np.float32); print(x.shape)
y=np.clip(fx.aces(x*1.45*.8),0,1); l=y.mean(-1,keepdims=True); y=np.clip(l+(y-l)*1.22,0,1)*(.62+.55*l**.6); y=(np.clip(y,0,1)**(1/2.2)*255)[...,::-1].astype(np.uint8)
if len(sys.argv)>3: a,b,c,d=[float(v) for v in sys.argv[3].split(',')]; h,w=y.shape[:2]; y=y[int(c*h):int(d*h),int(a*w):int(b*w)]
s=min(1,1400/y.shape[1]); cv2.imwrite(sys.argv[1],cv2.resize(y,None,fx=s,fy=s,interpolation=cv2.INTER_AREA) if s<1 else y,[1,93])
