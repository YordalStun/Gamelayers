import bpy,json,os,sys,cv2,numpy as np
OUT=os.path.abspath('../pc/pack/work/forest/forest4.blend'); os.makedirs(os.path.dirname(OUT),exist_ok=True)
bpy.ops.wm.open_mainfile(filepath='forest4.blend'); s=bpy.context.scene
print('blender',bpy.app.version_string,'libs',[l.filepath for l in bpy.data.libraries],'fonts',[(f.name,f.filepath,bool(f.packed_file)) for f in bpy.data.fonts],'texts',len(bpy.data.texts),'sounds',len(bpy.data.sounds),'caches',len(bpy.data.cache_files),'volumes',len(bpy.data.volumes))
print('view',s.view_settings.view_transform,s.view_settings.look,'denoise q',getattr(s.cycles,'denoising_quality',None),'light tree',s.cycles.use_light_tree)
want={o['f'].split('forest/')[1] for o in json.load(open('../pc/tex.json'))}|{'assets/leaf/LeafSet014/LeafSet014_2K-PNG_Color.png','assets/leaf/LeafSet014/LeafSet014_2K-PNG_NormalGL.png','gobo.png'}
used=set(); other=[]
for i in bpy.data.images:
    if i.source!='FILE' or i.packed_file: other.append((i.name,i.source,bool(i.packed_file),i.users)); continue
    p=os.path.abspath(bpy.path.abspath(i.filepath)); r=os.path.relpath(p,os.path.abspath('.'))
    if r in want: used.add(r); i.filepath='//'+r
    else: other.append((i.name,i.filepath[-60:],i.users))
print('images set',len(used),'of',len(want),'missing',sorted(want-used)[:5]); print('other',len(other),other[:30])
im=[i for i in bpy.data.images if 'gobo' in i.name.lower()]; g=np.load('../setup/gobo2.npy').astype(np.float32); print('gobo',[(i.name,tuple(i.size)) for i in im],g.shape)
np.save('../pc/gobo_size.npy',np.array(im[0].size))
bpy.ops.wm.save_as_mainfile(filepath=OUT,compress=True,copy=True,relative_remap=False); print('saved',os.path.getsize(OUT)/1e6)
