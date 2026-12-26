# The sounds a theme brings along: a loop for every page, and one for every way between two pages.   make.py forest|deep-sea <out>
# Forest: the approved ambience, with the soft campfire of the first setup, and ways made of soft low air, single leaves and dull pops. No steady noise, so nothing hisses.
import os,sys,re,subprocess,numpy as np
from scipy import signal
os.chdir(os.path.dirname(os.path.abspath(__file__))+'/../sea'); src=open('sound.py').read().split("if __name__=='__main__'")[0]; exec(src)
WHO,OUT=sys.argv[1:3]; FULL=dict(lib='library',game='game',match='match',crew='crew',set='settings')
def rd(f): x=np.frombuffer(subprocess.run(['ffmpeg','-v','error','-i',f,'-ac','2','-ar','48000','-f','f32le','-'],capture_output=True).stdout,np.float32).reshape(-1,2).T.astype(np.float64); return x
def m4a(f,x,rate='112k'):
    t_=OUT+'/_s.wav'; save(x,t_); subprocess.run(['ffmpeg','-v','error','-y','-i',t_,'-c:a','aac','-b:a',rate,'-movflags','+faststart',f],check=True); os.remove(t_)
r=np.random.default_rng(77)
def env(n,at,d,pk=.45):
    t=T_(n); u=(t-at)/d; e=np.where(u<pk,.5-.5*np.cos(np.pi*np.clip(u/pk,0,1)),.5+.5*np.cos(np.pi*np.clip((u-pk)/(1-pk),0,1))); return e*((u>0)&(u<1))
def place(x,at,n,p0,p1,d):
    a=(p0+(p1-p0)*np.clip((T_(n)-at)/d,0,1)+1)*np.pi/4; return np.stack([x*np.cos(a),x*np.sin(a)])*1.2
def air(n,at,d,f0,f1,level,p0=0.,p1=0.,pk=.45):        # soft wind that passes: only low sound, and it's always coming or going
    x=r.normal(size=n); u=np.clip((T_(n)-at)/d,0,1); y=0
    for k in(0,.33,.66,1.):       # four bands on the way from f0 to f1
        f=f0*(f1/f0)**k; b=signal.sosfiltfilt(signal.butter(1,[f*.72,f*1.4],'bp',fs=SR,output='sos'),x); y=y+b/b.std()*np.exp(-((u-k)/.24)**2)
    y=signal.sosfiltfilt(signal.butter(2,1100,'lp',fs=SR,output='sos'),y)*env(n,at,d,pk); m=y[(u>0)&(u<1)]; return place(y/np.sqrt((m**2).mean()+1e-12)*db(level),at,n,p0,p1,d)
def leaves(n,at,d,count,level,p0=0.,p1=0.,lo=520,hi=2300,pk=.5):       # each leaf on its own: a short soft brush
    y=np.zeros((2,n)); w=np.linspace(0,1,400); c=np.cumsum(env(400,0,400/SR,pk)+1e-6); c/=c[-1]
    for _ in range(count):
        q=float(np.interp(r.random(),c,w)); m=int(r.uniform(.05,.13)*SR); s=r.normal(size=m+1600); f=r.uniform(.7,1.3); s=signal.sosfiltfilt(signal.butter(2,[lo*f,min(hi*f,2900)],'bp',fs=SR,output='sos'),s)[800:800+m]; g_=np.zeros(m)
        for _ in range(int(r.integers(2,6))): z=r.uniform(.2,.8)*m; g_+=np.exp(-((np.arange(m)-z)/(r.uniform(.007,.02)*SR))**2)*r.uniform(.3,1.)
        s=s/(s.std()+1e-9)*g_*np.hanning(m)**.4*r.uniform(.4,1.); i=int((at+q*d)*SR); e=min(n,i+m); p=np.clip(p0+(p1-p0)*q+r.uniform(-.25,.25),-1,1)
        if 0<=i<n: y[:,i:e]+=pan(s[:e-i],p)
    a=np.abs(y).max()+1e-9; return lim(y/a*db(level+9),level+9)
def pops(n,at,d,count,level):       # dull ones, round, few
    y=np.zeros((2,n))
    for _ in range(count):
        i=int((at+r.random()**1.3*d)*SR); f=r.uniform(300,760); m=int(.09*SR); u=np.arange(m)/SR; s=np.sin(2*np.pi*f*u*(1-u*1.2))*np.exp(-u/r.uniform(.008,.022))*(1-np.exp(-u/.0012)); e=min(n,i+m); y[:,i:e]+=pan(s[:max(0,e-i)]*r.uniform(.3,1.)**1.4,r.uniform(-.4,.2)) if i<n else 0
    return wet(y,.22)*db(level)
FIRE=rd('../film4/setup-fire.m4a')
def fire(n,at,d,level,pk=.4):
    x=FIRE[:,3*SR:3*SR+n]; e=env(n,at,d,pk); return x/np.sqrt((x**2).mean())*e*db(level)
def forest(name,n,t,d,bk):
    s=-1 if bk else 1
    if name=='lib_set':
        if bk: return air(n,t,d,420,170,-27,-.7,.7,.45)+leaves(n,t+.1,d*.8,9,-33,-.6,.6)
        return leaves(n,t+.05,1.35,9,-34,-.5,.45)+air(n,t+d*.40,d*.56,170,430,-27,.75,-.75,.5)+leaves(n,t+d*.5,d*.35,6,-36,.4,-.5)
    if name=='lib_game': return leaves(n,t,d,34,-28,.55*s,-.55*s)+air(n,t,d*1.05,200,360,-29,.2*s,-.2*s)
    if name=='game_match': return air(n,t,d*1.1,*((420,110) if not bk else (120,400)),-28,pk=.4)
    if name=='lib_crew':
        y=air(n,t,d*1.05,240,130,-33)
        for j,p in enumerate((.26,.52,.76)): y=y+air(n,t+d*p-.26,.52,150,330,-25-j*(1 if not bk else -1),.8*s,-.8*s,.5)
        return y
    if name=='game_crew': return air(n,t-.05,d*1.05,520,130,-26,-.3,.3,.42)+fire(n,t+d*.5,d*.65,-33,.6)
    if name=='match_crew': return air(n,t+d*.40,.75,70,240,-21,pk=.3)+fire(n,t+d*.48,d*.7,-24,.25)+pops(n,t+d*.54,.55,5,-20)
    if name=='crew_match': return fire(n,t-.05,d*1.05,-21,.4)+pops(n,t+.1,d*.7,7,-22)+air(n,t+.1,d*.85,130,330,-28)
    if name=='game_set': return air(n,t,d,*((200,640) if not bk else (600,200)),-27,-.4*s,.4*s,.5)
    if name=='match_set': return leaves(n,t,d*.7,20,-31,0,0,420,1500,.35)+air(n,t+.1,d*.9,*((150,460) if not bk else (430,150)),-28)
    if name=='crew_set': return leaves(n,t,d*1.0,70,-25,-.9*s,.9*s)+air(n,t,d,260,420,-27,-.8*s,.8*s)
path=open('../forest/path.py').read(); END=float(__import__('subprocess').run([sys.executable,'-c','import path;print(path.END)'],capture_output=True,text=True,cwd='../forest').stdout)
DUR=dict(forest=dict(lib_game=(1.25,.85),game_match=(1.35,.9),lib_crew=(1.5,1.05),game_crew=(1.6,0),match_crew=(1.6,0),crew_match=(1.6,0),game_set=(1.2,.9),match_set=(1.45,1.0),crew_set=(1.3,1.0),lib_set=(END,1.25)),
 **{'deep-sea':dict(lib_set=(1.25,1.15),lib_game=(1.35,1.25),game_match=(1.5,1.3),lib_crew=(1.7,1.5),game_crew=(1.6,1.5),match_crew=(1.6,0),crew_match=(1.6,0),game_set=(1.3,1.2),match_set=(1.35,1.25),crew_set=(1.35,1.25))})[WHO]
os.makedirs(OUT,exist_ok=True)
S0='../forest/snd/' if WHO=='forest' else 'snd/'
for k,full in FULL.items():
    x=rd(S0+f'bed_{k}.wav')
    if WHO=='forest':
        if k in('game','set'): x=signal.sosfiltfilt(signal.butter(1,3800,'lp',fs=SR,output='sos'),x)       # the stream and the wind: a little less of the top
        if k=='crew':
            n=28*SR; f=np.tile(FIRE,(1,3)); L=FIRE.shape[1]; o=int(.5*SR); 
            y=np.zeros((2,n+SR)); i=0      # the fire loop, melted into itself until it's long enough
            while i<n+SR:
                seg=FIRE.copy(); w=np.sin(np.linspace(0,np.pi/2,o)); seg[:,:o]*=w; seg[:,-o:]*=w[::-1]; e=min(n+SR,i+L); y[:,i:e]+=seg[:,:e-i]; i+=L-o
            cr=filt(load('aporee_25828_29895',40,30),3600,6500,3); cr=lim(cr,20*np.log10(cr.std())+9); x=lvl(y[:,:n],-27)+lvl(cr[:,:n],-47)
    m=int(1.2*SR); 
    # the app melts the last second into the first: give it that second
    x=np.concatenate([x,x[:,:m]],1); m4a(f'{OUT}/{full}.m4a',x,'96k'); print(f'{full:18s} loudness %.1f'%kw(x))
for n_,ds in DUR.items():
    a,b=n_.split('_')
    for bk,d in enumerate(ds):
        if not d: continue
        n=int((d+.75)*SR); y=(forest if WHO=='forest' else fx)(n_,n,.02,d,bool(bk)); e=np.minimum(1,(T_(n)[-1]-T_(n))/.25); y=y*e; y=lim(lvl(y,{'match_crew':-24.5,'crew_match':-25,'crew_set':-26,'lib_crew':-26.5}.get(n_,-28)) if WHO=='forest' else y,-9); A,B=(FULL[b],FULL[a]) if bk else (FULL[a],FULL[b]); m4a(f'{OUT}/{A}-{B}.m4a',y); print(f'{A}-{B}'.ljust(18),'loudness %.1f peak %.1f'%(kw(y),20*np.log10(np.abs(y).max())))
