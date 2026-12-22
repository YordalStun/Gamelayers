# two small flaws at the foot of the vent: cover them with stones that already lie nearby.  fixcrew.py look | save
import bpy,sys,os,numpy as np,math
from mathutils import Vector,Matrix
import spots
bpy.ops.wm.open_mainfile(filepath='sea.blend'); s=bpy.context.scene
for o in s.objects:
    if o.type=='MESH' and (abs(o.matrix_world.translation.x-spots.P['crew'][0])>=40) and o.name!='floor_crew': o.hide_viewport=True
dg=bpy.context.evaluated_depsgraph_get(); p,r,U,f=spots.basis(spots.P['crew'])
w,h=1332,749; L=getattr(spots,'LENS',None); c=s.camera.data; L=c.lens/c.sensor_height*h if c.sensor_fit=='VERTICAL' else c.lens/36*w
def hit(x,y):
    d=f+(x-w/2)/L*r+(h/2-y)/L*U; d=d/np.linalg.norm(d); ok,loc,n,i,ob,m=s.ray_cast(dg,Vector(p),Vector(d)); return ok,loc,ob and ob.name,float((np.array(loc)-p)@f)
for n,x,y in(('white',397,658),('white2',399,657),('black',262,702),('black2',258,699),('near rock',330,705),('near rock2',400,715),('left rock',215,730)): print(n,hit(x,y))
print('lens',c.lens,c.sensor_fit,c.sensor_height,'L/h',L/h)
if sys.argv[-1]=='save':
    for src,x,y,z,size,rz in(('pillow.212',238.70,3.655,-.050,.26,1.1),('pillow.177',238.13,3.66,-.185,.36,2.3),('pillow.110',238.42,3.60,-.13,.22,.4)):
        a=bpy.data.objects[src]; o=a.copy(); o.name='fix_'+src; a.users_collection[0].objects.link(o); d=max(a.dimensions); k=size/d; V=np.array([v.co[:] for v in a.data.vertices]); mid=Vector((V.min(0)+V.max(0))/2); M=a.matrix_world.to_3x3()*k; M=Matrix.Rotation(rz,3,'Z')@M; o.matrix_world=Matrix.Translation(Vector((x,y,z))-M@mid)@M.to_4x4()
    for o in s.objects: o.hide_viewport=False
    bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath('sea_new.blend'),copy=True); print('saved fix')
