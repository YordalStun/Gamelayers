# Timing and the falling leaf's motion. All positions are fractions of the window, so it fits any window size.
import numpy as np
FPS=60; FALL=1.92; PAN0,PAN1=1.50,3.50; UI0=2.80; END=3.55
PH0,PH1=-1.22,8.0      # swing phase: about three swings
_t=np.linspace(0,FALL,2001); _s=_t/FALL
def _ph(s): return PH0+(PH1-PH0)*(s+.012*np.sin(2*np.pi*s))
def _amp(s): return np.interp(s,[0,.3,.6,1],[.36,.42,.43,.38])
_v=1-.18*np.cos(2*_ph(_s)); _y=np.r_[0,np.cumsum((_v[1:]+_v[:-1])/2)]; _y=-.085+(_y/_y[-1])*1.13   # curves round each turn while still sinking: no pause
_x=.5+_amp(_s)*np.arcsin(.88*np.sin(_ph(_s)))/np.arcsin(.88)+.02*np.sin(2.3*_s*6)
def pos(t): return np.interp(t,_t,_x),np.interp(t,_t,_y)
def pose(t):
    s=np.clip(t/FALL,0,1); p=_ph(s)
    bank=np.radians(34)*np.sin(p-.30)+np.radians(5)*np.sin(2.7*p)          # tips up at each end, a beat late
    tip=np.radians(52+15*np.sin(p*.9+.8)+7*np.sin(2*p))                       # how much of its face we see
    turn=np.radians(25+265*s+10*np.sin(p+.5))   # keeps turning the whole way down
    flex=.5+.5*np.cos(p)**2+.10*np.sin(5.2*p)
    return bank,tip,turn,flex
def ease(x): x=np.clip(x,0,1); return x*x*x*(x*(6*x-15)+10)
def u_of(t): return ease((t-PAN0)/(PAN1-PAN0))
N=int(END*FPS)+1; us=np.array([u_of(i/FPS) for i in range(N)]); np.save('us.npy',us)
FIRST=int(np.argmax(us>1e-4)); LAST=int(np.argmax(us>1-1e-4))
NLEAF=int(FALL*FPS)+2
if __name__=='__main__': print(N,FIRST,LAST,[(round(float(a),2),round(float(b),2)) for a,b in(pos(t) for t in np.linspace(0,FALL,18))])
