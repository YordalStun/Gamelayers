"""TRIAL: lays the tape's own light (glow.py) over the finished film: light on the moss and label, rays in the air, dust in them.

Run from the scratchpad, after glow.py and filmhd.py.   glowfilm.py stills 60 182 | glowfilm.py film <part> <parts> | glowfilm.py join
"""
import numpy as np, cv2, OpenEXR, sys
sys.path.insert(0,'/home/user/Gamelayers/docs/brand/lobby-tapes/drop')
from timing import *
W,H=1920,1152
def read(k):
    o={}
    for p in OpenEXR.File(f'glow/a/{k:04d}.exr',separate_channels=False).parts:
        for n,v in p.channels.items(): o[n.split('.')[-1]]=v.pixels[...,:3].astype(np.float32)
    e=np.clip(o['Emission'][...,0]/30.,0,1); e=cv2.GaussianBlur(cv2.morphologyEx(cv2.medianBlur(e,5),cv2.MORPH_CLOSE,np.ones((3,3))),(0,0),.7); return o['Combined'],e
C=None; import os, functools; HAVE=sorted(int(f[:4]) for f in os.listdir('glow/a') if f[:4].isdigit() and f.endswith('.exr')); read=functools.lru_cache(4)(read)
def load(k):                                               # between two pictures: both, moved to where the camera is now (the floor is nearly flat)
    a=max([h for h in HAVE if h<=k],default=HAVE[0]); b=min([h for h in HAVE if h>=k],default=HAVE[-1])
    if a==b: return read(a)
    q=[(-4.335+u,-6.825+v,.372) for u,v in((-.08,-.06),(.08,-.06),(.08,.06),(-.08,.06))]; at=lambda n:np.float32([project(n,p)/2 for p in q]); w=(k-a)/(b-a); o=[]
    for h,g in((a,1-w),(b,w)): M=cv2.getPerspectiveTransform(at(h),at(k)); o.append([cv2.warpPerspective(x,M,(x.shape[1],x.shape[0]))*g for x in read(h)])
    return o[0][0]+o[1][0],o[0][1]+o[1][1]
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
    light=lo*np.float32([1,.86,.62])*26*power+(b*1.0*power)[...,None]*WARM+(r*ray*17.)[...,None]*WARM
    light+=(motes(k,t,r)*ray*75)[...,None]*CORE
    x=x+light+E[...,None]*CORE*34*power
    y=x/(1+.80*x); return (np.clip(y,0,1)**(1/2.2))[...,::-1]

def ramp(k,pts):
    for (a,x),(b,y) in zip(pts,pts[1:]):
        if a<=k<=b: t=(k-a)/(b-a); return x+(y-x)*t*t*(3-2*t)
    return pts[-1][1] if k>pts[-1][0] else pts[0][1]
def much(k,wait=0.):                                       # (light, rays). It stutters on when it has landed, bursts, settles and breathes while it waits; after the choice it swells once and stays behind
    if k<47 or k>HOLD+38: return 0.,0.
    br=1+.13*np.sin(2*np.pi*wait/LOOP-1.2)+.05*np.sin(4*np.pi*wait/LOOP)
    p=ramp(k,((47,0),(49,.55),(51,.12),(53,.62),(55,.3),(64,1.05),(84,.9),(124,.62),(HOLD,.55),(HOLD+7,.95),(HOLD+36,0))); r=ramp(k,((50,0),(66,1.12),(86,.95),(126,.55),(HOLD,.46),(HOLD+8,.95),(HOLD+34,0)))
    return p*br,r*br
if __name__=='__main__':
    how=sys.argv[1]
    if how=='stills':
        O=[]
        for k in map(int,sys.argv[2:]): im=cv2.imread(f'drop/jhd/{k:04d}.png',-1).astype(np.float32)/65535; p,r=much(k); y=comp(im,k,p,r,k/30) if p>0 else im; O.append(cv2.resize(y,(960,576))*255)
        O+=[O[0]*0]*(len(O)%2); cv2.imwrite('r/gs.jpg',np.vstack([np.hstack(O[i:i+2]) for i in range(0,len(O),2)]))
    if how=='film':
        import subprocess; part,parts=int(sys.argv[2]),int(sys.argv[3]); src=open(os.path.dirname(os.path.abspath(__file__))+'/filmhd.py').read(); a=src.index('p=[subprocess'); ns={'__file__':__file__}; exec(src[:a],ns); bg,n,CL,OFF=ns['bg'],ns['n'],ns['C'],ns['OFF']; shade=ns['shade']
        lo,hi=n*part//parts,n*(part+1)//parts; P=[subprocess.Popen(['ffmpeg','-y','-v','error','-f','rawvideo','-pix_fmt','bgr24','-s',f'{W}x{H}','-r','30','-i','-','-c:v','libx264','-crf','16','-preset','medium','-threads','2','-pix_fmt','yuv420p',f'glow/{v}{part}.mp4'],stdin=subprocess.PIPE) for v in('ui','clean')]
        for i in range(lo,hi):
            k=i if i<=HOLD else HOLD if i<CL else HOLD+i-CL; w=max(0,min(i,CL)-HOLD); x=bg(i)/255; p,r=much(k,w); x=(comp(x,k,p,r,i/30) if p>.004 else x)*255; x=x.astype(np.float32); P[1].stdin.write(np.clip(x+.5,0,255).astype(np.uint8).tobytes()); f=f'drop/ov6/{i-round(OFF*30):03d}.png'; y=x
            if i-round(OFF*30)>=60 and os.path.exists(f): o=cv2.imread(f,-1).astype(np.float32); al=o[...,3:]/255; sh=np.clip((i-OFF*30-66)/24,0,1)*np.clip((CL+10-i)/10,0,1); y=x*(1-shade*sh); y=y*(1-al)+o[...,:3]*al
            P[0].stdin.write(np.clip(y+.5,0,255).astype(np.uint8).tobytes())
        for q in P: q.stdin.close(); q.wait()
        print('PART',part,lo,hi)
    if how=='join':
        import subprocess; parts=int(sys.argv[2])
        for v,o in(('ui','lobby-tapes-opening-GLOW'),('clean','lobby-tapes-opening-GLOW-clean')): open('glow/l.txt','w').write(''.join(f"file '{v}{i}.mp4'\n" for i in range(parts))); subprocess.run(f'ffmpeg -y -v error -f concat -i glow/l.txt -i drop/shd.wav -c:v copy -c:a aac -b:a 192k -shortest -movflags +faststart final/{o}.mp4',shell=True,check=True)
