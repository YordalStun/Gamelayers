# Forest ambience: one loop per screen, and the sound for every draft clip. All sources are public-domain recordings from the Internet Archive.
import numpy as np,subprocess,sys,os,wave
from scipy import signal
SR=48000; RAW='dl/snd/raw/'; g=np.random.default_rng(3)
def load(i,a,n):
    x=np.frombuffer(subprocess.run(['ffmpeg','-v','error','-ss',str(a),'-t',str(n),'-i',f'{RAW}{i}.mp3','-ac','2','-ar',str(SR),'-f','f32le','-'],capture_output=True).stdout,np.float32).reshape(-1,2).T.astype(np.float64); return x
def filt(x,lo=None,hi=None,o=2):
    if lo: x=signal.sosfiltfilt(signal.butter(o,lo,'hp',fs=SR,output='sos'),x,axis=-1)
    if hi: x=signal.sosfiltfilt(signal.butter(o,hi,'lp',fs=SR,output='sos'),x,axis=-1)
    return x
db=lambda v:10**(v/20)
def kw(x):      # K-weighted loudness, as streaming services measure it
    b1,a1=[1.53512485958697,-2.69169618940638,1.19839281085285],[1,-1.69065929318241,.73248077421585]; b2,a2=[1,-2,1],[1,-1.99004745483398,.99007225036621]; y=signal.lfilter(b2,a2,signal.lfilter(b1,a1,x)); n=int(.4*SR); P=np.array([(y[:,i:i+n]**2).mean(1).sum() for i in range(0,max(1,y.shape[1]-n),n//4)]); P=P[P>1e-7] if (P>1e-7).any() else P; m=P.mean(); P=P[P>m*.1]; return -.691+10*np.log10(P.mean()+1e-12)
def lvl(x,t): return x*db(t-kw(x))
def tame(x,k=5.):      # soften sudden loud spikes, keep the character
    e=np.sqrt(signal.sosfiltfilt(signal.butter(1,3,fs=SR,output='sos'),(x**2).mean(0)).clip(1e-12)); p=np.abs(x).max(0); G=np.minimum(1,(k*e/(p+1e-9)))**.6; n=int(.004*SR); G=-signal.convolve(-np.array(G),np.hanning(n)/np.hanning(n).sum(),'same'); return x*G
from scipy.ndimage import maximum_filter1d,uniform_filter1d
def lim(x,top):        # nothing gets louder than this; looks ahead so pops stay round, not clipped
    p=maximum_filter1d(np.abs(x).max(0),int(.012*SR)); G=np.minimum(1,db(top)/(p+1e-9)); G=-maximum_filter1d(-G,int(.02*SR)); return x*uniform_filter1d(G,int(.010*SR))
LEN=28; XF=3.
def loop(x):        # seamless loop: the tail melts into the start
    n,f=int(LEN*SR),int(XF*SR); w=np.sqrt(np.linspace(0,1,f)); y=x[:,:n].copy(); y[:,:f]=x[:,:f]*w+x[:,n:n+f]*w[::-1]; return y
def beds():
    N=LEN+XF+.3; B={}
    B['lib']=lvl(tame(filt(load('aporee_72289_84417',62,N),260,None)),-29)                                               # birdsong and a light breeze
    B['game']=lvl(filt(load('aporee_32095_36863',100,N),170,9000),-30)                                                         # deeper in: a small stream, one bird
    cr=filt(load('aporee_25828_29895',40,N),3600,None,4); cr=lim(cr,20*np.log10(cr.std())+9)        # crickets only, without the pops
    B['match']=lim(filt(load('aporee_43984_50047',29,N),190,None)*db(-2),-27)+lvl(filt(load('aporee_27288_31439',200,N),110,2600),-41)+lvl(cr,-40)                                             # night: a far owl, faint crickets
    fire=tame(filt(load('aporee_27776_32009',14,N),110,None),9.); fire=fire+.75*filt(fire,1400,None); B['crew']=lim(lvl(fire,-25)*db(3.5),-8.5)+lvl(filt(load('aporee_40321_46050',150,N),120,900),-40)+lvl(cr,-41)      # campfire: pops and snaps close by, a low flame, crickets far off
    B['set']=lvl(filt(load('aporee_51715_59066',207,N),110,7000),-34)+lvl(filt(load('aporee_16307_18909',12,N),2500,None),-45)           # sunny glade: soft wind in the pines
    return {k:loop(v) for k,v in B.items()}
def sweep(x,f0,f1,wd=.9):       # moving band: how a gust or a passing tree sounds
    f,t,S=signal.stft(x,SR,nperseg=1024); u=np.linspace(0,1,S.shape[-1]); c=np.log2(f0)+(np.log2(f1)-np.log2(f0))*u; M=np.exp(-.5*((np.log2(f+20)[:,None]-c[None])/wd)**2); return signal.istft(S*M,SR,nperseg=1024)[1]
SRC={}
def src(k):
    if k not in SRC: SRC[k]=dict(gust=lambda:load('aporee_51715_59066',151,9),leaf=lambda:load('aporee_18579_21581',30,20),fire=lambda:load('aporee_27776_32009',38,14))[k]()
    return SRC[k]
def fx(out,k,at,dur,level,f0,f1,peak=.45,pan=(0,0),wd=.9):    # one movement: which recording, when, how long, how loud
    n=int(dur*SR); a=int(g.uniform(0,src(k).shape[1]-n-1)); x=sweep(src(k)[:,a:a+n],f0,f1,wd)[:,:n]; u=np.linspace(0,1,x.shape[1]); e=np.where(u<peak,.5-.5*np.cos(np.pi*u/peak),.5+.5*np.cos(np.pi*(u-peak)/(1-peak)))**1.3; p=pan[0]+(pan[1]-pan[0])*u; x=x/np.sqrt((x**2).mean()+1e-12)*db(level)*e*np.stack([np.cos((p+1)*np.pi/4),np.sin((p+1)*np.pi/4)])*1.41; i=int(at*SR); m=min(x.shape[1],out.shape[1]-i); out[:,max(0,i):i+m]+=x[:,max(0,-i):m]
def muffle(x,at,w):     # a trunk slides between you and the forest
    t=np.arange(x.shape[1])/SR; k=np.exp(-((t-at)/w)**2); return x*(1-k)+filt(x,None,520)*k*.75
S_=lambda x:np.clip(x,0,1)**2*(3-2*np.clip(x,0,1))
# what you hear while each change happens; t0 = start of the move, d = its length
def moves(n,y,t0,d,back):
    if n=='lib_set':
        if not back: fx(y,'leaf',t0-.05,1.3,-41,2600,5200,.35,(-.5,.4)); fx(y,'gust',t0+d*.42,d*.5,-31,420,900,.5,(.7,-.7)); return muffle(y,t0+d*.62,.22)
        fx(y,'gust',t0,d,-31,800,420,.45,(-.7,.7)); return muffle(y,t0+d*.45,.16)
    if n=='lib_game': fx(y,'leaf',t0,d,-30,1500,4200,.5,(.6,-.6) if not back else (-.6,.6)); fx(y,'gust',t0+.1,d*.9,-35,350,700)
    if n=='game_match': fx(y,'gust',t0,d*1.1,-34,900 if not back else 260,260 if not back else 900,.4)
    if n=='lib_crew':
        for j,p in enumerate((.26,.52,.76)): s=1 if not back else -1; fx(y,'gust',t0+d*p-.24,.48,-29-j,380,820,.5,(.8*s,-.8*s)); y=muffle(y,t0+d*p,.075)
    if n=='game_crew': fx(y,'gust',t0-.1,d*1.05,-30,1800,500,.5,(-.3,.3),1.3)
    if n=='match_crew': fx(y,'gust',t0+d*.42,.55,-24,130,420,.28,(0,0),1.1); fx(y,'fire',t0+d*.45,d*.8,-27,1800,3200,.25,(0,0),2.)
    if n=='crew_match': fx(y,'fire',t0-.05,d,-24,1500,4200,.45,(-.2,.2),2.); fx(y,'gust',t0+.1,d*.8,-32,240,700,.5)
    if n=='game_set': fx(y,'gust',t0,d,-31,400,2400,.5,(-.4,.4),1.2)
    if n=='match_set': fx(y,'leaf',t0,d*.85,-31,3800,1300,.4,(0,0),1.); fx(y,'gust',t0+.2,d*.8,-35,350,900)
    if n=='crew_set': fx(y,'leaf',t0,d*1.05,-25,1300,3800,.45,(-.9,.9) if not back else (.9,-.9),1.2); fx(y,'gust',t0,d,-28,300,800,.45,(-.8,.8) if not back else (.8,-.8))
    return y
def clip(n,B,seq):
    A,Z=n.split('_'); T=sum(d for _,d in seq); N=int(round(T*SR)); t=np.arange(N)/SR; m=np.zeros(N); at=0; ev=[]
    for k,d in seq:
        u=(t-at)/d; inn=(u>=0)&(u<1)
        if k=='f': m[inn]=S_((u[inn]-.18)/.68); ev.append((at,d,0))
        if k=='b': m[inn]=1
        if k=='r': m[inn]=1-S_((u[inn]-.14)/.68); ev.append((at,d,1))
        at+=d
    off={'game_match':12.,'match_crew':8.,'match_set':8.,'crew_match':0.}.get(n,2.); idx=(np.arange(N)+int(off*SR))%int(LEN*SR); a=B[A][:,idx]; z=B[Z][:,(idx+int(5*SR))%int(LEN*SR)]; y=a*np.cos(m*np.pi/2)+z*np.sin(m*np.pi/2)
    for t0,d,bk in ev: y=moves(n,y,t0,d,bk)
    f=int(.30*SR); pre=B[A][:,(np.arange(-f,0)+int(off*SR))%int(LEN*SR)]; w=np.linspace(0,1,f); y[:,-f:]=y[:,-f:]*np.sqrt(1-w)+pre*np.sqrt(w); return y      # end meets the start, so the video can loop
def splash(B,T=2.95):
    N=int(T*SR); t=np.arange(N)/SR; y=B['lib'][:,int(6*SR):int(6*SR)+N]*S_((t-.3)/1.9)*1.0; fx(y,'gust',.1,2.3,-33,350,1400,.55,(-.4,.4),1.2); fx(y,'leaf',1.0,.8,-40,2600,4800,.6,(-.3,.2)); return y*np.clip((T-t)/.35,0,1)
def write(p,y):
    y=lim(y,-8.5); pk=np.abs(y).max(); w=wave.open(p,'wb'); w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR); w.writeframes((y.T*32767).astype('<i2').tobytes()); w.close(); return pk
if __name__=='__main__':
    os.makedirs('snd',exist_ok=True); B=beds(); import pages as P, compose as C
    for k,v in B.items(): pk=write(f'snd/bed_{k}.wav',v); j=np.abs(v[:,0]-v[:,-1]).max(); print(f'{k:6s} loudness {kw(v):.1f}  peak {20*np.log10(pk):.1f}dB  seam {j:.4f}')
    Q={n:P.seq(n) for n in P.D}; 
    if len(sys.argv)>1: Q={}
    Q['lib_set']=[(dict(lib='a',open='f',set='b',close='r')[k],d) for k,d in C.SEQ]; print(Q['lib_set'])
    for n,q in Q.items(): y=clip(n,B,q); pk=write(f'snd/{n}.wav',y); print(f'{n:11s} {y.shape[1]/SR:.2f}s loudness {kw(y):.1f} peak {20*np.log10(pk):.1f}dB')
    y=splash(B); print('splash peak',write('snd/splash.wav',y),kw(y))
