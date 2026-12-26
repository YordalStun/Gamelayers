# queue.py: writes the work list, in the order of the film. each line: folder MODE jobs-file
import numpy as np,tl,math,os; F=tl.FPS; WF=np.load('walkframes.npy').tolist(); os.makedirs('jobs',exist_ok=True); o=[]; S_=os.environ.get('SPP','6')
def job(name,dr,mode,L,extra=''): open(f'jobs/{name}','w').write(' '.join(L)); o.append(f'{name} {dr} {mode} {extra}')
def layers(a,b): n0,n1=int(math.floor(a*F)),int(math.ceil(b*F)); return sorted({n%120 for n in range(n0,n1+1)})      # which moments of the 4 second leaf cycle are on screen
seg=lambda i:[n for n in WF if n<3000 and tl.LEG[i][0]*F-1e-6<=n<=tl.LEG[i][1]*F+1e-6]
for i in range(6):
    k=i+1; a=tl.LEG[i][1]; b=tl.LEG[i+1][0] if k<6 else tl.DOOR[1]
    job(f'leg{k}','w','film',[f'{n}:{S_}' for n in seg(i)]); job(f'plate{k}','p',f'plate{k}',[f'{k}:48']); job(f'leaf{k}',f'l{k}',f'leaf{k}',[f'{n}:4' for n in layers(a-.3,b+.3)])
job('plate6o','p','plate6',['6:48'],'OPEN'); D=np.load('doorframes.npy').tolist(); job('door','d','film',[f'{n}:10:.38,.74,.06,.62' for n in D if 0<tl.door(n/F)<104])
job('leg7','w','film',[f'{n}:{S_}' for n in seg(6)]); job('plate7','p','plate7',['7:48']); job('leg8','w','film',[f'{n}:{S_}' for n in seg(7)]); job('plate8','p','plate8',['8:48'])
job('leafno','l6','leaf6',[f'{n}:4' for n in layers(0,tl.UP[0]+.3)]); job('up','w','film',[f'{n}:{S_}' for n in WF if n>=3000]); open('jobs/order','w').write('\n'.join(o)+'\n'); print('\n'.join(f'{l.split()[0]} {len(open("jobs/"+l.split()[0]).read().split())}' for l in o))
