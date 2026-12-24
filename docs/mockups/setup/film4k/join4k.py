# the welcome screen's finished pictures (k4/o) into clips, with the same settings as final.py      join4k.py <clip> ...
import sys,os,subprocess,time
A=os.path.dirname(os.path.abspath(__file__))+'/'; sys.path.insert(0,A); N=sys.argv[1:]; sys.argv=['x']; from clips import CL
for n in N:
    _,m,rep=CL[n]; k=m if rep or n=='intro' else 60; o=A+f'k4/{n}'; F=[A+f'k4/o/{n}-{i:03d}.mkv' for i in range(m)]; assert all(os.path.exists(f) for f in F),n; t=time.time()
    p=f'log-level=error:keyint={k}:min-keyint={min(k,30)}:scenecut=0:open-gop=0:level-idc=5.1:colorprim=bt709:transfer=bt709:colormatrix=bt709:range=limited'+(':ipratio=1.0:pbratio=1.0' if rep else '')
    e=subprocess.Popen(['ffmpeg','-hide_banner','-loglevel','error','-y','-f','rawvideo','-pix_fmt','yuv420p10le','-s','3840x2304','-r','30','-i','-','-c:v','libx265','-pix_fmt','yuv420p10le','-preset','medium','-crf','19' if rep else '22','-x265-params',p,'-tag:v','hvc1','-color_primaries','bt709','-color_trc','bt709','-colorspace','bt709','-color_range','tv','-movflags','+faststart',o+'.t.mp4'],stdin=subprocess.PIPE)
    for f in F: b=subprocess.run(['ffmpeg','-v','error','-i',f,'-f','rawvideo','-pix_fmt','yuv420p10le','-'],stdout=subprocess.PIPE,check=True).stdout; assert len(b)==3840*2304*3,f; e.stdin.write(b)
    e.stdin.close(); assert e.wait()==0; os.replace(o+'.t.mp4',o+'.mp4'); s=os.path.getsize(o+'.mp4'); print('CLIP',n,m,'pictures',round(s/1e6,1),'MB',round(s*8*30/m/1e6,1),'Mbit/s',round(time.time()-t),'s',flush=True)
