# the clearing at the end of the walk: which trees, branches and plants go, and the gap in the canopy above it -> hide.json, gobo2.npy
import bpy,sys,os,json; os.chdir('../forest'); sys.path.insert(0,'.')
import numpy as np,cam
bpy.ops.wm.open_mainfile(filepath='forest2.blend'); CX,CY,AX,AY=2.3,15.6,6.4,7.8; E=lambda x,y,m=0.:np.hypot((x-CX)/(AX-m),(y-CY)/(AY-m)); hide=[]; T=[]
O=[o for o in bpy.context.scene.objects if o.type=='MESH']; pts={}
def P(o):
    me=o.data
    if me.name not in pts: a=np.empty(len(me.vertices)*3,np.float32); me.vertices.foreach_get('co',a); pts[me.name]=a.reshape(-1,3)[::max(1,len(a)//900)]
    M=np.array(o.matrix_world); return pts[me.name]@M[:3,:3].T+M[:3,3]
for o in O:
    if o.name.startswith('trunk'):
        p=P(o); b=p[p[:,2]<p[:,2].min()+2.5].mean(0) if len(p) else np.array(o.location)
        if E(b[0],b[1])<1 or o.name in('trunk.046','trunk.046.001'): hide.append(o.name); T.append((round(float(b[0]),1),round(float(b[1]),1)))
for o in O:
    if o.name.startswith('br'):
        l=o.matrix_world.translation; q=P(o).mean(0)
        if any(np.hypot(l.x-a,l.y-b)<.9 for a,b in T) or (q[2]<11 and E(q[0],q[1],.8)<1): hide.append(o.name)
    elif not o.name.startswith(('ground','gobo','trunk')):
        p=P(o); r=E(p[:,0],p[:,1]); hi=p[:,2].max()-p[:,2].min()
        if (o.name.startswith('sapstem') and np.median(r)<.96) or (hi>.62 and r.min()<.82) or (o.name.startswith('fir') and np.median(r)<1.): hide.append(o.name)
hide.append('br.1001')      # hangs right beside the path
json.dump(hide,open('../setup/hide.json','w')); print('trees gone',T,'all',len(hide))
g=np.load('gobo.npy').astype(np.float32); n=g.shape[0]; k=13/cam.SUN[2]; gx,gy=CX+cam.SUN[0]*k,CY+cam.SUN[1]*k; j,i=np.mgrid[0:n,0:n]; x=(i+.5)/n*44; y=(1-(j+.5)/n)*44
dx=(x-gx+22)%44-22; dy=(y-gy+22)%44-22; r=np.hypot(dx/AX,dy/AY)*5.6; t=np.arctan2(dy,dx); R=4.5+.55*np.sin(3*t+1)+.4*np.sin(5*t)+.3*np.sin(9*t+2); h=np.clip((R-r)/.8+.5,0,1); h=h*h*(3-2*h); np.save('../setup/gobo2.npy',np.maximum(g,h).astype(np.float32))
