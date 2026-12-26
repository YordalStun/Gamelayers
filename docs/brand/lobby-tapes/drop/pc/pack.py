# Builds the folder to unzip:   python3 pack.py <scratchpad with forest/ setup/ hut/ drop/files.json> <the walk's pc folder> <out folder>
import json, lzma, os, shutil, sys
import numpy as np, OpenEXR
S, OLD, O = (os.path.abspath(p) for p in sys.argv[1:4]); H = os.path.dirname(os.path.abspath(__file__)); W = O + '/work/'; D = W + 'film/'
for d in ('film', 'forest', 'tape/drop'): os.makedirs(W + d, exist_ok=True)
crlf = lambda a, b: open(b, 'w', encoding='utf-8', newline='').write(open(a, encoding='utf-8').read().replace('\n', '\r\n'))
crlf(H + '/RENDER.bat', O + '/RENDER.bat'); crlf(H + '/READ ME.txt', O + '/READ ME.txt')
for f in ('run.py', 'open.py'): shutil.copy(f'{H}/{f}', W)
shutil.copy(H + '/film.py', D)
for f in ('shot.py', 'hand.py', 'ground.py', 'timing.py', 'fall.npy', 'fall_hit.npy', 'label-worn.jpg'): shutil.copy(f'{H}/../{f}', W + 'tape/drop')
shutil.copy(H + '/../../mixtape.blend', W + 'tape')
for f in ('cam.py', 'spots.py'): shutil.copy(f'{S}/forest/{f}', D); shutil.copy(f'{S}/forest/{f}', W + 'forest')
for f in ('poses.npy', 'shadow_cam.npz'): shutil.copy(f'{OLD}/film/{f}', D)
g = np.load(S + '/setup/gobo2.npy').astype(np.float32); np.save(D + 'gobo2.npy', g.astype(np.float16)); shutil.copy(S + '/drop/hd/cams.npy', D); shutil.copy(S + '/forest/gobo.png', W + 'forest')
fx = open(OLD + '/film/fx.py').read(); assert '/65535*1.0;' in fx; open(D + 'fx.py', 'w').write(fx.replace('/65535*1.0;', f'/65535*{float(g.max())!r};')); open(D + 'gobo2.xz', 'wb').write(lzma.compress(np.round(g / g.max() * 65535).astype(np.uint16).tobytes()))
o = {k: v.pixels for p in OpenEXR.File(S + '/hut/shadow3.exr', separate_channels=False).parts for k, v in p.channels.items()}; z = [v for k, v in o.items() if 'Depth' in k or k == 'Z'][0]; z = z if z.ndim == 2 else z[..., 0]
q = np.where(z <= 1e5, np.round(np.where(z <= 1e5, z, 0) * 800), 65535).astype(np.uint16); d = np.diff(q, axis=1, prepend=np.uint16(0)); open(D + 'light.xz', 'wb').write(lzma.compress(d.view(np.uint8).reshape(-1, 2).T.tobytes()))
L = json.load(open(S + '/drop/files.json')); wheels = [x for x in json.load(open(OLD + '/files.json')) if x['to'].startswith('dl/')]
for x in wheels: x['into'] = ['lib', 'cv'] if 'opencv' in x['to'] else ['lib']
json.dump(L + wheels, open(W + 'files.json', 'w'), indent=0)
if not os.path.exists(W + 'forest/forest3.blend.xz'):
    import bpy; bpy.ops.wm.open_mainfile(filepath=S + '/forest/forest3.blend'); os.chdir(S + '/forest')
    for i in bpy.data.images:
        if i.source == 'FILE' and not i.packed_file: i.filepath = '//' + os.path.relpath(bpy.path.abspath(i.filepath), S + '/forest').replace(os.sep, '/')
    t = S + '/forest/pack.blend'; bpy.ops.wm.save_as_mainfile(filepath=t, compress=False, copy=True, relative_remap=False); lib = lzma.open(W + 'forest/forest3.blend.xz', 'wb', preset=6)
    with open(t, 'rb') as f: shutil.copyfileobj(f, lib, 1 << 22)
    lib.close(); os.remove(t)
