# the finished film from the night's pictures: drop, wait with the cards, a click, pan up and walk.   run from the scratchpad
import cv2,numpy as np,os,subprocess,sys
B='/home/user/Gamelayers/docs/brand/lobby-tapes/drop/'; sys.path.insert(0,B); from timing import *
J='drop/jhd/'; W,H=1920,1152; OFF=2.25; CLICK=8+OFF; C=round(CLICK*30); n=C+(WALK-HOLD)+99; rd=lambda f:cv2.imread(f,-1).astype(np.float32)/257
dis=cv2.DISOpticalFlow_create(cv2.DISOPTICAL_FLOW_PRESET_MEDIUM); gx,gy=np.meshgrid(np.arange(W,dtype=np.float32),np.arange(H,dtype=np.float32))
def wait(m):
    m%=LOOP; f=lambda q:J+f'wait{HOLD+q%LOOP:04d}.png'
    if os.path.exists(f(m)): return rd(f(m))
    a,b=rd(f(m-1)),rd(f(m+1)); g=lambda x:cv2.cvtColor(x.clip(0,255).astype(np.uint8),cv2.COLOR_BGR2GRAY); fl=dis.calc(g(a),g(b),None); return .5*(cv2.remap(a,gx-fl[...,0]/2,gy-fl[...,1]/2,cv2.INTER_LINEAR,borderMode=cv2.BORDER_REPLICATE)+cv2.remap(b,gx+fl[...,0]/2,gy+fl[...,1]/2,cv2.INTER_LINEAR,borderMode=cv2.BORDER_REPLICATE))
def bg(i):
    if i<=HOLD-8: return rd(J+f'{i:04d}.png')
    if i<=HOLD: k=(i-HOLD+8)/8; return rd(J+f'{i:04d}.png')*(1-k)+wait(0)*k if i>=HOLD-1 else rd(J+f'{i:04d}.png')
    if i<C: return wait(i-HOLD)
    x=rd(J+f'{HOLD+i-C:04d}.png'); k=(i-C)/9
    return x if k>=1 else x*k+wait(i-HOLD)*(1-k)
yy=(np.arange(H)/H)[:,None,None]; xx=(np.arange(W)/W)[None,:,None]; shade=(np.exp(-((yy-.545)/.13)**2-((xx-.5)/.30)**2)*.42).astype(np.float32)      # a little calmer behind the words
p=[subprocess.Popen(['ffmpeg','-y','-v','error','-f','rawvideo','-pix_fmt','bgr24','-s',f'{W}x{H}','-r','30','-i','-','-c:v','libx264','-crf','16','-preset','medium','-pix_fmt','yuv420p',f'drop/{v}.mp4'],stdin=subprocess.PIPE) for v in('hd_ui','hd_clean')]
for i in range(n):
    x=bg(i); p[1].stdin.write(np.clip(x+.5,0,255).astype(np.uint8).tobytes()); f=f'drop/ov6/{i-round(OFF*30):03d}.png'; y=x
    if i-round(OFF*30)>=60 and os.path.exists(f): o=cv2.imread(f,-1).astype(np.float32); a=o[...,3:]/255; s=np.clip((i-OFF*30-66)/24,0,1)*np.clip((C+10-i)/10,0,1); y=x*(1-shade*s); y=y*(1-a)+o[...,:3]*a
    p[0].stdin.write(np.clip(y+.5,0,255).astype(np.uint8).tobytes())
for q in p: q.stdin.close(); q.wait()
os.chdir('drop'); subprocess.run(['python3',B+'sound.py','../real','setup-forest.wav','setup-leg1.wav','shd.wav',str(n/30),str(CLICK)],check=True)
for v,o in(('hd_ui','lobby-tapes-opening-HD'),('hd_clean','lobby-tapes-opening-HD-clean')): subprocess.run(f'ffmpeg -y -v error -i {v}.mp4 -i shd.wav -c:v copy -c:a aac -b:a 192k -shortest -movflags +faststart {o}.mp4',shell=True,check=True)
print(n/30,'s')
