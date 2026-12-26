# pick.py: which leafy branches come near the camera anywhere in the film, and every single leaf on them -> leaves.npz (whole way) with one list per stop
import bpy,sys,numpy as np; sys.path.insert(0,'.'); sys.path.insert(0,'../fin'); import cam,tl; from scipy.sparse import coo_matrix; from scipy.sparse.csgraph import connected_components as CC
bpy.ops.wm.open_mainfile(filepath='forest3.blend'); s=bpy.context.scene; L=26/36*16/9*768; o_={}
for me in {o.data for o in s.objects if o.type=='MESH' and o.name.startswith('br.') and any(m and m.name=='beech' for m in o.data.materials)}:
    n=len(me.vertices); v=np.empty(n*3,np.float32); me.vertices.foreach_get('co',v); v=v.reshape(-1,3); mi=np.empty(len(me.polygons),np.int32); me.polygons.foreach_get('material_index',mi); E=np.empty(len(me.edges)*2,np.int32); me.edges.foreach_get('vertices',E); E=E.reshape(-1,2)
    k,lab=CC(coo_matrix((np.ones(len(E)),(E[:,0],E[:,1])),shape=(n,n)),False); lf=np.zeros(k,bool); st=np.empty(len(me.polygons),np.int32); me.polygons.foreach_get('loop_start',st); lv=np.empty(len(me.loops),np.int32); me.loops.foreach_get('vertex_index',lv); lf[lab[lv[st[mi==0]]]]=True
    first=np.full(k,n); np.minimum.at(first,lab,np.arange(n)); last=np.zeros(k,int); np.maximum.at(last,lab,np.arange(n)); ids=np.where(lf)[0]; o_[me.name]=dict(v=v,leaf=np.where(lf[lab],np.searchsorted(ids,lab),-1),base=v[first[ids]+1],tip=v[last[ids]-1],side=v[last[ids]*0+first[ids]+5]-v[first[ids]+3])
B=[]
for o in s.objects:
    if o.type=='MESH' and o.name.startswith('br.') and o.data.name in o_ and not o.hide_render: M=np.array(o.matrix_world); B.append((o.name,o.data.name,M,o_[o.data.name]['v'][::7]@M[:3,:3].T+M[:3,3]))
def seen(P,far):
    p,r,U,f=cam.basis(P[:5]); g=[]
    for i,(n,me,M,w) in enumerate(B):
        if np.linalg.norm(w[0]-p)>far+3: continue
        d=w-p; c=d@f; ok=c>.2; x=(d@r)/np.maximum(c,.2)*L; y=(d@U)/np.maximum(c,.2)*L
        if (ok&(abs(x)<690)&(abs(y)<430)).mean()>.01 and np.median(c)<far: g.append(i)
    return set(g)
PO=np.load('../fin/poses.npy'); al=set()
for n in range(240,2200,6): al|=seen(PO[n],10.)
for n in range(3100,3200,6): al|=seen(PO[n],14.)
stops={}
for j,i in enumerate(tl.IDX[1:7]): stops[f'stop{j+1}']=seen(tl.Q[i],11.); al|=stops[f'stop{j+1}']
al=sorted(al); ix={i:k for k,i in enumerate(al)}; used={B[i][1] for i in al}; print(len(al),'branches move,',sum(len(o_[B[i][1]]['base']) for i in al),'leaves; per stop',{k:len(v) for k,v in stops.items()})
np.savez('../fin/leaves.npz',names=[B[i][0] for i in al],mesh=[B[i][1] for i in al],M=np.array([B[i][2] for i in al]),**{k:np.array(sorted(ix[i] for i in v),int) for k,v in stops.items()},**{f'{k}|{a}':b for k,d in o_.items() if k in used for a,b in d.items()})
