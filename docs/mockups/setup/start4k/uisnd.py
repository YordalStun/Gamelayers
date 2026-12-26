# uisnd.py: button sounds in three styles, made from the same parts as the logo sound. h = pointing at a button, c = a click, m = the main button
import sys,wave; sys.path.insert(0,'/tmp/claude-0/s/624187245415/scratchpad/setup'); from synth import *
O='/tmp/claude-0/s/624187245415/scratchpad/setup/ui/'; L=1.3; n=int(L*HR); t=T(n); at=.004; u=np.clip(t-at,0,None); on=t>=at; nt=lambda m:440*2**((m-69)/12); g=np.random.default_rng(8); two=lambda x:np.stack([x,x])
def body(f0,f1,dr,dec,a,h=.25,att=.0012):      # the soft low weight of a press
    ph=2*np.pi*np.cumsum((f1+(f0-f1)*np.exp(-u/dr))*on)/HR; return two((np.sin(ph)+h*np.sin(2*ph)+h*.4*np.sin(3*ph))*(1-np.exp(-u/att))*np.exp(-u/dec)*on*a)
def later(x,s): k=int(s*HR); return np.concatenate([np.zeros((2,k)),x[:,:n-k]],1)
def glow(ms,cut,att,dec,a,v=0.,seed=1): e=on*(1-np.exp(-u/att))*np.exp(-u/dec); x=sum(saws(nt(m),n,5,9,.8,3,.8,seed=seed*31+i) for i,m in enumerate(ms))/len(ms)**.6*.5; y=lp(x,180+cut*np.exp(-u/(dec*.6)),.05); y=y*(1-v)+vowel(x,.55)*v*1.6; return y*e*a
dull=lambda x,f:lp(x,f,0,HR,2)
def fin(x,wet,rt,pk,f):
    x=down(x); r=room(hp(x,150),rt,4200,.4,.006,5); y=hp(x+r*wet,45); e=T(y.shape[1],SR); y*=1-S((e-L+.35)/.33); y*=10**(pk/20)/np.abs(y).max(); w=wave.open(O+f+'.wav','wb'); w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR); w.writeframes((y.T*32767+g.uniform(-.5,.5,(y.shape[1],2))).astype(np.int16).tobytes()); w.close()
    m=np.abs(y).max(0); q=np.where(m>m.max()*.1)[0]; F=np.abs(np.fft.rfft(y.mean(0)))**2; fr=np.fft.rfftfreq(y.shape[1],1/SR); print(f,'lasts',round((q[-1]-q[0])/SR*1000),'ms, loudest after',round(m.argmax()/SR*1000,1),'ms, middle of sound',round(float((F*fr).sum()/F.sum())),'Hz, above 5 kHz',round(10*np.log10(F[fr>5000].sum()/F.sum())),'dB')
# A: soft tap. A finger on wood wrapped in felt. PICKED: A_h and A_c, the same on every button (A_m, B and C are not used)
fin(dull(clack(n,at,31,760,.014,.5),3000)*1.0+body(330,260,.012,.014,.10),.10,.5,-27,'A_h')
fin(dull(clack(n,at,32,560,.022,.6),3400)*1.35+body(260,185,.012,.028,.34),.14,.6,-15,'A_c')
fin(dull(clack(n,at,33,470,.026,.6),3400)*1.25+body(220,146.8,.016,.050,.42)+glow((62,69,74),1500,.010,.16,.85),.28,1.1,-13,'A_m')
# B: solid lock. The same two parts locking as in the logo, small: press and release
fin(dull(clack(n,at,41,1500,.013,.6),7500)*.9,.10,.4,-29,'B_h')
fin(dull(clack(n,at,42,1050,.022,.8),7500)*1.0+later(dull(clack(n,at,43,1420,.016,.7),7500),.036)*.50+body(210,150,.008,.018,.22),.13,.5,-16,'B_c')
fin(dull(clack(n,at,44,760,.036,.9),7500)*1.15+later(dull(clack(n,at,45,1140,.028,.8),7500),.044)*.65+body(180,110,.014,.060,.42)+glow((62,69),1100,.014,.12,.40),.26,1.1,-13,'B_m')
# C: deep pulse. Less a click, more a soft push of air and light
fin(glow((69,76),1500,.012,.045,1.0,.6,3),.25,.8,-28,'C_h')
fin(body(165,110,.018,.050,.55,.50,.0022)+glow((62,69,74),1900,.005,.060,1.25,.45,4)+dull(clack(n,at,51,700,.012,.4),3000)*.30,.24,.8,-14,'C_c')
fin(body(147,73.4,.030,.120,.70,.55,.0022)+glow((62,69,74,78,81),2100,.018,.26,1.8,.55,5)+dull(clack(n,at,52,560,.016,.4),3000)*.34,.45,1.8,-12,'C_m')
