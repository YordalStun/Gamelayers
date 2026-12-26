# how much of a sound is hiss: steady noise level (the quiet moments) in each band, in dB, and clicks per second
import wave,sys,numpy as np
from scipy import signal
def ana(f):
    w=wave.open(f); x=np.frombuffer(w.readframes(w.getnframes()),'<i2').reshape(-1,2).mean(1)/32768.; F,t,S=signal.stft(x,48000,nperseg=2048); P=np.abs(S)**2; o=[]
    for a,b in((40,250),(250,700),(700,2000),(2000,5000),(5000,12000)): e=P[(F>=a)&(F<b)].sum(0); o.append(10*np.log10(np.percentile(e,20)+1e-14))
    h=signal.sosfilt(signal.butter(4,2500,'high',fs=48000,output='sos'),x); e=np.abs(h).reshape(-1)[:len(h)//240*240].reshape(-1,240).max(1); m=np.median(e)+1e-9; c=((e>6*m)&(e>10**(-52/20))).sum()/(len(x)/48000); return ' '.join('%6.1f'%v for v in o)+'  clicks/s %.1f'%c
print('%-12s   low   lowmid    mid    high    air'%'file')
for f in sys.argv[1:]: print('%-12s'%f.split('/')[-1][:-4],ana(f))
