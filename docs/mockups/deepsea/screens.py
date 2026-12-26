# the five screens, alive: 10 s that repeats, shown three times so the sound has room
import sys,os,subprocess,numpy as np,cv2,time
from multiprocessing import get_context
import ui,moves
def f(a): k,i=a; return ui.bar(ui.full(k,moves.fo(k,i/30)))
if __name__=='__main__':
    for k in sys.argv[1:]:
        t=time.time()
        with get_context('spawn').Pool(3) as p:
            o=subprocess.Popen(['ffmpeg','-y','-v','error','-f','rawvideo','-pix_fmt','bgr24','-s','1028x780','-r','30','-i','-','-c:v','libx264','-crf','23','-preset','medium','-pix_fmt','yuv420p',f'out/s_{k}.mp4'],stdin=subprocess.PIPE)
            for r in p.imap(f,[(k,i) for i in range(300)],chunksize=5): o.stdin.write(r.tobytes())
            o.stdin.close(); o.wait()
        open(f't/l_{k}.txt','w').write(f"file '../out/s_{k}.mp4'\n"*3); subprocess.run(['ffmpeg','-y','-v','error','-f','concat','-safe','0','-i',f't/l_{k}.txt','-c','copy',f'out/a_{k}.mp4'],check=True); print('screen',k,round(time.time()-t),os.path.getsize(f'out/a_{k}.mp4')//1000,'kB',flush=True)
