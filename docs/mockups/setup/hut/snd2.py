# The sound for film2.py: forest, steps, door, fire, soft warm notes and one button tap.     snd2.py yes|no
import sys,os,math,wave,re,subprocess,numpy as np; H0=os.path.dirname(os.path.abspath(__file__))+'/'; sys.path.insert(0,H0+'../setup'); from synth import *; from scipy.interpolate import interp1d
WHO=sys.argv[1]; src=open(H0+'film2.py').read().split("def panels(t)")[0]; T0=T; exec(src.replace("WHO=A[0] if A[0] in('yes','no') else 'yes'",f"WHO='{WHO}'").replace('os.path.abspath(__file__)',repr(os.path.abspath(__file__)))); K=T; T=T0; LEN=K['end']; N=int(LEN*SR); n=N*OS; t=T(n); tb=T(N,SR); g=np.random.default_rng(12); nt=lambda s:440*2**((({'C':0,'D':2,'E':4,'F':5,'G':7,'A':9,'B':11}[s[0]]+('#' in s)+12*(int(s[-1])+1))-69)/12)
Q=np.load(H0+'walk2.npy')[:626]; ST=np.load(H0+'stops.npy'); US=Q[ST,5]; OX,OY,HD,FZ=np.load(H0+'hut.npy'); LEG=[('l1','pc',0,1),('l2','crew',1,2),('l3','code',2,3),('l4','inn',3,4)] if WHO=='yes' else []
def where(x):
    if WHO=='no': return US[2]
    u=US[0]
    for a,b,i,j in LEG:
        if x>=K[a]: u=US[i]+(US[j]-US[i])*ease((x-K[a])/(K[b]-K[a]))
    return u
tt=np.arange(0,LEN,.01); uu=np.array([where(x) for x in tt]); ly=(Q[:,0]-OX)*math.sin(HD)+(Q[:,1]-OY)*math.cos(HD); yy=np.interp(uu,Q[:,5],ly); at=lambda v:np.interp(tb,tt,v); inside=S((yy+1.0)/1.5); opened=S((tt-K['door']-.1)/.8) if WHO=='yes' else tt*0
def rd(f): w=wave.open(f); x=np.frombuffer(w.readframes(w.getnframes()),np.int16).reshape(-1,2).T/32768.; w.close(); return x
o=np.zeros((2,N)); wet=np.zeros((2,N))
def put(x,when,a,p=0.,w=.25):      # drops a short sound into the track
    i=int(when*SR); q=(p+1)*np.pi/4; x=x*np.array([[math.cos(q)],[math.sin(q)]])*1.414*a; m=min(x.shape[1],N-i)
    if i>=0 and m>0: o[:,i:i+m]+=x[:,:m]; wet[:,i:i+m]+=x[:,:m]*w
bnd=lambda x,a,b:signal.sosfiltfilt(signal.butter(2,[a,b],'bp',fs=SR,output='sos'),x,axis=-1); two=lambda x:np.stack([x,x])
# forest outside, muffled through the walls
b=rd(H0+'../forest/snd/bed_lib.wav'); b=np.tile(b,(1,int(np.ceil(N/b.shape[1]))))[:,:N]; mu=signal.sosfilt(signal.butter(2,520,'lp',fs=SR,output='sos'),b,axis=1); I=at(inside); bed=b*(1-I)*.80+mu*I*.40
if WHO=='yes': M_=S((tb-K['main']+.2)/1.3); bed=bed*(1-M_)+b*M_*.62
# fire: a low soft breath and now and then a dull pop. nothing hissy
fk=np.load(H0+'flick.npy'); near=np.clip(1-(4.3-yy)/9.5,0,1)**2*(.10+.90*np.maximum(inside,opened*.5)); near=near*(1-S((tt-K['main']+.2)/1.2)); nz=g.normal(size=(2,N)); f=bnd(nz,55,240)*1.0+bnd(nz[::-1],240,620)*.34; f*=(.72+.5*np.interp(tb*30%300,np.arange(300),fk)-.5)[None]; f*=.80+.35*np.interp(tb,np.arange(0,LEN+1,.35),g.random(len(np.arange(0,LEN+1,.35)))); fire=f/f.std()*.034*at(near)
if WHO=='yes':
    x=K['door']+.8
    while x<K['main']: x+=g.exponential(.62)+.09; k=clack(int(.25*HR),.002,int(g.integers(1e6)),g.uniform(330,900),g.uniform(.008,.026),.5); put(down(k),x,.05*g.uniform(.25,1.)**1.5*float(np.interp(x,tt,near)),g.uniform(-.45,-.05),.5)
# steps, one every 80 cm
def thud(f,d,a): u=np.arange(int(.35*SR))/SR; return two(np.sin(2*np.pi*(f*u+f*.5*.02*(1-np.exp(-u/.02))))*np.exp(-u/d)*(1-np.exp(-u/.004)))*a
steps=[]
if WHO=='yes':
    dd=np.interp(uu,[US[0],US[2],US[2]+1.5,US[3]-1.6,US[3],US[4]],np.cumsum([0,(US[2]-US[0])/.8,1.5/1.0,(US[3]-US[2]-3.1)/1.22,1.6/.85,(US[4]-US[3])/.7])); w0=np.diff(np.floor(dd+.4))      # longer strides where we walk faster
    
    for k,i in enumerate(np.where(w0>0)[0]):
        y=yy[i]; v=(uu[min(i+4,len(uu)-1)]-uu[max(i-4,0)])/.08; a=.45+.55*min(1,v/2.2); p=(-.16,.16)[k%2]; steps.append(round(float(tt[i]),2))
        if y>-1.35: put(down(clack(int(.4*HR),.003,300+k,g.uniform(120,160),.040,.18)),tt[i],.150*a,p,.5); put(thud(74,.050,1.),tt[i],.15*a,p,.4)
        elif y>-2.3: put(down(clack(int(.3*HR),.003,300+k,g.uniform(260,320),.018,.2)),tt[i],.05*a,p); put(thud(88,.035,1.),tt[i],.10*a,p)
        else:
            m=int(.26*SR); e=np.zeros(m)
            for q in range(5): c=g.uniform(.015,.13); e+=np.exp(-((np.arange(m)/SR-c)/g.uniform(.006,.018))**2)*g.uniform(.3,1)
            put(bnd(g.normal(size=(2,m+800)),420,1900)[:,400:400+m]*e,tt[i],.016*a,p,.1); put(thud(70,.045,1.),tt[i],.085*a,p,.1)
if WHO=='yes':      # the door: latch, a slow low creak, a soft stop
    D=K['door']; put(down(clack(int(.3*HR),.003,71,640,.020,.4)),D+.02,.07,.02,.4); m=int(.92*SR); u=np.arange(m)/SR; r=np.interp(u,[0,.25,.6,.92],[31,44,38,24])*(1+.05*np.interp(u,np.arange(0,1,.05),g.normal(size=20))); ph=np.cumsum(r)/SR; im=np.zeros(m); im[1:]=(np.diff(np.floor(ph))>0)*(g.uniform(.5,1.,m-1)); x=sum(signal.lfilter([1],[1,-2*math.exp(-math.pi*bw/SR)*math.cos(2*math.pi*fq/SR),math.exp(-2*math.pi*bw/SR)],im)*q for fq,bw,q in((235,38,.9),(388,45,1.),(610,60,.45),(905,90,.2))); x=signal.sosfilt(signal.butter(2,1500,'lp',fs=SR,output='sos'),x)*np.sin(np.pi*np.clip(u/.90,0,1))**1.2; put(two(x/np.abs(x).max()),D+.08,.040,.04,.6); put(down(clack(int(.4*HR),.003,73,150,.05,.15)),K['l3']-.06,.10,.05,.5)
# notes: the same soft glow as the logo
def glow(when,names,a,d,att=.05,cut=1300,v=0.):
    m=min(int((d*4.5+.5)*HR),n-int(when*HR)); 
    if m<100: return
    u=np.arange(m)/HR; e=(1-np.exp(-u/att))*np.exp(-u/d)*a*(1-S((u-u[-1]+.4)/.4)); x=sum(saws(nt(s),m,5,8,.8,3,.9,seed=int(when*97)+i) for i,s in enumerate(names))/len(names)**.6*.55; y=lp(x,230+cut*np.exp(-u/(d*.5)),.05); y=y*(1-v)+vowel(x,.5)*v*1.3; y=down(y*e); i=int(when*SR); m=min(y.shape[1],N-i); o[:,i:i+m]+=y[:,:m]*.55; wet[:,i:i+m]+=y[:,:m]*.75
def pad(a_,b_,names,a,seed=0,c0=260,c1=900,v=.5):      # a chord that opens while we walk
    i=int(a_*HR); m=min(int((b_-a_)*HR),n-i); u=np.arange(m)/m; e=np.sin(np.pi*np.clip(u,0,1)**1.15)**1.4*a; x=sum(saws(nt(s),m,6,12,.95,5,.4,seed=900+seed+q) for q,s in enumerate(names))/len(names)**.6*.5; y=lp(x,c0+c1*np.sin(np.pi*u)**2,.05); y=down((y*(1-v)+vowel(x,.2+.6*u)*v*1.4)*e); i//=OS; m=min(y.shape[1],N-i); o[:,i:i+m]+=y[:,:m]*.35; wet[:,i:i+m]+=y[:,:m]*.9
tap=rd(H0+'../setup/ui/A_c.wav'); tick=rd(H0+'../setup/ui/A_h.wav'); tp=lambda x:put(tap,x-.004,1.15,0,0); tk=lambda x:put(tick,x,1.5,0,0)
if WHO=='yes':
    pad(K['l1'],K['pc']+.6,['D2','A2','E3'],.55,1); glow(K['pc']-.55,['D3','A3','E4'],.34,1.1); pad(K['l2'],K['crew']+.8,['G2','D3','A3'],.55,2); glow(K['crew']-.6,['G2','D3','B3','F#4'],.40,1.6)
    glow(K['door']+.12,['D2','A2','F#3'],.46,1.8,.25); pad(K['door']+.3,K['code']+1.6,['D2','A2','D3','F#3','B3'],1.0,3,280,1250,.55); glow(K['code']-.5,['G2','D3','F#3','B3'],.44,1.9,.10)
    c=K['code']; glow(c+2.25,['A3','D4'],.22,.7,.02); glow(c+2.42,['F#4'],.16,.8,.02); glow(K['acc']+.1,['E3','B3'],.18,.9)
    pad(K['l4'],K['inn']+1.4,['G2','D3','A3','B3'],.80,4,280,1100,.6); glow(K['inn']-.42,['D2','A2','D3','F#3','A3','E4'],.80,2.4,.06,1700,.25); pad(K['inn']-.3,K['main']+.8,['D3','F#3','A3','D4'],.50,5,300,900,.8); glow(K['main']+.65,['D3','A3','E4'],.40,1.5,.12)
    for x in('l1','l2','door','acc','l4','main'): tp(K[x]-.12)
    for x in(K['l1']-.72,K['l2']-.72,K['door']-.72,K['acc']-.72,K['l4']-.72,K['main']-.77): tk(x)
else:
    glow(.0,['G2','D3','B3'],.22,1.6); tk(2.78); tp(K['up']-.08); pad(K['up'],K['main']+2.2,['D2','A2','D3','F#3','A3'],1.05,3,280,1500,.6); glow(K['main']+.55,['D3','A3','E4'],.42,1.6,.12)
r=room(hp(wet,130),2.6,4300,.5,.014)+0; r2=room(hp(wet,150),.9,3300,.5,.006,4); I2=I[None]; y=o+r*.42*(1-.55*I2)+r2*.40*I2; y=hp(y,32); y=soft=warm(glue(y,-20,1.6),1.1,.02)
y=y*.85+bed*.46+fire; y*=S(tb/.35)*(1-S((tb-LEN+.75)/.72))
def save(y,f): q=wave.open(f,'wb'); q.setnchannels(2); q.setsampwidth(2); q.setframerate(SR); q.writeframes((np.clip(y,-1,1).T*32767+g.uniform(-.5,.5,(y.shape[1],2))).astype(np.int16).tobytes()); q.close()
loud=lambda f:float(re.findall(r'I:\s+(-?[\d.]+) LUFS',subprocess.run(['ffmpeg','-hide_banner','-i',f,'-af','ebur128','-f','null','-'],capture_output=True,text=True).stderr)[-1]); f=H0+f'{WHO}.wav'; save(y,f)
for _ in range(2): y=ceiling(y*10**((-19.0-loud(f))/20),.80); save(y,f)
d=np.abs(np.diff(y.mean(0))); print(WHO,'loudness',loud(f),'peak',round(20*math.log10(np.abs(y).max()),1),'dB, biggest jump',round(float(d.max()),3),'at',round(float(d.argmax()/SR),2),'steps',steps)
rm=lambda a,b:round(20*math.log10(np.sqrt((y[:,int(a*SR):int(b*SR)]**2).mean())+1e-9),1); print('level every 3 s',[rm(a,a+3) for a in np.arange(0,LEN-2.9,3)])
