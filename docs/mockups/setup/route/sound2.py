# Sound for the whole Recommended route (film.py): the start screen, five walks and the screens between them.
# Start screen: the forest wakes up, each layer passes with a soft low swell and drops in with a warm note, Enter lifts off. Smooth tones only, no noise layer.
import numpy as np,wave
from scipy import signal
from scipy.signal import fftconvolve
import sys; sys.argv=['film']; exec(open('film.py').read().split("if A and A[0]=='plan'")[0].replace('os.path.abspath(__file__)',"'film.py'"))
SR=48000; T=END; N=int(T*SR); t=np.arange(int(T*SR))/SR; g=np.random.default_rng(4); S=lambda x:np.clip(x,0,1)**2*(3-2*np.clip(x,0,1))
w=wave.open('../forest/snd/bed_lib.wav'); bed=np.frombuffer(w.readframes(w.getnframes()),np.int16).reshape(-1,2).T.astype(np.float64)/32768; w.close(); bed=np.tile(bed,(1,int(np.ceil(N/bed.shape[1]))))[:,:N]
lp=lambda x,f,o=2:signal.sosfiltfilt(signal.butter(o,f,'lp',fs=SR,output='sos'),x,axis=-1); hp=lambda x,f:signal.sosfiltfilt(signal.butter(2,f,'hp',fs=SR,output='sos'),x,axis=-1)
S=lambda x:np.clip(x,0,1)**2*(3-2*np.clip(x,0,1))
r=np.arange(int(3.2*SR))/SR; IR=hp(lp(g.normal(size=(2,len(r)))*np.exp(-r*2.1),2200),90); IR/=np.sqrt((IR**2).sum(1,keepdims=True))
pan=lambda x,p:np.stack([x*np.cos((p+1)*np.pi/4),x*np.sin((p+1)*np.pi/4)])
o=np.zeros((2,N))
def note(at,f,a,dec,att=.012,p=0.,h=((1,1.),(2,.30),(3,.10),(4.01,.05))):
    d=np.clip(t-at,0,None); e=np.where(t>=at,(1-np.exp(-d/att))*np.exp(-d/dec),0.); return pan(sum(np.sin(2*np.pi*f*k*d)*q for k,q in h)*e*a,p)
def swell(at,end,f0,f1,a,p0,p1):      # a layer flying in: a low tone that rises, nears and pans
    u=np.clip((t-at)/(end-at),0,1); f=f0*(f1/f0)**(u**1.6); ph=2*np.pi*np.cumsum(f)/SR; e=u**2.2*np.exp(-np.clip(t-end,0,None)/.05)*(t>at); x=(np.sin(ph)+.4*np.sin(2*ph+.6)+.15*np.sin(3*ph))*e*a; q=p0+(p1-p0)*u; return np.stack([x*np.cos((q+1)*np.pi/4),x*np.sin((q+1)*np.pi/4)])
A,B,C=1.66,1.98,2.30      # the three moments the layers lock
o+=swell(.45,A,70,150,.10,.5,0)+swell(.85,B,84,190,.11,-.7,0)+swell(1.12,C,100,240,.12,.75,0)
thump=lambda at,a:pan(np.where(t>=at,np.sin(2*np.pi*(52*(t-at)+9*(1-np.exp(-np.clip(t-at,0,None)/.03))))*np.exp(-np.clip(t-at,0,None)/.13)*(1-np.exp(-np.clip(t-at,0,None)/.004)),0)*a,0)
o+=thump(A,.20)+thump(B,.24)+thump(C,.40)
o+=note(A,146.83,.085,.9,p=-.2)+note(B,220.,.085,1.0,p=.2)
for f,a,p in((73.42,.13,0),(146.83,.10,-.3),(220.,.085,.3),(293.66,.075,-.15),(369.99,.055,.2),(440.,.03,-.35)): o+=note(C,f,a,2.3,att=.03,p=p)      # a warm open chord as the sun comes up
for i,(f,at) in enumerate(((587.33,3.05),(739.99,3.17))): o+=note(at,f,.018,.7,att=.02,p=(-.4,.4)[i])      # the two cards
o+=note(6.36,440,.010,.25,att=.01,p=-.3)      # pointing at a card
P=8.0; o+=note(P-.02,293.66,.05,.5,p=0)+note(P+.02,587.33,.03,.6)+thump(P,.22)+swell(P,P+.78,85,270,.095,0,-.85)+swell(P+.10,P+.90,75,235,.095,0,.85)+swell(P+.20,P+.95,62,190,.085,0,0)
def air(at,end,a,f0=95,f1=150):      # walking on: a soft low breath that comes and goes, no hiss
    u=np.clip((t-at)/(end-at),0,1); e=np.sin(np.pi*u)**2; f=f0+(f1-f0)*u; ph=2*np.pi*np.cumsum(f)/SR; return pan((np.sin(ph)+.5*np.sin(1.503*ph+.4)+.3*np.sin(2.01*ph+1))*e*a,0)
def tap(at): return note(at-.02,392.,.030,.16,att=.006)+note(at,587.33,.018,.22,att=.008)      # pressing a button
ROOT=(146.83,164.81,174.61,196.,146.83)
for i,(a,b,c) in enumerate(SEG):
    if i: o+=air(a,b,.05); o+=tap(a)
    if i<4:
        for k,(m,p) in enumerate(((1,-.3),(1.5,.3),(2,0))): o+=note(b-.55+.09*k,ROOT[i]*m,.030/(1+.4*k),1.1,att=.05,p=p)      # arriving
o+=tap(RUN0)
for q,f in((.12,440.),(.55,493.88),(.76,587.33),(1.,739.99)): o+=note(RUN0+(RUN1-RUN0)*q,f,.022,.45,att=.01,p=.1)      # each part of the test that finishes
b=SEG[4][1]
for f,a,p in((73.42,.10,0),(146.83,.085,-.3),(220.,.07,.3),(293.66,.065,-.15),(369.99,.05,.2),(440.,.035,-.35),(587.33,.02,.35)): o+=note(b-.75,f,a,2.8,att=.35,p=p)      # out into the light
o=o*.72+np.stack([fftconvolve(o[c],IR[c])[:N] for c in(0,1)])*.50; o=lp(o,3200)
amb=bed*(S((t-1.6)/2.6)*.9+.06*S(t/1.2)); y=amb+o*.62; y*=1-S((t-T+.9)/.85); y*=S(t/.05); m=np.abs(y).max(); y*=min(1,.55/m); print('peak',round(float(m),3),'loudness dB',round(20*np.log10(np.sqrt((y**2).mean())),1))
w=wave.open('route.wav','wb'); w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR); w.writeframes((np.clip(y,-1,1).T*32767+g.uniform(-.5,.5,(N,2))).astype(np.int16).tobytes()); w.close()
