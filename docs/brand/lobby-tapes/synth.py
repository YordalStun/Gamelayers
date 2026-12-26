# synth.py: the instruments behind the start sound. Every layer drifts, opens and closes like a real analog synth, and everything sits in one moving, warm room.
import numpy as np,numba as nb,math
from scipy import signal
SR=48000; OS=2; HR=SR*OS; S=lambda x:np.clip(x,0,1)**2*(3-2*np.clip(x,0,1))
@nb.njit(cache=True,fastmath=True)
def _saws(f,cents,ph,r1,r2,p1,p2,dr,gl,gr,shape,sr):
    n=f.shape[0]; o=np.zeros((2,n))
    for v in range(cents.shape[0]):
        p=ph[v]; b=0.
        for i in range(n):
            if i%32==0: b=2**((cents[v]+dr*(math.sin(6.2831853*r1[v]*i/sr+p1[v])+.6*math.sin(6.2831853*r2[v]*i/sr+p2[v])))/1200)      # every voice wanders a little in pitch, never the same twice
            d=f[i]*b/sr; p+=d
            if p>=1: p-=1
            x=2*p-1; t=p
            if t<d: t/=d; x-=t+t-t*t-1
            elif t>1-d: t=(t-1)/d; x-=t*t+t+t+1
            if shape>0:
                q=p+.5; q-=q>=1; y=2*q-1; t=q
                if t<d: t/=d; y-=t+t-t*t-1
                elif t>1-d: t=(t-1)/d; y-=t*t+t+t+1
                x=x*(1-shape)+(x-y)*shape      # towards a hollow square
            o[0,i]+=x*gl[v]; o[1,i]+=x*gr[v]
    return o
def saws(f,n,voices=7,det=14,width=.8,drift=3.,shape=0.,seed=1):
    g=np.random.default_rng(seed); f=np.broadcast_to(np.asarray(f,float),(n,)).copy(); k=np.linspace(-1,1,voices) if voices>1 else np.zeros(1); c=np.sign(k)*np.abs(k)**1.3*det+g.uniform(-1,1,voices); p=k*width*np.where(np.arange(voices)%2,1,-1); a=(p+1)*np.pi/4; w=1-.45*np.abs(k); w/=np.sqrt((w**2).sum())
    return _saws(f,c,g.random(voices),g.uniform(.13,.5,voices),g.uniform(.6,1.9,voices),g.uniform(0,6.28,voices),g.uniform(0,6.28,voices),drift,np.cos(a)*w*1.414,np.sin(a)*w*1.414,shape,float(HR))
@nb.njit(cache=True,fastmath=True)
def _svf(x,fc,k,sr,mode):
    o=np.zeros_like(x)
    for c in range(x.shape[0]):
        a=b=0.
        for i in range(x.shape[1]):
            g=math.tan(math.pi*min(fc[i],sr*.45)/sr); a1=1/(1+g*(g+k)); a2=g*a1; a3=g*a2; v3=x[c,i]-b; v1=a1*a+a2*v3; v2=b+a2*a+a3*v3; a=2*v1-a; b=2*v2-b; o[c,i]=v2 if mode==0 else v1*k if mode==1 else x[c,i]-k*v1-v2
    return o
def lp(x,fc,res=.1,sr=HR,poles=4):
    fc=np.broadcast_to(np.asarray(fc,float),(x.shape[1],)).copy(); y=_svf(np.tanh(x*1.0),fc,2-1.9*res,sr,0); return _svf(y,fc,1.5,sr,0) if poles==4 else y
hp=lambda x,fc,sr=SR:_svf(x,np.full(x.shape[1],float(fc)),1.414,float(sr),2)
bp=lambda x,fc,q,sr=HR:_svf(x,np.broadcast_to(np.asarray(fc,float),(x.shape[1],)).copy(),1/q,float(sr),1)
def vowel(x,k,sr=HR):      # a choir-like colour: the formants of oh (0) moving to ah (1)
    k=np.broadcast_to(np.asarray(k,float),(x.shape[1],)); F=((400,700,1.),(780,1150,.75),(2500,2700,.22),(2900,3500,.10)); return sum(bp(x,a+(b-a)*k,7+3*i,sr)*w for i,(a,b,w) in enumerate(F))
warm=lambda x,d,bias=.08:(np.tanh(x*d+bias)-np.tanh(bias))/np.tanh(d)      # tape-like warmth
down=lambda x:signal.resample_poly(x,1,OS,axis=1,window=('kaiser',9.))
@nb.njit(cache=True,fastmath=True)
def _chorus(x,sr,dep,rate,mix):
    n=x.shape[1]; o=x*(1-mix*.4)
    for c in range(2):
        for v in range(3):
            for i in range(n):
                d=(.011+.004*v+dep*(math.sin(6.2831853*(rate*(1+.27*v)*i/sr+v/3+c*.25))))*sr; j=i-d; q=int(math.floor(j)); f=j-q
                if q>=1: o[c,i]+=mix*.5*(x[(c+v)%2,q]*(1-f)+x[(c+v)%2,min(q+1,n-1)]*f)
    return o
chorus=lambda x,mix=.6,dep=.0024,rate=.45,sr=SR:_chorus(x,float(sr),dep,rate,mix)
@nb.njit(cache=True,fastmath=True)
def _room(x,sr,rt,damp,lowrt,pre,mod):
    n=x.shape[1]; L=np.array([1427,1637,1871,2053,2281,2503,2707,2939,3163,3371,3593,3821,4057,4283,4507,4733]); N=16; M=8192; B=np.zeros((N,M)); z=np.zeros(N); zl=np.zeros(N); o=np.zeros((2,n)); ap=np.array([[241,433,677,1009],[263,467,719,1063]]); AB=np.zeros((2,4,2048)); s=np.zeros(N); a=math.exp(-6.2831853*damp/sr); al=math.exp(-6.2831853*180/sr); gp=int(pre*sr); G=np.array([10**(-3*l/(rt*sr)) for l in L]); GL=np.array([10**(-3*l/(rt*lowrt*sr)) for l in L])
    for i in range(n):
        u=np.zeros(2)
        for c in range(2):
            y=x[c,i-gp] if i>=gp else 0.
            for k in range(4):
                w=i&2047; r=AB[c,k,(i-ap[c,k])&2047]; y0=y-.62*r; AB[c,k,w]=y0; y=r+.62*y0
            u[c]=y
        t=0.
        for k in range(N):
            d=L[k]+mod*math.sin(6.2831853*(.31+.057*k)*i/sr+k*1.7); q=int(d); f=d-q; r=B[k,(i-q)&(M-1)]*(1-f)+B[k,(i-q-1)&(M-1)]*f; z[k]=r+(z[k]-r)*a; zl[k]=z[k]+(zl[k]-z[k])*al; s[k]=(z[k]-zl[k])*G[k]+zl[k]*GL[k]; t+=s[k]
        t*=2./N
        for k in range(N): B[k,i&(M-1)]=u[k&1]*.35+s[k]-t; o[k&1,i]+=s[k]*(1 if (k>>1)&1 else -1)*.5
    return o
def room(x,rt=3.2,damp=5200.,lowrt=.7,pre=.018,mod=9.): return _room(x,float(SR),rt,damp,lowrt,pre,mod)
@nb.njit(cache=True,fastmath=True)
def _shift(x,ratio,win):      # moves sound up in pitch with two soft overlapping windows
    n=x.shape[1]; o=np.zeros_like(x)
    for c in range(2):
        for i in range(n):
            for h in range(2):
                p=((i*(ratio-1))/win+h*.5+c*.13)%1.; d=(1-p)*win; j=i-d; q=int(math.floor(j)); f=j-q
                if q>=0 and q+1<n: o[c,i]+=(x[c,q]*(1-f)+x[c,q+1]*f)*math.sin(math.pi*p)**2
    return o
shift=lambda x,semi,win=.085:_shift(x,2**(semi/12),win*SR)
@nb.njit(cache=True,fastmath=True)
def _glue(x,sr,th,ratio,at,re):
    n=x.shape[1]; e=0.; ka=math.exp(-1/(at*sr)); kr=math.exp(-1/(re*sr)); o=np.zeros_like(x)
    for i in range(n):
        p=.5*(x[0,i]**2+x[1,i]**2); e=p+(e-p)*(ka if p>e else kr); l=10*math.log10(e+1e-12)-th; w=6.; g=0. if l<-w/2 else (1/ratio-1)*((l+w/2)**2/(2*w) if l<w/2 else l); q=10**(g/20); o[0,i]=x[0,i]*q; o[1,i]=x[1,i]*q
    return o
glue=lambda x,th=-20.,ratio=2.2,at=.018,re=.16:_glue(x,float(SR),th,ratio,at,re)
def ceiling(x,top=.84):      # rounds the loudest peaks off softly, worked out at four times the rate
    y=signal.resample_poly(x,4,1,axis=1); a=np.abs(y); y=y/(1+(a/top)**6)**(1/6); return signal.resample_poly(y,1,4,axis=1)
T=lambda n,sr=HR:np.arange(n)/sr
def boom(n,at,f1,f0=125.,drop=.045,dec=1.1,drive=2.2,punch=.5,seed=3):      # the deep hit: a falling low tone you feel, driven so small speakers can hear it too
    t=T(n)-at; u=np.clip(t,0,None); f=f1+(f0-f1)*np.exp(-u/drop); ph=2*np.pi*np.cumsum(f*(t>=0))/HR; e=(t>=0)*(1-np.exp(-u/.0025))*(np.exp(-u/dec)*.8+np.exp(-u/.12)*.6); x=warm(np.sin(ph)*(.45+.55*np.exp(-u/.25)),drive,.18)*e+(.30*np.sin(2*ph)+.12*np.sin(3*ph+.4))*e*np.exp(-u/.30)
    g=np.random.default_rng(seed); k=(t>=0)*np.exp(-u/.028)*(1-np.exp(-u/.001)); q=np.stack([signal.sosfiltfilt(signal.butter(2,[70,420],'bp',fs=HR,output='sos'),g.normal(size=n)*k) for _ in(0,1)])*2.2*punch; return np.stack([x,x])+q
def clack(n,at,seed=5,base=310.,dec=.075,bright=1.):      # two solid parts locking together: the ringing of a dense object, very short
    g=np.random.default_rng(seed); t=np.clip(T(n)-at,0,None); on=T(n)>=at; o=np.zeros((2,n)); R=np.array([1,1.59,2.14,2.65,3.16,3.93,4.77,5.42,6.63,7.9])*base
    for i,f in enumerate(R):
        d=dec*(R[0]/f)**.55*g.uniform(.7,1.3); a=g.uniform(.5,1)*(.8**i)*(bright if i>3 else 1); q=g.uniform(-.5,.5); p=g.uniform(0,6.28); x=np.sin(2*np.pi*f*g.uniform(.985,1.015)*t+p)*np.exp(-t/d)*(1-np.exp(-t/.0006))*on*a; o+=np.stack([x*np.cos((q+1)*np.pi/4),x*np.sin((q+1)*np.pi/4)])
    return o*.35
