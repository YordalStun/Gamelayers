# sndcheck.py <wav>...: what can be measured without ears: loudness, peaks, hiss, clicks, width, balance, and a picture of the sound over time
import sys,wave,numpy as np,subprocess,re,cv2
from scipy import signal
ims=[]
for f in sys.argv[1:]:
    w=wave.open(f); sr=w.getframerate(); x=np.frombuffer(w.readframes(w.getnframes()),np.int16).reshape(-1,2).T/32768.; w.close(); m=x.mean(0); s=(x[0]-x[1])/2; r=subprocess.run(['ffmpeg','-hide_banner','-i',f,'-af','ebur128=peak=true','-f','null','-'],capture_output=True,text=True).stderr; L=re.findall(r'I:\s+(-?[\d.]+) LUFS',r)[-1]; pk=re.findall(r'Peak:\s+(-?[\d.]+) dBFS',r)[-1]
    fr,P=signal.welch(m,sr,nperseg=8192); b=lambda a,c:10*np.log10(P[(fr>=a)&(fr<c)].sum()+1e-15); bands=[b(20,60),b(60,150),b(150,500),b(500,2000),b(2000,6000),b(6000,16000)]; t0=max(bands); d=np.abs(np.diff(m,2)); k=signal.medfilt(np.abs(d),1); loc=np.sqrt(signal.fftconvolve(d**2,np.ones(960)/960,'same'))+1e-6; cl=int(((d/loc)>14).sum())
    print(f.split('/')[-1],'| loudness',L,'LUFS, peak',pk,'dB | bass..treble',[round(q-t0) for q in bands],'| width',round(float(np.sqrt((s**2).mean()/(m**2).mean())),2),'| mono loss dB',round(float(10*np.log10((m**2).mean()/((x**2).mean()))),1),'| click-like',cl)
    fq,tt,Z=signal.spectrogram(m,sr,nperseg=4096,noverlap=3584); D=10*np.log10(Z+1e-12); lf=np.geomspace(30,16000,300); im=np.stack([np.interp(lf,fq,D[:,i]) for i in range(D.shape[1])],1)[::-1]; im=np.clip((im+105)/75,0,1); im=cv2.applyColorMap((cv2.resize(im,(900,300))*255).astype(np.uint8),cv2.COLORMAP_INFERNO)
    for hz in(60,250,1000,4000): y=int(300-300*np.log(hz/30)/np.log(16000/30)); cv2.putText(im,str(hz),(2,y),0,.4,(255,255,255),1)
    for q in range(1,int(len(m)/sr)+1): cv2.line(im,(int(q*sr/len(m)*900),290),(int(q*sr/len(m)*900),300),(255,255,255),1)
    cv2.putText(im,f.split('/')[-1],(40,16),0,.5,(255,255,255),1); e=np.sqrt(signal.fftconvolve(m**2,np.ones(480)/480,'same')); g=np.zeros((80,900,3),np.uint8); q=cv2.resize(e[None,:].astype(np.float32),(900,1),interpolation=cv2.INTER_AREA)[0]
    for i,v in enumerate(q): cv2.line(g,(i,79),(i,79-int(min(1,v/.4)*78)),(200,170,90),1)
    ims+=[im,g]
cv2.imwrite('/tmp/claude-0/s/624187245415/scratchpad/setup/snd.jpg',np.vstack(ims),[1,90])
