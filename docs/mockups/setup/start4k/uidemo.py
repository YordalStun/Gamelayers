# uidemo.py: a mouse points at and clicks the two buttons of the welcome screen, once in each sound style (now: the picked sound, the same on every button)
import cv2,numpy as np,subprocess,wave
from PIL import Image,ImageDraw,ImageFont
import glob; O='/tmp/claude-0/s/624187245415/scratchpad/setup/'; F=ImageFont.truetype([f for f in glob.glob('/usr/share/fonts/**/*.ttf',recursive=True) if 'Inter' in f or 'LiberationSans-Regular' in f][0],30)
base=cv2.imread(O+'f/160.jpg').astype(np.float32); cur=cv2.imread(O+'cur.png',-1).astype(np.float32); X0,Y0=240,288; R=dict(r=(256,528,630,666),c=(652,528,1026,666)); S=lambda x:float(np.clip(x,0,1)**2*(3-2*np.clip(x,0,1))); LEN=4.8; SR=48000
EV=[(.70,'h'),(1.25,'c'),(1.70,'c'),(2.50,'h'),(3.05,'c')]; KEY=[(0,(790,740)),(.35,(790,740)),(.95,(850,622)),(2.05,(850,622)),(2.75,(480,618)),(4.8,(480,618))]
def cp(t):
    for (a,p),(b,q) in zip(KEY,KEY[1:]):
        if a<=t<=b: k=S((t-a)/(b-a)); return [p[i]+(q[i]-p[i])*k for i in(0,1)]
def rmask(k):
    x0,y0,x1,y1=R[k]; m=Image.new('L',((x1-x0)*4,(y1-y0)*4)); ImageDraw.Draw(m).rounded_rectangle((4,5,(x1-x0)*4-5,(y1-y0)*4-6),84,255); return np.asarray(m.resize((x1-x0,y1-y0),Image.LANCZOS)).astype(np.float32)[...,None]/255
MK={k:rmask(k) for k in R}
def card(im,k,h,pr): x0,y0,x1,y1=R[k]; q=im[y0:y1,x0:x1]; im[y0:y1,x0:x1]=np.clip(q+MK[k]*(q*(.18*h+.35*pr)+9*h+20*pr),0,255)      # lights up when pointed at, flashes when pressed
D=('Soft tap',); au=np.zeros((2,int(SR*LEN))); 
for s,k in enumerate('A'):
    for a,e in EV: w=wave.open(O+f'ui/{k}_{e}.wav'); x=np.frombuffer(w.readframes(w.getnframes()),np.int16).reshape(-1,2).T/32768.; i=int((s*LEN+a)*SR); au[:,i:i+x.shape[1]]+=x[:,:au.shape[1]-i]
print('peak',round(float(np.abs(au).max()),2)); w=wave.open(O+'ui/demo.wav','wb'); w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR); w.writeframes((np.clip(au*1.5,-1,1).T*32767).astype(np.int16).tobytes()); w.close()
P=subprocess.Popen(['ffmpeg','-y','-v','error','-f','rawvideo','-pix_fmt','bgr24','-s','1280x768','-r','30','-i','-','-i',O+'ui/demo.wav','-c:v','libx264','-crf','19','-preset','veryfast','-pix_fmt','yuv420p','-c:a','aac','-b:a','256k','-shortest','-movflags','+faststart',O+'ui/button-sound-final.mp4'],stdin=subprocess.PIPE); N=int(LEN*30)
for i in range(N):
    s,t=i//N,(i%N)/30; im=base.copy(); hc=S((t-.70)/.10)*(1-S((t-2.20)/.12)); hr=S((t-2.50)/.10); pr=lambda a:S((t-a+.03)/.03)*(1-S((t-a-.03)/.14)) if t<a+.3 else 0.; card(im,'c',hc,max(pr(1.25),pr(1.70))); card(im,'r',hr,pr(3.05)); x,y=cp(t); A=np.float32([[1,0,x],[0,1,y]]); q=cv2.warpAffine(cur,A,(1280,768)); a=q[...,3:]/255; im=im*(1-a)+q[...,:3]*a
    im=cv2.resize(im[Y0:Y0+480,X0:X0+800],(1280,768),interpolation=cv2.INTER_CUBIC); p=Image.fromarray(np.clip(im,0,255).astype(np.uint8)); ImageDraw.Draw(p).text((34,28),D[s],(248,240,242),font=F); im=np.asarray(p); P.stdin.write(im.tobytes())
    if i==93: cv2.imwrite(O+'t6.jpg',im)
P.stdin.close(); P.wait()
