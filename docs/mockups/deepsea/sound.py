# Deep Sea sound: made from scratch (bubbles, whale, hull, vent), plus one public-domain campfire recording, muffled, under the vent.   sound.py beds | clips
import os,sys,numpy as np,subprocess,wave
from scipy import signal
src=open('../forest/sound.py').read().split('def beds()')[0].replace("RAW='dl/","RAW='../forest/dl/"); exec(src); LEN=30; N=int((LEN+XF+.3)*SR); g=np.random.default_rng(21); from scipy.signal import fftconvolve
T_=lambda n:np.arange(n)/SR
def noise(n,lo,hi,o=2): return filt(g.normal(size=(2,n)),lo,hi,o)
def slow(n,per,a=0.,b=1.,seed=None): r=np.random.default_rng(seed if seed is not None else int(g.integers(1e9))); k=max(4,int(n/SR/per)+3); y=np.interp(np.arange(n)/SR/per,np.arange(k),r.random(k)); return a+(b-a)*signal.sosfiltfilt(signal.butter(1,2/per,fs=SR,output='sos'),y)
def pan(x,p): a=(p+1)*np.pi/4; return np.stack([x*np.cos(a),x*np.sin(a)])
_r=T_(int(4.5*SR)); IR=np.random.default_rng(2).normal(size=(2,len(_r)))*np.exp(-_r*1.5); IR=filt(IR,70,1500); IR/=np.sqrt((IR**2).sum(1,keepdims=True))
def wet(x,k): n=x.shape[1]; return x*(1-k)+np.stack([fftconvolve(x[c],IR[c])[:n] for c in(0,1)])*k
def bubble(f,d,rise): n=int(d*6*SR); t=T_(n); return np.sin(2*np.pi*(f*t+f*rise*t*t/2))*np.exp(-t/d)*np.minimum(1,t/.0015)
def bubbles(n,rate,f0,f1,amp=1.,burst=1,env=None):        # a real bubble is a short ringing note that slides up
    o=np.zeros((2,n)); k=g.poisson(rate*n/SR)
    for _ in range(k):
        at=g.uniform(0,n/SR); p=g.uniform(-.8,.8); f=np.exp(g.uniform(np.log(f0),np.log(f1)))
        if env is not None and g.random()>env(at): continue
        for j in range(g.integers(1,burst+1)):
            q=f*g.uniform(.8,1.3); b=bubble(q,min(.09,14/q)*g.uniform(.7,1.4),g.uniform(2,9)); i=int((at+j*g.uniform(.05,.13))*SR); e=min(n,i+len(b))
            if i<n: o[:,i:e]+=pan(b[:e-i]*amp*g.uniform(.2,1.)**1.5*(500/q)**.35,p)
    return o
def shrimp(n,rate):       # reefs really do crackle: thousands of tiny snapping shrimp
    x=np.zeros((2,n)); k=int(rate*n/SR); i=g.integers(0,n,k); a=g.lognormal(-1.2,.8,k); p=g.uniform(-1,1,k); x[0,i]+=a*(1-p); x[1,i]+=a*(1+p); return filt(x,1800,7500)
def whale(n,at,notes,p=0.,amp=1.):
    o=np.zeros((2,n)); t0=at
    for f0,f1,d in notes:
        m=int(d*SR); u=np.linspace(0,1,m); f=f0*(f1/f0)**(u**1.3)*(1+.012*np.sin(2*np.pi*4.6*u*d)*u); ph=2*np.pi*np.cumsum(f)/SR; e=np.sin(np.pi*u**.8)**1.2; y=sum(np.sin(ph*h)*a for h,a in((1,1.),(2,.35),(3,.14),(4,.05)))*e; i=int(t0*SR); z=min(n,i+m); o[:,i:z]+=pan(y[:z-i],p)*amp if i<n else 0; t0+=d+.35
    return o
def creak(n,at,d,f,p):     # old timber: a slow stick-slip that makes the hull ring
    m=int(d*SR); u=np.linspace(0,1,m); r=26+44*np.sin(np.pi*u)**2*(1+.2*np.sin(u*31)); ph=np.cumsum(r)/SR; x=np.diff(np.floor(ph),prepend=0)*np.sin(np.pi*u)**.8*(.6+.4*g.random(m)); y=0
    for k,q in((1.,1.),(1.62,.6),(2.41,.35),(3.7,.15)): b,a=signal.iirpeak(f*k,16,fs=SR); y=y+signal.lfilter(b,a,x)*q
    o=np.zeros((2,n)); i=int(at*SR); z=min(n,i+m); o[:,i:z]=pan(y[:z-i],p); return o/np.abs(o).max()
def nrm(x): return x/np.sqrt((x**2).mean())
def beds():
    B={}
    hum=lambda hi,per=5.,a=.55: nrm(noise(N,30,hi))*slow(N,per,a,1.)
    lap=nrm(noise(N,220,900))*slow(N,1.7,.05,1.)**2.2
    B['lib']=lvl(hum(260),-37)+lvl(lap,-36)+lim(lvl(wet(bubbles(N,1.1,420,1700,1.,5),.25),-37),-19)
    B['game']=lvl(hum(320),-38)+lim(lvl(shrimp(N,210),-37),-22)+lim(lvl(wet(bubbles(N,2.2,500,2300,1.,4),.2),-36),-18)
    cr=sum(creak(N,a,d,f,p)*k for a,d,f,p,k in((3.1,2.3,210,-.4,1.),(11.8,1.5,310,.5,.6),(18.6,2.7,175,.1,.9),(26.2,1.4,260,-.6,.5))); dr=whale(N,9.,((62,55,4.),),0,1.)
    B['match']=lvl(hum(150,7.),-38)+lim(lvl(wet(cr,.72),-41),-20)+lvl(wet(dr,.8),-45)+lim(lvl(wet(bubbles(N,.25,300,800,1.,3),.5),-46),-25)
    fire=filt(tame(filt(load('aporee_27776_32009',14,LEN+XF+.3),110,None),9.),None,1500); fire=np.pad(fire,((0,0),(0,max(0,N-fire.shape[1]))))[:,:N]
    B['crew']=lvl(nrm(noise(N,38,190))*slow(N,.6,.6,1.)*slow(N,4.,.6,1.),-33)+lim(lvl(fire,-32),-12)+lim(lvl(bubbles(N,17,130,620,1.,5),-32.5),-13)
    w=whale(N,3.,((210,330,1.9),(330,240,1.5),(250,520,2.2)),-.5)+whale(N,17.5,((180,150,2.4),(290,420,1.7),(420,230,2.6)),.5,.8)
    B['set']=lvl(hum(210,6.),-38)+lvl(filt(wet(w,.88),None,1100),-36)+lim(lvl(wet(bubbles(N,.5,600,1900,1.,3),.4),-43),-24)
    return {k:loop(v[:,:N]) for k,v in B.items()}
def save(x,f): 
    x=np.clip(x,-.98,.98); w=wave.open(f,'wb'); w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR); w.writeframes((x.T*32767).astype('<i2').tobytes()); w.close()
def whoosh(n,at,d,f0,f1,level,p0=0.,p1=0.,wd=.8,pk=.45):
    m=int(d*SR); x=g.normal(size=m+SR); f,t,S=signal.stft(x,SR,nperseg=1024); u=np.linspace(0,1,S.shape[1]); c=np.log2(f0)+(np.log2(f1)-np.log2(f0))*u; M=np.exp(-.5*((np.log2(f+20)[:,None]-c[None])/wd)**2); y=signal.istft(S*M,SR,nperseg=1024)[1][:m]; u=np.linspace(0,1,m); e=np.where(u<pk,.5-.5*np.cos(np.pi*u/pk),.5+.5*np.cos(np.pi*(u-pk)/(1-pk)))**1.4; y=y/np.sqrt((y**2).mean())*e*db(level); a=(p0+(p1-p0)*u+1)*np.pi/4; o=np.zeros((2,n)); i=max(0,int(at*SR)); z=min(n,i+m); o[:,i:z]=(np.stack([np.cos(a),np.sin(a)])*y)[:,:z-i]; return o
def rush(n,at,d,rate,f0,f1,level,pk=.5):
    x=bubbles(n,rate*n/SR/max(d,.1)*1.0,f0,f1,1.,2,env=lambda t:(np.sin(np.pi*np.clip((t-at)/d,0,1))**1.2)); return lim(x/(np.sqrt((x**2).mean()*n/SR/d)+1e-9)*db(level),level+13)
def tone(n,at,fs,d,level):
    o=np.zeros((2,n)); m=int(d*SR); u=np.linspace(0,1,m); i=int(at*SR); z=min(n,i+m)
    for j,f in enumerate(fs): y=np.sin(2*np.pi*f*T_(m)*(1+.0006*j))*np.sin(np.pi*u**.6)**1.5; o[:,i:z]+=pan(y[:z-i],-.6+1.2*j/max(1,len(fs)-1))
    return wet(o,.6)/len(fs)*db(level)
def blub(n,at,f,d,level): b=bubble(f,d,3.); o=np.zeros((2,n)); i=int(at*SR); z=min(n,i+len(b)); o[:,i:z]=pan(b[:z-i],0)*db(level); return o
def fx(name,n,t,d,bk):
    s=-1 if bk else 1
    if name=='lib_set': return rush(n,t-.1,d+.35,170,350,2600,-30)+whoosh(n,t,d,300,1100,-32)
    if name=='lib_game': return whoosh(n,t,d,380,900,-27,-.8*s,.8*s,1.)+whoosh(n,t+.1,d*.9,1500,3200,-39,-.9*s,.9*s,.7)+rush(n,t,d,30,500,1800,-34)
    if name=='game_match': return whoosh(n,t,d*1.1,420 if not bk else 110,110 if not bk else 420,-27)+tone(n,t+.1,(55,82.5),d+.6,-30)
    if name=='lib_crew': return whoosh(n,t-.05,d+.15,900 if not bk else 90,90 if not bk else 900,-23,0,0,1.)+rush(n,t,d*.7,60,400,1900,-31)+tone(n,t+d*.35,(41,61.5),d,-26)
    if name=='game_crew': return tone(n,t,(196,293.7,392,587.3),d+.7,-27)+whoosh(n,t,d,260,520,-32)
    if name=='match_crew': return whoosh(n,t,d,90,260,-24,0,0,1.,.4)+rush(n,t+d*.5,d*.8,60,130,600,-27)
    if name=='crew_match': return whoosh(n,t,d,300,100,-26,-.3,.2,1.,.35)+rush(n,t,d*.7,60,130,650,-27)
    if name=='game_set': return whoosh(n,t,d,300 if not bk else 1500,1500 if not bk else 300,-29)+tone(n,t+.1,(293.7,440,587.3),d+.6,-31)+rush(n,t,d,22,600,2200,-35)
    if name=='match_set': return blub(n,t+.05,92,.20,-17)+blub(n,t+d*.45,128,.14,-22)+rush(n,t+d*.72,.5,70,500,2400,-28)+whoosh(n,t,d,120,420,-31)
    if name=='crew_set': return whoosh(n,t-.05,d+.1,130,260,-22,-.9*s,.9*s,.9)+whoosh(n,t+.1,d*.8,500,900,-34,-.9*s,.9*s)
S_=lambda x:np.clip(x,0,1)**2*(3-2*np.clip(x,0,1))
def clip(name,B,seq):
    a,b=name.split('_'); n=int(round(sum(d for _,d in seq)*SR)); t=T_(n); m=np.zeros(n); at=0; X=np.zeros((2,n))
    for s,d in seq:
        if s=='f': m=m+S_((t-at-.1*d)/(.8*d)); X+=fx(name,n,at,d,False)
        if s=='b': m=m-S_((t-at-.1*d)/(.8*d)); X+=fx(name,n,at,d,True)
        at+=d
    o=4*SR; y=B[a][:,o:o+n]*np.cos(m*np.pi/2)+B[b][:,o:o+n]*np.sin(m*np.pi/2)+X; e=np.minimum(1,np.minimum(t/.12,(t[-1]-t)/.12)); return lim(y*e,-9)
if __name__=='__main__':
    os.makedirs('snd',exist_ok=True); B=beds()
    for k,v in B.items(): save(v,f'snd/bed_{k}.wav'); print(k,'loudness %.1f'%kw(v),'peak %.1f'%(20*np.log10(np.abs(v).max())),'length',v.shape[1]/SR,'join %.4f'%np.abs(v[:,0]-v[:,-1]).max())
    import re; s=open('moves.py').read(); MV={}; exec('MV='+re.sub(r'\((\w+),([\d.]+),([\d.]+)\)',r'(None,\2,\3)',re.search(r'MV=(dict\(.*\))',s).group(1))); q=re.search(r'def seq\(n\):(.*)',s).group(1).strip(); ns=dict(MV=MV); exec('def seq(n): '+q,ns)
    for k in MV: y=clip(k,B,ns['seq'](k)); save(y,f'snd/{k}.wav'); print(k,round(y.shape[1]/SR,2),'loudness %.1f'%kw(y),'peak %.1f'%(20*np.log10(np.abs(y).max())))
    n=int(2.9*SR); t=T_(n); y=B['game'][:,5*SR:5*SR+n]*S_((t-.2)/1.4)*(1-S_((t-2.05)/.5))*1.5+rush(n,.2,1.7,34,500,2300,-32); save(lim(y,-9),'snd/splash.wav'); print('splash')
