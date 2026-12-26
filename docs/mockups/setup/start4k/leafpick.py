# leafpick.py: which leafy branches near the welcome screen's camera move, and every single leaf on them -> ../setup/leaves.npz
import bpy,sys,numpy as np; sys.path.insert(0,'.'); import cam; from scipy.sparse import coo_matrix; from scipy.sparse.csgraph import connected_components as CC
bpy.ops.wm.open_mainfile(filepath='forest2.blend'); s=bpy.context.scene; p,r,U,f=cam.basis(0.); L=26/36*16/9*768
o_={}
for me in {o.data for o in s.objects if o.type=='MESH' and o.name.startswith('br.') and any(m and m.name=='beech' for m in o.data.materials)}:
    n=len(me.vertices); v=np.empty(n*3,np.float32); me.vertices.foreach_get('co',v); v=v.reshape(-1,3); mi=np.empty(len(me.polygons),np.int32); me.polygons.foreach_get('material_index',mi); E=np.empty(len(me.edges)*2,np.int32); me.edges.foreach_get('vertices',E); E=E.reshape(-1,2)
    k,lab=CC(coo_matrix((np.ones(len(E)),(E[:,0],E[:,1])),shape=(n,n)),False); lf=np.zeros(k,bool); st=np.empty(len(me.polygons),np.int32); me.polygons.foreach_get('loop_start',st); lv=np.empty(len(me.loops),np.int32); me.loops.foreach_get('vertex_index',lv); lf[lab[lv[st[mi==0]]]]=True
    first=np.full(k,n); np.minimum.at(first,lab,np.arange(n)); last=np.zeros(k,int); np.maximum.at(last,lab,np.arange(n)); ids=np.where(lf)[0]; o_[me.name]=dict(v=v,leaf=np.where(lf[lab],np.searchsorted(ids,lab),-1),base=v[first[ids]+1],tip=v[last[ids]-1],side=v[last[ids]*0+first[ids]+5]-v[first[ids]+3])
    print(me.name,n,'verts',len(ids),'leaves, length cm',round(float(np.linalg.norm(o_[me.name]['tip']-o_[me.name]['base'],axis=1).mean()*100),1),flush=True)
pick=[]
for o in s.objects:
    if o.type!='MESH' or not o.name.startswith('br.') or o.data.name not in o_: continue
    M=np.array(o.matrix_world); w=o_[o.data.name]['v'][::7]@M[:3,:3].T+M[:3,3]; d=w-p; c=d@f; ok=c>.25; x=(d@r)/np.maximum(c,.25)*L; y=(d@U)/np.maximum(c,.25)*L; vis=(ok&(abs(x)<680)&(abs(y)<420)).mean()
    if vis>.02 and np.median(c)<11: pick.append((float(np.median(c)),o.name,o.data.name,M))
pick.sort(key=lambda q:q[0]); print(len(pick),'branches move, nearest',[round(q[0],1) for q in pick[:5]],'furthest',round(pick[-1][0],1),'leaves in all',sum(len(o_[q[2]]['base']) for q in pick))
used={q[2] for q in pick}; np.savez('../setup/leaves.npz',names=[q[1] for q in pick],mesh=[q[2] for q in pick],M=np.array([q[3] for q in pick]),**{f'{k}|{a}':b for k,d in o_.items() if k in used for a,b in d.items()})
