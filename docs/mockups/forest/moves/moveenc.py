# moveenc.py <move> <f|r> [crf]: one page move for the app -> <out>/<from>-<to>.mp4 and .json (docs/THEMES.md)
import sys,json,glob,subprocess,os
n,w=sys.argv[1:3]; crf=sys.argv[3] if len(sys.argv)>3 else '21'; O=os.environ.get('OUT','ready'); FULL=dict(lib='library',game='game',match='match',crew='crew',set='settings'); A,B=[FULL[x] for x in n.split('_')]
if w=='r': A,B=B,A
SRC=os.environ.get('SRC','hqv/move'); D=f'{SRC}/{n}_{w}'; J=[json.load(open(f)) for f in sorted(glob.glob(D+'/*.json'))]; N=len(J); assert len(glob.glob(D+'/*_m.png'))==N
def track(k):
    v=[j[k] for j in J]; last=next((x for x in v if x),None)
    if last is None: return None
    out=[]
    for x in v: last=x or last; out.append(last)
    m=max(2,(N+1)//2); out=[[round(a,4) for a in out[round(i*(N-1)/(m-1))]] for i in range(m)]
    return None if all(x==[1,.5,.5,0,0] for x in out) else out
how={}
if n in('lib_game','game_match') and SRC=='hqv/move': how['grows']=True
for k,to in(('old','leaving'),('new','coming')):
    t=track(k)
    if t: how[to]=t
m=max(2,(N+1)//4); how['covered']=[round(min(1,J[round(i*(N-1)/(m-1))]['a']+J[round(i*(N-1)/(m-1))]['b']),2) for i in range(m)]
os.makedirs(O,exist_ok=True); o=f'{O}/{A}-{B}'
X='log-level=error:keyint=600:min-keyint=60:scenecut=0:open-gop=0:colorprim=bt709:transfer=bt709:colormatrix=bt709:range=limited'
subprocess.run(['nice','-n','6','ffmpeg','-v','error','-y','-framerate','60','-i',D+'/%03d.jpg','-framerate','60','-i',D+'/%03d_m.png','-filter_complex','[0]scale=out_color_matrix=bt709:out_range=tv:in_range=pc:in_color_matrix=bt601,format=yuv420p10le[a];[1]format=gray,scale=in_range=pc:out_range=tv,format=yuv420p10le[b];[a][b]vstack','-c:v','libx265','-preset','slow','-crf',crf,'-x265-params',X,'-tag:v','hvc1','-movflags','+faststart',o+'.mp4'],check=True)
json.dump(how,open(o+'.json','w')); print(o,N,'pictures',round(os.path.getsize(o+'.mp4')/1e6,2),'MB',list(how))
