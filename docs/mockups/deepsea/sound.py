# Deep Sea sound: all made from scratch from smooth low tones, round bubbles, whale calls and a slow hull creak. No noise layer, so no hiss.   sound.py beds | clips
import os,sys,numpy as np,subprocess,wave
from scipy import signal
src=open('../forest/sound.py').read().split('def beds()')[0].replace("RAW='dl/","RAW='../forest/dl/"); exec(src); LEN=30; N=int((LEN+XF+.3)*SR); g=np.random.default_rng(21); from scipy.signal import fftconvolve
T_=lambda n:np.arange(n)/SR
def noise(n,lo,hi,o=2): return filt(g.normal(size=(2,n)),lo,hi,o)
def slow(n,per,a=0.,b=1.,seed=None): r=np.random.default_rng(seed if seed is not None else int(g.integers(1e9))); k=max(4,int(n/SR/per)+3); y=np.interp(np.arange(n)/SR/per,np.arange(k),r.random(k)); return a+(b-a)*signal.sosfiltfilt(signal.butter(1,2/per,fs=SR,output='sos'),y)
def pan(x,p): a=(p+1)*np.pi/4; return np.stack([x*np.cos(a),x*np.sin(a)])
_r=T_(int(4.5*SR)); IR=np.random.default_rng(2).normal(size=(2,len(_r)))*np.exp(-_r*1.5); IR=filt(IR,70,1500); IR/=np.sqrt((IR**2).sum(1,keepdims=True))
def wet(x,k): n=x.shape[1]; return x*(1-k)+np.stack([fftconvolve(x[c],IR[c])[:n] for c in(0,1)])*k
def bubble(f,d,rise): n=int(d*7*SR); t=T_(n); a=.007; return np.sin(2*np.pi*(f*t+f*rise*t*t/2))*np.exp(-t/d)*np.where(t<a,.5-.5*np.cos(np.pi*t/a),1.)      # soft start: no click
def bubbles(n,rate,f0,f1,amp=1.,burst=1,env=None):        # a real bubble is a short round note that slides up
    o=np.zeros((2,n)); k=g.poisson(rate*n/SR)
    for _ in range(k):
        at=g.uniform(0,n/SR); p=g.uniform(-.7,.7); f=np.exp(g.uniform(np.log(f0),np.log(f1)))
        if env is not None and g.random()>env(at): continue
        for j in range(g.integers(1,burst+1)):
            q=f*g.uniform(.8,1.3); b=bubble(q,min(.11,22/q)*g.uniform(.8,1.4),g.uniform(1.5,5)); i=int((at+j*g.uniform(.07,.16))*SR); e=min(n,i+len(b))
            if i<n: o[:,i:e]+=pan(b[:e-i]*amp*g.uniform(.25,1.)**1.5*(400/q)**.6,p)
    return o
def deep(n,fs,per=7.,seed=0):      # the sea itself: soft low tones that swell in and out, no hiss at all
    r=np.random.default_rng(seed+50); o=np.zeros((2,n)); t=T_(n)
    for f in fs:
        for d in(-.23,.0,.19): o+=pan(np.sin(2*np.pi*(f*(1+d*.008))*t+r.uniform(0,6.28)+.5*slow(n,per*1.7,-1,1,int(r.integers(1e9))))*slow(n,per,.12,1.,int(r.integers(1e9)))*(70/f)**.7,r.uniform(-.7,.7))
    return nrm(o)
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
    B['lib']=lvl(deep(N,(87.3,130.8,174.6,261.6),6.,1),-35)+lim(lvl(wet(bubbles(N,.8,300,900,1.,4),.35),-36),-19)
    B['game']=lvl(deep(N,(82.4,123.5,164.8,246.9),6.,2),-35)+lim(lvl(wet(bubbles(N,1.4,320,1000,1.,4),.3),-35),-18)
    cr=sum(filt(creak(N,a,d,f,p),None,520,2)*k for a,d,f,p,k in((6.1,2.6,150,-.4,1.),(20.6,2.9,125,.3,.9)))
    B['match']=lvl(deep(N,(55.,82.4,110.,146.8),8.,3),-35)+lim(lvl(filt(wet(cr,.85),None,600),-46),-26)+lvl(wet(whale(N,11.,((98,87,5.),),0,1.),.85),-43)+lim(lvl(wet(bubbles(N,.22,250,600,1.,3),.5),-45),-25)
    B['crew']=lvl(deep(N,(49.,61.7,73.4,98.,146.8),3.5,4),-31)+lim(lvl(wet(bubbles(N,3.2,110,360,1.,4),.25),-32),-15)
    w=whale(N,3.,((210,330,1.9),(330,240,1.5),(250,420,2.2)),-.5)+whale(N,17.5,((180,150,2.4),(290,380,1.7),(380,230,2.6)),.5,.8)
    B['set']=lvl(deep(N,(73.4,110.,146.8,220.),8.,5),-35)+lvl(filt(wet(w,.88),None,900),-36)+lim(lvl(wet(bubbles(N,.4,350,900,1.,3),.4),-43),-24)
    return {k:loop(v[:,:N]) for k,v in B.items()}
def save(x,f): 
    x=np.clip(x,-.98,.98); w=wave.open(f,'wb'); w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR); w.writeframes((x.T*32767).astype('<i2').tobytes()); w.close()
def whoosh(n,at,d,f0,f1,level,p0=0.,p1=0.,wd=.8,pk=.45):       # a smooth swell of many gliding soft tones, never above 520 Hz
    m=int(d*SR); u=np.linspace(0,1,m); f0,f1=min(f0,430),min(f1,430); r=np.random.default_rng(int(f0+f1)); y=0
    for _ in range(26): k=2**r.uniform(-wd,wd*.35); f=np.minimum(f0*(f1/f0)**u*k*(1+.02*np.sin(2*np.pi*r.uniform(1,3)*u*d+r.uniform(0,6))),520); y=y+np.sin(2*np.pi*np.cumsum(f)/SR+r.uniform(0,6.28))*(120/f)**.5*(1+.5*np.sin(2*np.pi*r.uniform(1,4)*u*d+r.uniform(0,6)))
    e=np.where(u<pk,.5-.5*np.cos(np.pi*u/pk),.5+.5*np.cos(np.pi*(u-pk)/(1-pk)))**1.2; y=y/np.sqrt((y**2).mean())*e*db(level); a=(p0+(p1-p0)*u+1)*np.pi/4; o=np.zeros((2,n)); i=max(0,int(at*SR)); z=min(n,i+m); o[:,i:z]=(np.stack([np.cos(a),np.sin(a)])*y)[:,:z-i]; return wet(o,.25)
def rush(n,at,d,rate,f0,f1,level,pk=.5):
    x=bubbles(n,rate*n/SR/max(d,.1)*1.0,f0,f1,1.,2,env=lambda t:(np.sin(np.pi*np.clip((t-at)/d,0,1))**1.2)); return lim(x/(np.sqrt((x**2).mean()*n/SR/d)+1e-9)*db(level),level+13)
def tone(n,at,fs,d,level):
    o=np.zeros((2,n)); m=int(d*SR); u=np.linspace(0,1,m); i=int(at*SR); z=min(n,i+m)
    for j,f in enumerate(fs): y=np.sin(2*np.pi*f*T_(m)*(1+.0006*j))*np.sin(np.pi*u**.6)**1.5; o[:,i:z]+=pan(y[:z-i],-.6+1.2*j/max(1,len(fs)-1))
    return wet(o,.6)/len(fs)*db(level)
def blub(n,at,f,d,level): b=bubble(f,d,3.); o=np.zeros((2,n)); i=int(at*SR); z=min(n,i+len(b)); o[:,i:z]=pan(b[:z-i],0)*db(level); return o
def fx(name,n,t,d,bk):
    s=-1 if bk else 1; up=lambda a,b:(a,b) if not bk else (b,a)
    if name=='lib_set': return rush(n,t-.1,d+.35,46,260,1050,-28)+whoosh(n,t,d,120,330,-29)
    if name=='lib_game': return whoosh(n,t,d,180,320,-26,-.8*s,.8*s,1.)+rush(n,t,d,16,320,900,-34)
    if name=='game_match': return whoosh(n,t,d*1.1,*up(260,80),-25)+tone(n,t+.1,(55,82.5),d+.6,-29)
    if name=='lib_crew': return whoosh(n,t-.05,d+.15,*up(400,60),-23,0,0,1.)+rush(n,t,d*.7,20,280,800,-33)+tone(n,t+d*.35,(49,61.5),d,-26)
    if name=='game_crew': return tone(n,t,(196,293.7,392),d+.7,-27)+whoosh(n,t,d,110,260,-29)
    if name=='match_crew': return whoosh(n,t,d,70,190,-24,0,0,1.,.4)+rush(n,t+d*.5,d*.8,18,110,380,-28)
    if name=='crew_match': return whoosh(n,t,d,200,70,-24,-.3,.2,1.,.35)+rush(n,t,d*.7,18,110,380,-29)
    if name=='game_set': return whoosh(n,t,d,*up(140,400),-28)+tone(n,t+.1,(220,293.7,440),d+.6,-30)+rush(n,t,d,10,380,950,-36)
    if name=='match_set': return blub(n,t+.05,92,.20,-17)+blub(n,t+d*.45,128,.14,-22)+rush(n,t+d*.72,.5,22,300,950,-31)+whoosh(n,t,d,90,260,-29)
    if name=='crew_set': return whoosh(n,t-.05,d+.1,90,200,-22,-.9*s,.9*s,.9)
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
    n=int(2.9*SR); t=T_(n); y=B['game'][:,5*SR:5*SR+n]*S_((t-.2)/1.4)*(1-S_((t-2.05)/.5))*1.5+rush(n,.2,1.7,14,320,950,-32); save(lim(y,-9),'snd/splash.wav'); print('splash')
