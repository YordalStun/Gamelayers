# a standing shot picture by picture (k4/o), so it can stop and go on; join4k.py makes the clip      stops4k.py <stop> <from> <to>
import sys,os,time,subprocess; name,a_,b_=sys.argv[1],int(sys.argv[2]),int(sys.argv[3]); sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); sys.argv=['x']; import final as F
W,H=F.W,F.H; D=F.OUT+'o/'; os.makedirs(D,exist_ok=True); m=F.CL[name][1]; f=F.standing(name,m)
for i in range(a_,b_):
    o=D+f'{name}-{i:03d}'
    if os.path.exists(o+'.mkv'): continue
    t0=time.time(); subprocess.run(['ffmpeg','-hide_banner','-loglevel','error','-y','-f','rawvideo','-pix_fmt','bgr48le','-s',f'{W}x{H}','-r','30','-i','-','-vf','scale=out_color_matrix=bt709:out_range=tv:flags=lanczos+accurate_rnd+full_chroma_int,format=yuv420p10le','-frames:v','1','-c:v','libx265','-preset','fast','-crf','6','-x265-params','log-level=error:colorprim=bt709:transfer=bt709:colormatrix=bt709:range=limited',o+'.t.mkv'],input=F.G(f(i)).tobytes(),check=True); os.replace(o+'.t.mkv',o+'.mkv')
    if i%20==0: print(name,i,round(time.time()-t0,1),'s',flush=True)
print(name,'pictures',a_,b_,'there',flush=True)
