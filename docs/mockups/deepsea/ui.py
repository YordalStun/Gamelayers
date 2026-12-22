# the real client screens, laid over the water the same way as over the forest
import numpy as np,cv2,sys
W,H,HD,NAV=1028,749,76,220
ss=lambda x,a,b:(lambda t:t*t*(3-2*t))(np.clip((x-a)/(b-a),0,1))
def raw(n): return cv2.imread(f'shots/{n}.png')
TB=raw('1-library-home')[0:31,8:1036].copy(); shot=lambda n:raw(n)[31:780,8:1036].astype(np.float32)/255
UI=dict(lib=shot('1-library-home'),set=shot('3d-settings-in-library'),game=shot('2b-library-cs2'),match=shot('2c-library-cs2-match'),crew=shot('3c-crew'))
NIGHT,PANEL,P2=[np.array(c,np.float32)/255 for c in((0x1c,0x0b,0x0d),(0x2b,0x12,0x15),(0x36,0x18,0x1c))]
def ui_alpha(img):
    d=lambda c:np.abs(img-c).max(-1); n,p,q=[1-ss(d(c),.012,.05) for c in(NIGHT,PANEL,P2)]; return 1-np.maximum.reduce([n*.66,p*.34,q*.22]),n,np.maximum(p,q)
AL={}; RAW={k:v.copy() for k,v in UI.items()}; BY=(134,324)
SEA,SEAP=np.array([.150,.075,.022],np.float32),np.array([.215,.118,.045],np.float32)     # deep navy instead of the app's purple-black
for k in UI: AL[k],_n,_p=ui_alpha(UI[k]); UI[k]=UI[k]+_n[...,None]*(SEA-NIGHT)+(_p*(1-_n))[...,None]*(SEAP-PANEL)
AL['set'][HD-1:HD+1]=.8; AL['match'][203:537,28:623]=1
yy,xx=np.mgrid[0:H,0:W].astype(np.float32)
def solid(k,x0,y0,x1,y1,r=16):      # pictures stay solid, as the app draws them
    d=np.maximum(np.maximum(x0+r-xx,xx-(x1-r)),0)**2+np.maximum(np.maximum(y0+r-yy,yy-(y1-r)),0)**2; m=(1-ss(np.sqrt(d),r-1.2,r+.2)); O=RAW[k]; UI[k]=UI[k]*(1-m[...,None])+O*m[...,None]; AL[k]=np.maximum(AL[k],m)
solid('lib',28,154,505,466); solid('lib',523,154,1000,466); solid('lib',28,485,505,820); solid('game',28,BY[0],1000,BY[1])
def back(n,fo):
    b=cv2.GaussianBlur(fo,(0,0),7)
    if n=='set': m=np.where(xx<NAV,.85,.30)[...,None]; return (fo*(1-m)+b*m)*.54
    k=dict(match=.8,crew=.35).get(n,1.); m=.28*k; return (fo*(1-m)+b*m)*(1-.36*k)
def page(n,fo): a=AL[n][...,None]; return back(n,fo)*(1-a)+UI[n]*a
def head(o,k):
    n='set' if k else 'lib'; a=AL[n][:HD,:,None]; b=cv2.GaussianBlur(o[:HD+20],(0,0),6)[:HD]*.55; o[:HD]=b*(1-a)+UI[n][:HD]*a; return o
def full(n,fo): return head(page(n,fo),n=='set')       # fo: BGR 0..1 picture of the water, window size
def bar(o): return np.vstack([TB,np.clip(o,0,1)*255]).astype(np.uint8)
