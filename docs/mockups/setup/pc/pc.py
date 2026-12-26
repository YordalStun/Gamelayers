# Runs inside Blender: the same render as fin.py, on this PC's graphics card.   blender -b -P pc.py -- <width> <folder> <jobs>
import os, sys, time
import bpy
a = sys.argv[sys.argv.index('--') + 1:]
sys.path[:0] = [os.path.abspath('../py'), os.getcwd(), os.path.abspath('../fin')]
LEVEL = int(os.environ.get('LEVEL', '0'))  # 0 fastest .. 3 without the graphics card


def device(s):
    cy = s.cycles; p = bpy.context.preferences.addons['cycles'].preferences
    if LEVEL < 3:
        for t in ('OPTIX', 'CUDA', 'HIP', 'ONEAPI'):
            try: p.compute_device_type = t
            except TypeError: continue
            p.refresh_devices(); d = [x for x in p.devices if x.type == t]
            if d:
                for x in p.devices: x.use = x.type == t
                cy.device = 'GPU'; cy.denoising_use_gpu = True; print('DEVICE', t, '+'.join(x.name for x in d), flush=True); return
    cy.device = 'CPU'; print('DEVICE CPU the processor', flush=True)


def after(s):  # what's different on a PC with its own memory
    device(s)
    s.render.use_persistent_data = (LEVEL < 1 and s.cycles.device == 'GPU') or bool(os.environ.get('PERSIST'))
    if LEVEL == 2: s.render.use_simplify = True; s.cycles.texture_limit_render = '2048'


if os.environ.get('CUBE'):  # only for trying the folder out where the forest isn't: a cube, saved the same way
    import numpy as np, OpenEXR
    s = bpy.context.scene; s.render.engine = 'CYCLES'; after(s); s.cycles.samples = 4; s.render.resolution_x, s.render.resolution_y = 320, 192; s.render.resolution_percentage = 100
    s.render.image_settings.media_type = 'MULTI_LAYER_IMAGE'; s.render.image_settings.file_format = 'OPEN_EXR_MULTILAYER'; s.render.image_settings.color_depth = '16'; s.render.image_settings.exr_codec = 'DWAA'
    os.makedirs(a[1], exist_ok=True)
    JOBS = [j.split(':') for j in a[2:]]
    if len(JOBS) == 1 and JOBS[0][0].startswith('@'): JOBS = [j.split(':') for j in open(JOBS[0][0][1:]).read().split()]  # the same as fin.py
    for j in JOBS:
        o = f'{a[1]}/{int(j[0]):04d}.exr'
        if os.path.exists(o): continue
        t = time.time(); s.render.filepath = o[:-4] + '.t.exr'; bpy.ops.render.render(write_still=True)
        p = OpenEXR.File(o[:-4] + '.t.exr', separate_channels=False).parts[0]; x = [v.pixels for k, v in p.channels.items() if 'Combined' in k or k.startswith('RGB')][0]
        OpenEXR.File(dict(compression=OpenEXR.DWAA_COMPRESSION), {'RGB': x[..., :3].astype(np.float16).copy(), 'Mist.Z': np.full(x.shape[:2], .5, np.float16)}).write(o); os.remove(o[:-4] + '.t.exr'); print('done', o, round(time.time() - t, 1), flush=True)
    print('ALLDONE', flush=True); sys.exit()

src = open('../fin/fin.py', encoding='utf-8').read()
for x, y in (("PO=np.load('../fin/poses.npy'); s.view_layers[0]", "PO=np.load('../fin/poses.npy'); s.view_layers[0]"), ("cy.use_animated_seed=True\n", "cy.use_animated_seed=True; AFTER(s)\n"),
             ("    cy.samples=int(j[1]); ", "    cy.samples=int(j[1]); cy.adaptive_threshold=FINE(int(j[1])); ")):
    assert src.count(x) == 1, x
    src = src.replace(x, y)
sys.argv = ['fin.py'] + a; AFTER = after
FINE = lambda n: .02 if n <= 10 or n == 48 else .01 if n <= 64 else .005  # when a spot counts as clean enough to stop
exec(compile(src, 'fin.py', 'exec'))
