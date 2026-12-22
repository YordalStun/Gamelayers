# Final demo: Library, click Settings, leaf transition, forest behind Settings, click Close, gust back.
import cv2,numpy as np,glob,subprocess,sys,os
O=sorted(glob.glob('f_open/*.png'));C=sorted(glob.glob('f_close/*.png'));L=sorted(glob.glob('f_loop/*.png')); R=cv2.imread
lib=np.vstack([R('shots/1-library-home.png')[0:31,8:1036],R('shots/1-library-home.png')[31:780,8:1036]])
AR=np.array([[0,0],[0,17],[4,13.2],[6.8,19.5],[9.6,18.3],[6.9,12.2],[12.4,12.2]])
def cur(im,x,y,press=0,al=1):
    if al<=0: return im
    o=im.copy(); p=((AR*1.25+[x,y])*16).astype(np.int32)
    if press>0: cv2.circle(o,(int(x),int(y)),int(6+20*press),(255,255,255),2,cv2.LINE_AA); o=cv2.addWeighted(im,press,o,1-press,0)
    cv2.fillPoly(o,[p],(255,255,255),cv2.LINE_AA,4); cv2.polylines(o,[p],True,(20,20,20),1,cv2.LINE_AA,4); return cv2.addWeighted(im,1-al,o,al,0) if al<1 else o
e=lambda x:(lambda x:x*x*(3-2*x))(min(1,max(0,x))); S=(948,72); A=(700,430); B=(935,72)
def seq():
    for i in range(60): k=e(i/46); yield cur(lib,A[0]+(S[0]-A[0])*k,A[1]+(S[1]-A[1])*k)
    for i,f in enumerate(O): yield cur(R(f),*S,press=(i+1)/14 if i<13 else 0,al=1-e((i-20)/20))
    for i in range(480):
        k=e((i-400)/60); yield cur(R(L[i//2]),A[0]+(B[0]-A[0])*k,A[1]+(B[1]-A[1])*k,al=e((i-395)/15))
    for i,f in enumerate(C): yield cur(R(f),*B,press=(i+1)/14 if i<13 else 0)
    for i in range(60): yield cur(lib,*B,al=1-e(i/20))
def enc(it,out,fps=60,rep=1):
    p=None
    for f in it:
        if p is None: h,w=f.shape[:2]; p=subprocess.Popen(['ffmpeg','-y','-v','error','-f','rawvideo','-pix_fmt','bgr24','-s',f'{w}x{h}','-r',str(fps),'-i','-','-c:v','libx264','-crf','17','-preset','medium','-pix_fmt','yuv420p','-vf','crop=trunc(iw/2)*2:trunc(ih/2)*2','-movflags','+faststart',out],stdin=subprocess.PIPE)
        for _ in range(rep): p.stdin.write(f.tobytes())
    p.stdin.close(); p.wait()
os.makedirs('out',exist_ok=True); enc(seq(),'out/forest-draft-full.mp4'); enc((R(f) for f in O),'out/forest-draft-open-slow.mp4',60,3)
