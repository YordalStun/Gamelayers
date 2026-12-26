"""TRIAL: lays the tape's light over a finished picture: light on the moss and label, light rays in the air, a soft bloom."""
import numpy as np, cv2, OpenEXR, sys
sys.path.insert(0,'/home/user/Gamelayers/docs/brand/lobby-tapes/drop')
from timing import *
W,H=1920,1152
def load(k):
    o={}
    for p in OpenEXR.File(f'glow/a/{k:04d}.exr',separate_channels=False).parts:
        for n,v in p.channels.items(): o[n.split('.')[-1]]=v.pixels[...,:3].astype(np.float32)
    e=np.clip(o['Emission'][...,0]/30.,0,1); e=cv2.GaussianBlur(cv2.morphologyEx(cv2.medianBlur(e,5),cv2.MORPH_CLOSE,np.ones((3,3))),(0,0),.7); return o['Combined'],e
C=None
def project(k,X):                                         # where a point of the scene is in picture k
    global C
    if C is None: C=np.load('drop/hd/cams.npy'); sys.path.insert(0,'forest'); global spots; import spots
    p,r,U,f=spots.basis(C[k][:5]); a=np.radians(C[k][5]); r,U=r*np.cos(a)+U*np.sin(a),U*np.cos(a)-r*np.sin(a); d=np.asarray(X,float)-p; L=26/36
    z=d@f; return np.array([W/2+d@r/z*L*W, H/2-d@U/z*L*W])
def zoom(m,c,s): M=np.float32([[s,0,c[0]*(1-s)],[0,s,c[1]*(1-s)]]); return cv2.warpAffine(m,M,(m.shape[1],m.shape[0]),flags=cv2.INTER_LINEAR)
def rays(m,c,reach):                                       # shafts: the bright shape, pulled away from a point deep under the tape
    out=m.copy(); n=7; step=np.log(reach)/2**n            # doubling: 128 copies for the price of 7
    for i in range(n): out=.5*(out+zoom(out,c,float(np.exp(step*2**i)))*(.90 if i>4 else .985))
    return out
def layer(k,t=0.):
    L,E=load(k); lo=np.minimum(L,.30)*(1-np.clip(cv2.dilate(E,np.ones((5,5)))*1.5,0,1))[...,None]; tape=project(k,(-4.335,-6.825,.3757)); up=project(k,(-4.335,-6.825,.3757+.02))
    c=(tape-(up-tape)*1.9)/2                               # half size
    w=E.copy(); hh,ww=w.shape; y,x=np.mgrid[0:hh,0:ww].astype(np.float32); an=np.arctan2(y-c[1],x-c[0]); n=np.clip(.50+.30*np.sin(an*41+np.sin(an*17+t*.8)*1.9+t*.7)+.34*np.sin(an*97-t*.9+2*np.sin(an*29)),.04,1.2); w=w*n   # dust and reels break the light up into shafts
    r=rays(w,c,9.); r=r*np.clip(1.1-np.hypot(x-tape[0]/2,y-tape[1]/2)/(.66*ww),0,1)**2.1
    b=sum(cv2.GaussianBlur(E,(0,0),s)*q for s,q in((5,.5),(18,.6),(60,.9)))
    up2=lambda a:cv2.resize(a,(W,H),interpolation=cv2.INTER_CUBIC).clip(0,None)
    return up2(lo),up2(E),up2(r),up2(b)
WARM=np.array([1.,.50,.13],np.float32); CORE=np.array([1.,.72,.32],np.float32)
TEXT=0
_g=np.random.default_rng(4); MO=_g.uniform(size=(260,6))
def motes(k,t,r):                                          # dust that rises in the beams and shines where they are
    o=np.zeros((H,W),np.float32)
    for a,b,c,d,e,g in MO:
        h=((a+t*(.035+.05*d))%1.)*.16+.008; s=1+h*7; X=(-4.335+(b-.5)*.055*s+.004*np.sin(t*1.3+e*40),-6.825+(c-.5)*.02*s+.004*np.cos(t*1.1+g*40),.3757+h); x,y=project(k,X)
        if 2<x<W-3 and 2<y<H-3: q=float(r[int(y),int(x)])*(.4+.6*np.sin(t*2+g*50)**2)*min(1,h*30); cv2.circle(o,(int(x*8),int(y*8)),int((1.1+1.7*e**3)*8),q,-1,cv2.LINE_AA,3)
    return cv2.GaussianBlur(o,(0,0),1.)
def comp(img,k,power,ray,t=0.):                            # img: finished picture, BGR 0..1
    lo,E,r,b=layer(k,t); x=(np.clip(img[...,::-1],0,.995))**2.2; x=x/(1.0-.80*x)       # back to something like light
    ink=1.                                              
    x=x*(1-.50*min(power,1))
    if TEXT: T=np.clip((x@np.float32([.3,.6,.1])),0,1)
    light=lo*np.float32([1,.86,.62])*26*power+(b*1.0*power)[...,None]*WARM+(r*ray*17.)[...,None]*WARM
    light+=(motes(k,t,r)*ray*75)[...,None]*CORE
    x=x+light+E[...,None]*CORE*34*power
    y=x/(1+.80*x); return (np.clip(y,0,1)**(1/2.2))[...,::-1]
if __name__=='__main__':
    O=[]
    for k,p,r in((60,1.,1.),(182,.55,.45)):
        im=cv2.imread(f'drop/jhd/{k:04d}.png',-1).astype(np.float32)/65535; y=comp(im,k,p,r); cv2.imwrite(f'r/glow{k}.jpg',y*255); O.append(cv2.resize(y,(960,576))*255)
    cv2.imwrite('r/gc.jpg',np.vstack(O))
