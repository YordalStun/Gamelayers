# drafts.py <1..5>: five different sounds for the logo coming together, each timed to the picture
import sys,os,math,wave,subprocess,re,numpy as np; sys.path.insert(0,'/tmp/claude-0/s/624187245415/scratchpad/setup'); from synth import *; from scipy.interpolate import CubicSpline as CS
O='/tmp/claude-0/s/624187245415/scratchpad/setup/'; V=int(sys.argv[1]); LEN=8.0; n=int(LEN*HR); N=n//OS; t=T(n); tb=T(N,SR); A,B,C=1.69,2.01,2.33; g=np.random.default_rng(40+V); after=lambda at,t=t:np.clip(t-at,0,None); hz=lambda m:440*2**((m-69)/12)
def note(s): return hz({'C':0,'Db':1,'D':2,'Eb':3,'E':4,'F':5,'F#':6,'G':7,'Ab':8,'A':9,'Bb':10,'B':11}[s[:-1]]+12*(int(s[-1])+1))
# the real flight of every piece (same numbers as the picture)
K=lambda u,q:(CS(u,[a[0] for a in q],bc_type='clamped'),CS(u,[math.log(a[2]) for a in q],bc_type=((1,-1.2),(1,0.))))
LAY=dict(a=(.40,1.72,K((0,.55,1),[(905,395,30.),(770,300,8.),(640,218,3.)])),b=(.80,2.04,K((0,.42,.74,1),[(420,430,28.),(350,420,7.),(445,345,2.15),(640,218,2.87)])),c=(1.08,2.36,K((0,.42,.74,1),[(790,455,30.),(930,430,7.),(850,345,1.95),(640,218,2.74)])))
def flight(k):      # how near, how fast and on which side it is, at every moment
    t0,t1,q=LAY[k]; s=np.arange(0,LEN,1/240); u=np.clip((s-t0)/(t1-t0),0,1); e=np.minimum(u*(1.32-.32*u*u),1); e[u>=1]=1; x=q[0](e); z=np.exp(q[1](e)); v=np.convolve(np.pad(-np.gradient(z,s),12,mode='edge'),np.hanning(25)/np.hanning(25).sum(),'valid'); near=(3.0/(1.0+z))**1.25; near=near*S((s-t0)/.35); up=lambda a:np.interp(t,s,a); return up(near),np.exp(up(v)*2.2/343),up(np.clip((x-640)/330,-.95,.95)),t1-.03
def pan(x,p): a=(p+1)*np.pi/4; m=x.mean(0); w=.35; return np.stack([(m*(1-w)+x[0]*w)*np.cos(a),(m*(1-w)+x[1]*w)*np.sin(a)])*1.2
def fly(k,fs,cut=(180,3600),res=.25,shape=0.,det=16,tail=.07,drive=1.6):
    near,dop,side,end=flight(k); off=np.where(t<end,1.,np.exp(-after(end)/tail)); x=sum(saws(f*dop,n,5,det,.7,5,shape,seed=ord(k)*7+i+V) for i,f in enumerate(fs))/len(fs); return pan(warm(lp(x*.8,cut[0]+cut[1]*near**1.3,res),drive),side)*near*off
def chord(names,cut,env,voices=7,det=13,width=.9,shape=0.,res=.08,seed=0,lv=None): return lp(sum(saws(note(s),n,voices,det,width,3.5,shape,seed=seed+i*11+V*100)*(lv[i] if lv else 1) for i,s in enumerate(names))/len(names)**.6*.6,cut,res)*env
def into(x,at,ln=1.5,rt=2.6):      # the sound of the hit, played backwards, pulling you into it
    m=int(ln*SR); y=room(np.concatenate([x[:,int(at*SR):int(at*SR)+int(.35*SR)],np.zeros((2,m))],1),rt)[:,:m]*np.exp(-np.arange(m)/SR/.5); y=y[:,::-1]; o=np.zeros((2,N)); e=int((at-.012)*SR); y=y*S(np.arange(m)/m*1.6); y[:,-240:]*=np.linspace(1,0,240); o[:,e-m:e]=y; return o/np.abs(o).max()
def duck(at,d,r,t=tb): return 1-d*np.where(t>=at,np.exp(-after(at,t)/r),S((t-at+.02)/.02)*(t>at-.02))
hit=lambda at,a,d,att=.004:(t>=at)*(1-np.exp(-after(at)/att))*np.exp(-after(at)/d)*a
w=wave.open(O+'../forest/snd/bed_lib.wav'); bed=np.frombuffer(w.readframes(N),np.int16).reshape(-1,2).T/32768.; w.close(); wake=S((t-2.15)/1.9); wakeb=wake[::OS]
def shimmer(x,a=1.): return room(soft_lp(shift(x,12),5200),4.5,4200,.4)*a
soft_lp=lambda x,f:signal.sosfilt(signal.butter(1,f,'lp',fs=SR,output='sos'),x,axis=1)
def shelf(x,f,db): return x+(10**(db/20)-1)*signal.sosfilt(signal.butter(1,f,'hp',fs=SR,output='sos'),x,axis=1)
send=lambda x:hp(x,130)      # the deep part stays out of the room, so it stays tight
if V==1:      # CINEMATIC: film trailer hits, a brass-like wall, one huge open chord as the sun comes in
    F=down(fly('a',[note('D2'),note('A2')])*.5+fly('b',[note('D2')*1.002,note('D3')])*.55+fly('c',[note('A1'),note('E3')])*.6)
    H=down(boom(n,A,55,140,dec=.35)*.34+boom(n,B,49,140,dec=.4)*.42+boom(n,C,36.7,150,.06,.62,2.6,.9)*.80); M=down(clack(n,A,1,240)*.16+clack(n,B,2,210)*.18+clack(n,C,3,150,.12)*.26)
    br=down(warm(sum(chord([s],90+2300*hit(C,1,.42,.03)+500*hit(C,1,1.4,.05),hit(C,1,1.5,.035),9,18,seed=i,res=.12) for i,s in enumerate(('D1','D2','A2'))),2.6))*.34+down(warm(chord(['D2','A2'],80+1500*(hit(A,1,.12,.012)+hit(B,1,.14,.012)),hit(A,.55,.16,.01)+hit(B,.7,.2,.01),7,15,seed=30),2.))*.42
    pe=S((t-C)/.5)*(1-S((t-4.4)/3.3)); pad=chord(['D2','A2','D3','E3','A3','D4','E4'],260+3000*wake*(1-.55*S((t-4.2)/2.5)),pe,7,12,seed=60,lv=(.8,.9,1,.7,.9,.7,.45)); pad=down(pad*.6+vowel(pad,.2+.8*wake)*1.1); sun=down(chord(['F#3','F#4','A4'],300+2600*wake,S((t-2.9)/1.3)*(1-S((t-4.8)/2.9)),7,14,seed=90)); pad=chorus(pad+sun*.55)
    R=into(br+pad,C); dry=F*.50+H+M*1.3+br*1.15+pad*.62*duck(C,.75,.35)+R*.16; wet=F*.32+M*1.2+br*.45+pad*.6+H*.10; rv=room(send(wet),4.2,4800,.6); y=dry+rv*.55+shimmer(rv,.5)*.30*(.2+.8*wakeb); amb=.55
elif V==2:      # WARM ANALOG: three big old-school synth chords climbing up, then one glowing chord that breathes
    F=down(fly('a',[note('Bb2'),note('F3')],(260,4200),.35,.3)*.40+fly('b',[note('C3'),note('G3')],(260,4200),.35,.3)*.42+fly('c',[note('D3'),note('A3')],(260,4600),.35,.3)*.46)
    st=lambda at,names,d,a,b:warm(chord(names,220+b*hit(at,1,d*.55,.004)+350,hit(at,a,d,.006),9,20,1.,.15,.30,seed=int(at*100)),1.5); X=down(st(A,['Bb1','Bb2','D3','F3','Bb3'],.26,.8,3800)*(1-S((t-B+.03)/.03))+st(B,['C2','C3','E3','G3','C4'],.26,.9,4200)*(1-S((t-C+.03)/.03)))
    e=(t>=C)*(1-np.exp(-after(C)/.012))*(1-S((t-4.3)/3.3)); big=down(warm(chord(['D2','A2','D3','F#3','A3','E4','A4'],420+4600*hit(C,1,.55,.01)+2300*wake*(1-S((t-4)/3)),e,9,19,1.,.12,.22,seed=300,lv=(1,.8,1,.85,.9,.6,.4)),1.4)); sub=down(warm(saws(note('D1'),n,3,5,.1,2,.6,9)*e*.5,1.5)); sub=soft_lp(sub,170)
    H=down(boom(n,A,58.3,120,.03,.22)*.30+boom(n,B,65.4,120,.03,.22)*.34+boom(n,C,36.7,140,.05,.45,2.4,1.0)*1.0); M=down(clack(n,A,1,270,.05)*.10+clack(n,B,2,240,.05)*.12+clack(n,C,3,190,.09)*.24)
    pump=np.ones(N)
    for q in range(1,7): pump*=duck(C+.64*q,.42*.86**q,.16)      # the chord breathes in time with the three hits
    big=chorus(big,.7)*pump; sub*=pump; R=into(big,C,1.2); dry=F*.42+X*.80+H+M*1.4+big*.74*duck(C,.30,.12)+sub*.17+R*.12; wet=X*.6+big*.55+F*.3; rv=room(send(wet),2.9,5600,.5); y=dry+rv*.50; amb=.50
elif V==3:      # HEAVY BASS: growling low synths, a short drop into silence, then a massive hit you feel
    F=down(fly('a',[note('D2'),note('D2')*1.007],(140,3000),.55,.5,22,.05,3.)*.5+fly('b',[note('F2'),note('F2')*1.006],(140,3300),.55,.5,22,.05,3.)*.52+fly('c',[note('A1'),note('A2')],(140,3600),.6,.5,22,.03,3.)*.58)
    gap=1-S((tb-C+.085)/.03)*(1-S((tb-C+.006)/.012)); F*=gap
    H=down(boom(n,A,49,190,.03,.16,3.,1.0)*.55+boom(n,B,49,190,.03,.16,3.,1.0)*.60+boom(n,C,36.7,210,.05,.75,3.2,1.2)*.92); M=down(clack(n,A,1,330,.05)*.22+clack(n,B,2,300,.05)*.24+clack(n,C,3,170,.13)*.34)
    wob=.5+.5*np.sin(2*np.pi*np.cumsum(np.interp(t,[C,C+.6,C+2.2],[6.25,6.25,2.2]))/HR-1.57); ge=(t>=C)*(1-np.exp(-after(C)/.006))*(np.exp(-after(C)/1.0)); rs=saws(note('D1'),n,7,26,.25,6,.35,5)+saws(note('D2'),n,7,30,.9,6,.35,6)*.8; cut=110+(500+2600*np.exp(-after(C)/.8))*(.25+.75*wob); gr=warm(lp(rs*.8,cut,.45),3.6); gr=down((gr*.75+vowel(gr,wob)*1.3)*ge)
    st=down(warm(chord(['D2','F2','A2','D3'],150+2600*(hit(A,1,.09)+hit(B,1,.09)),hit(A,.8,.11,.003)+hit(B,.9,.12,.003),9,24,seed=40,res=.3),2.6)); pad=chorus(down(chord(['D3','F3','A3','E4','A4'],240+2100*wake,S((t-C-.15)/1.1)*(1-S((t-4.6)/3.1)),7,15,seed=70)*1.0)); R=into(gr+pad,C-.085,1.1)
    dry=F*.50+H+M*1.3+st*.62+hp(gr,48)*.72*duck(C,.35,.10)+pad*.52+R*.16; wet=st*.35+M*.9+gr*.22+pad*.8+F*.15; rv=room(send(wet),3.0,4600,.35)*gap; y=dry+rv*.45; amb=.45
elif V==4:      # CLEAN AND MODERN: like a console switching on. Few sounds, all smooth: soft glow, warm pulse, airy voices
    F=down(fly('a',[note('A2'),note('E3')],(200,1500),.1,.8,9,.25,1.2)*.42+fly('b',[note('B2'),note('F#3')],(200,1500),.1,.8,9,.25,1.2)*.44+fly('c',[note('D3'),note('A3')],(200,1700),.1,.8,9,.25,1.2)*.48)
    def glow(at,names,a,d): e=(t>=at)*(1-np.exp(-after(at)/.022))*np.exp(-after(at)/d)*a; x=sum(saws(note(s),n,5,8,.8,3,.9,seed=int(at*97)+i) for i,s in enumerate(names))/len(names)**.6*.55; return lp(x,250+1500*np.exp(-after(at)/(d*.4)),.05)*e
    G=down(glow(A,['A2','E3'],.8,.5)+glow(B,['D3','A3'],.85,.6)+glow(C,['D2','A2','D3','F#3','A3','C#4' if False else 'E4'],1.25,2.0)); H=down(boom(n,A,55,75,.05,.30,1.4,.12)*.34+boom(n,B,55,75,.05,.30,1.4,.12)*.38+boom(n,C,36.7,80,.08,.60,1.7,.2)*.60); M=down(clack(n,A,11,520,.03,.5)*.07+clack(n,B,12,470,.03,.5)*.08+clack(n,C,13,390,.05,.5)*.11)
    vib=1+.0028*np.sin(2*np.pi*4.7*t+1)*S((t-3)/1.2); ve=S((t-C-.05)/.9)*(1-S((t-4.5)/3.2)); vo=sum(vowel(saws(note(s)*vib,n,6,17,.95,6,0,seed=500+i),.1+.7*wake) for i,s in enumerate(('D3','A3','D4','F#4')))*.5*ve; vo=chorus(down(vo)); R=into(G,C,1.3)
    dry=F*.42+G*.85+H+M*1.3+vo*.50+R*.10; wet=F*.4+G*.6+vo*.95+M*1.3; rv=room(send(wet),4.8,4200,.5); y=dry+rv*.62+shimmer(rv,.5)*.38; amb=.60
else:      # FOREST DRUMS: no synth feel. Big skin drums, wood locking into wood, low bowed strings and a hum that opens with the sun
    def drum(at,f,a,d=.55,sd=1):
        q=np.random.default_rng(sd); u=after(at); o=np.zeros((2,n))
        for r,l,dd in((1,1,1),(1.59,.55,.5),(2.14,.35,.36),(2.30,.28,.33),(2.65,.2,.28),(2.92,.16,.25),(3.5,.1,.2)): o+=np.sin(2*np.pi*np.cumsum(f*r*q.uniform(.99,1.01)*(1+.35*np.exp(-u/.022))*(t>=at))/HR+q.uniform(0,.4))*np.exp(-u/(d*dd))*l*np.array([[1+q.uniform(-.25,.25)],[1+q.uniform(-.25,.25)]])
        k=np.exp(-u/.016)*(t>=at); th=np.stack([signal.sosfiltfilt(signal.butter(2,[110,900],'bp',fs=HR,output='sos'),q.normal(size=n)*k) for _ in(0,1)]); return warm((o*(1-np.exp(-u/.0035))+th*2.2)*(1-np.exp(-u/.002))*(t>=at),1.5)*a
    wood=lambda at,sd,b:clack(n,at,sd,b,.034,.35)
    def bow(s,e,sd): v=1+.0035*np.sin(2*np.pi*(4.9+.1*sd)*t+sd)*S(e*2); x=saws(note(s)*v,n,4,9,.6,8,0,seed=700+sd); return (lp(x,350+1700*e*(.55+.45*wake),.05)*.6+bp(x,300,2.2)*.5+bp(x,760,3)*.35+bp(x,1450,4)*.18)*e
    F=0
    for i,(k,s,s2) in enumerate((('a','D2','A2'),('b','D2','D3'),('c','A1','E3'))): near,dop,side,end=flight(k); e=near*np.where(t<end,1,np.exp(-after(end)/.12)); F=F+pan(bow(s,e,i)+bow(s2,e,i+4)*.7,side)*.62
    F=down(F); H=down(drum(A,82,.42,.4,1)+drum(A+.012,64,.2,.4,2)+drum(B,73,.5,.45,3)+drum(B+.009,58,.25,.4,4)+drum(C,73.4,.80,.50,5)+drum(C+.011,55,.45,.45,6)+drum(C+.019,36.7,.62,.50,7)); M=down(wood(A,21,390)*.30+wood(B,22,350)*.33+wood(C,23,260)*.46+wood(C+.016,24,410)*.2)
    pe=S((t-C-.02)/.8)*(1-S((t-4.5)/3.2)); stg=down(sum(bow(s,pe*l,i+10) for i,(s,l) in enumerate((('D2',1),('A2',.9),('D3',.9),('E3',.55),('A3',.6),('F#3',.7),('D4',.35))))*.42); vib=1+.003*np.sin(2*np.pi*4.4*t); hum=down(sum(vowel(saws(note(s)*vib,n,6,19,.95,7,0,seed=800+i),.05+.75*wake) for i,s in enumerate(('D2','A2','D3','F#3')))*.5*S((t-2.7)/1.2)*(1-S((t-4.7)/3))); R=into(stg*1.,C+1.2-1.2+.0,1.2) if False else 0
    dry=F*.42+H*1.05+M*1.4+stg*.72+hum*.50; wet=F*.3+H*.35+M*1.4+stg*.75+hum*1.0; rv=room(send(wet),3.6,4300,.75,.028); y=dry+rv*.60; amb=.85
# one finish for all: gentle glue, a little tape, no harsh top, same loudness
y=shelf(hp(hp(y,30),30),1500,4.5 if V!=5 else 3.); m_=y.mean(0); d_=(y[0]-y[1])/2; d_=hp(np.stack([d_,d_]),140)[0]*1.35; y=np.stack([m_+d_,m_-d_]); y=glue(y/np.abs(y).max()*.9,-19,1.9); y=soft_lp(warm(y/np.abs(y).max(),1.25,.03),11500); y*=S(tb/.05)*(1-S((tb-7.1)/.88))
def save(y,f): q=wave.open(f,'wb'); q.setnchannels(2); q.setsampwidth(2); q.setframerate(SR); q.writeframes((np.clip(y,-1,1).T*32767+g.uniform(-.5,.5,(y.shape[1],2))).astype(np.int16).tobytes()); q.close()
def loud(f): return float(re.findall(r'I:\s+(-?[\d.]+) LUFS',subprocess.run(['ffmpeg','-hide_banner','-i',f,'-af','ebur128','-f','null','-'],capture_output=True,text=True).stderr)[-1])
f=O+f'dr/{V}.wav'; y=y*.5/np.abs(y).max(); y=y+bed*amb*.55*(.05*S(tb/1.2)+.95*S((tb-1.9)/2.6))*(1-S((tb-7.1)/.88))*.5
for _ in range(2): save(y,f); y=ceiling(y*10**((-17.0-loud(f))/20),.80)
save(y,f); print(V,'ready, loudness',loud(f))
