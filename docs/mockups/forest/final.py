# Final demo video with a mouse pointer, from the frames compose.py wrote to f_take/.
import cv2,numpy as np,glob,subprocess,os,compose as C
AR=np.array([[0,0],[0,17],[4,13.2],[6.8,19.5],[9.6,18.3],[6.9,12.2],[12.4,12.2]])
def cur(im,x,y,press,al):
    if al<=0: return im
    o=im.copy()
    if press>0: q=o.copy(); cv2.circle(q,(int(x),int(y)),int(6+20*(1-press)),(255,255,255),2,cv2.LINE_AA); o=cv2.addWeighted(q,press,o,1-press,0)
    p=((AR*1.25+[x,y])*16).astype(np.int32); cv2.fillPoly(o,[p],(255,255,255),cv2.LINE_AA,4); cv2.polylines(o,[p],True,(20,20,20),1,cv2.LINE_AA,4); return cv2.addWeighted(im,1-al,o,al,0)
e=lambda x:(lambda x:x*x*(3-2*x))(min(1,max(0,x))); A,S,B=(700,430),(948,72),(935,72); ab=lambda k,a,b:(a[0]+(b[0]-a[0])*k,a[1]+(b[1]-a[1])*k)
n1=int(1.4*60); n2=n1+int(round(C.path.END*60)); n3=n2+240; os.makedirs('out',exist_ok=True); p=None
for i in range(C.TOTAL):
    f=f'f_take/{i:04d}.png'; im=cv2.imread(f) if os.path.exists(f) else last; last=im; h,w=im.shape[:2]
    if i<n1: a=(*ab(e((i-15)/55),A,S),0,1)
    elif i<n2: j=i-n1; a=(*S,max(0,1-j/14),1-e((j-20)/20))
    elif i<n3: j=i-n2; a=(*ab(e((j-160)/60),A,B),0,e((j-150)/15))
    else: j=i-n3; a=(*B,max(0,1-j/14),1-e((j-20)/20))
    if p is None: p=subprocess.Popen(['ffmpeg','-y','-v','error','-f','rawvideo','-pix_fmt','bgr24','-s',f'{w}x{h}','-r','60','-i','-','-c:v','libx264','-crf','17','-pix_fmt','yuv420p','-movflags','+faststart','out/forest-draft.mp4'],stdin=subprocess.PIPE)
    p.stdin.write(cur(im,*a).tobytes())
p.stdin.close(); p.wait(); print('frames',C.TOTAL)
