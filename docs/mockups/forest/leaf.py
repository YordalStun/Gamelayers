import bpy,sys,math,numpy as np,path
from mathutils import Matrix,Vector
bpy.ops.wm.open_mainfile(filepath='forest.blend'); mat=bpy.data.materials['beech']; mat.use_fake_user=True
for o in list(bpy.data.objects): bpy.data.objects.remove(o)
s=bpy.context.scene; s.render.engine='CYCLES'; cy=s.cycles; cy.samples=int(sys.argv[2]); cy.use_denoising=True; s.render.film_transparent=True; R=int(sys.argv[1]); s.render.resolution_x=s.render.resolution_y=R; s.render.resolution_percentage=100
nt=mat.node_tree; op=nt.nodes.new('ShaderNodeTexImage'); op.image=bpy.data.images.load('//assets/leaf/LeafSet014/LeafSet014_2K-PNG_Opacity.png'); op.image.colorspace_settings.name='Non-Color'
ou=[n for n in nt.nodes if n.type=='OUTPUT_MATERIAL'][0]; ms=[n for n in nt.nodes if n.type=='MIX_SHADER'][0]; ms.inputs[0].default_value=.5
tp=nt.nodes.new('ShaderNodeBsdfTransparent'); mx=nt.nodes.new('ShaderNodeMixShader'); nt.links.new(op.outputs[0],mx.inputs[0]); nt.links.new(tp.outputs[0],mx.inputs[1]); nt.links.new(ms.outputs[0],mx.inputs[2]); nt.links.new(mx.outputs[0],ou.inputs[0])
nu,nv=33,61; x0,x1,y0,y1=.050,.262,.048,.508   # the hero leaf's box in the scan
disp=bpy.data.images.load('//assets/leaf/LeafSet014/LeafSet014_2K-PNG_Displacement.png'); disp.colorspace_settings.name='Non-Color'; D=np.array(disp.pixels[:],np.float32).reshape(disp.size[1],disp.size[0],-1)[...,0]
a,b=np.meshgrid(np.linspace(0,1,nu),np.linspace(0,1,nv)); U=x0+(x1-x0)*a; Vv=y0+(y1-y0)*b; asp=(x1-x0)/(y1-y0); X=(U-.166)/(y1-y0); L=1-b-.5
dd=D[np.clip(((1-Vv)*D.shape[0]).astype(int),0,D.shape[0]-1),np.clip((U*D.shape[1]).astype(int),0,D.shape[1]-1)]; dd=(dd-dd.mean())*.05
def shape(c): return np.stack([X,L,dd+np.abs(X)*(.22+.28*c)-(.10+.42*c)*(L+.1)**2+.10*c*X*L*4+.018*np.sin(L*17+X*6)*np.abs(X)/.2],-1).reshape(-1,3)
i=(np.arange(nv-1)[:,None]*nu+np.arange(nu-1)[None]).ravel(); me=bpy.data.meshes.new('leaf'); me.from_pydata(shape(0).tolist(),[],np.stack([i,i+nu,i+nu+1,i+1],1).tolist()); l=me.uv_layers.new(); ix=np.empty(len(me.loops),int); me.loops.foreach_get('vertex_index',ix); l.data.foreach_set('uv',np.stack([U,1-Vv],-1).reshape(-1,2)[ix].astype(np.float32).ravel()); me.materials.append(mat); me.polygons.foreach_set('use_smooth',[True]*len(me.polygons))
o=bpy.data.objects.new('leaf',me); s.collection.objects.link(o); o.shape_key_add(name='a'); k=o.shape_key_add(name='b'); k.data.foreach_set('co',shape(1).astype(np.float32).ravel())
c=bpy.data.objects.new('c',bpy.data.cameras.new('c')); s.collection.objects.link(c); s.camera=c; c.data.type='PERSP'; c.data.lens=85; c.location=(0,-3.35,.15); c.rotation_euler=(math.radians(87.4),0,0)
def lamp(t,e,col,p,sz=0):
    d=bpy.data.lights.new('l',t); d.energy=e; d.color=col; q=bpy.data.objects.new('l',d); s.collection.objects.link(q); q.location=p; q.rotation_euler=Vector(p).to_track_quat('Z','Y').to_euler()
    if t=='AREA': d.size=sz
lamp('SUN',7.5,(1,.82,.55),(.9,2.2,2.3)); lamp('AREA',55,(.80,.93,1),(-1.6,-3,1.2),2.5); lamp('AREA',30,(1,.86,.6),(2.4,-.6,1.4),1.5)
w=s.world.node_tree.nodes['Background']; w.inputs[0].default_value=(.45,.6,.55,1); w.inputs[1].default_value=.35
o.rotation_mode='QUATERNION'; n=int(path.FALL*path.FPS)+2; prev=None
for f in range(n):
    bk,tip,turn,fx=path.pose(f/path.FPS)
    M=Matrix.Rotation(-bk,3,'Y')@Matrix.Rotation(tip,3,'X')@Matrix.Rotation(turn,3,'Z'); q=M.to_quaternion()
    if prev: q.make_compatible(prev)
    prev=q.copy(); o.rotation_quaternion=q; o.keyframe_insert('rotation_quaternion',frame=f); k.value=float(np.clip(fx,0,1)); k.keyframe_insert('value',frame=f)
s.render.use_motion_blur=True; s.render.motion_blur_shutter=.5; s.view_settings.view_transform='Standard'; s.render.image_settings.file_format='PNG'; s.render.image_settings.color_mode='RGBA'; s.render.use_persistent_data=True
import os; os.makedirs(sys.argv[3],exist_ok=True)
for f in range(0,n,int(sys.argv[4])): s.frame_set(f); s.render.filepath=os.path.abspath(f'{sys.argv[3]}/{f:04d}.png'); bpy.ops.render.render(write_still=True)
