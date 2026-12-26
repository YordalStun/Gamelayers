# Runs inside Blender: shot.py (the tape falls, the camera pans up into the walk) on this PC's graphics card, at any size.
#   blender -b -P open.py -- <width> <folder> <samples> <pictures: 182 or w182 for the loop, ...>
import os, sys, time
import bpy
HERE = os.path.dirname(os.path.abspath(__file__)); a = sys.argv[sys.argv.index('--') + 1:]
sys.path[:0] = [os.path.join(HERE, 'cv'), os.getcwd()]
LEVEL = int(os.environ.get('LEVEL', '0'))  # 0 fastest .. 3 without the graphics card


def after(s):
    cy = s.cycles; p = bpy.context.preferences.addons['cycles'].preferences; found = False
    if LEVEL < 3:
        for t in ('OPTIX', 'CUDA', 'HIP', 'ONEAPI'):
            try: p.compute_device_type = t
            except TypeError: continue
            p.refresh_devices(); d = [x for x in p.devices if x.type == t]
            if d:
                for x in p.devices: x.use = x.type == t
                cy.device = 'GPU'; cy.denoising_use_gpu = True; found = True; print('DEVICE', t, '+'.join(x.name for x in d), flush=True); break
    if not found: cy.device = 'CPU'; print('DEVICE CPU the processor', flush=True)
    s.render.use_persistent_data = LEVEL < 1 and found or bool(os.environ.get('PERSIST'))
    if LEVEL >= 2: s.render.use_simplify = True; cy.texture_limit_render = '4096' if LEVEL == 2 else '2048'
    s.render.image_settings.exr_codec = 'DWAA'


def pictures(s, wait):
    for j in JOBS:
        k, n = (j.split(':') + [a[2]])[:2]; k = int(k)
        o = f"{OUT}/{'wait' if wait else ''}{k:04d}.exr"
        if os.environ.get('TESTING'): o = o[:-4] + f'-{n}.exr'
        if os.path.exists(o): continue
        n = int(n); s.cycles.samples = n; s.cycles.adaptive_threshold = .03 if n < 24 else .01 if n <= 64 else .005; s.cycles.denoising_prefilter = 'ACCURATE' if n > 24 else 'FAST'
        t = time.time(); s.frame_set(k); part = o[:-4] + '.t.exr'; s.render.filepath = part; bpy.ops.render.render(write_still=True); os.replace(part, o); print('done', o, round(time.time() - t, 1), flush=True)
    print('ALLDONE', flush=True)


wait = a[3].startswith('w'); OUT = a[1]; J = ' '.join(a[3:]); J = open(J[1:] if J[0] == '@' else J[2:]).read() if J[0] == '@' or J[:2] == 'w@' else J.replace('w', ''); JOBS = J.split()
if os.environ.get('CUBE'):  # only for trying the folder out where the forest isn't
    s = bpy.context.scene; s.render.engine = 'CYCLES'; os.makedirs(OUT, exist_ok=True); import cv2, numpy as np
    s.render.resolution_x, s.render.resolution_y, s.render.resolution_percentage = 320, 192, 100; s.view_layers[0].use_pass_mist = True
    s.render.image_settings.media_type = 'MULTI_LAYER_IMAGE'; s.render.image_settings.file_format = 'OPEN_EXR_MULTILAYER'; s.render.image_settings.color_depth = '16'; after(s); pictures(s, wait); sys.exit()
T = os.path.join(HERE, 'tape', 'drop'); ks = [int(j.split(':')[0]) for j in JOBS]
os.environ.update(W=a[0], SPP='64', OUT=OUT, SCENE='forest3.blend', FALL=os.path.join(T, 'fall.npy'), POSES=os.path.join(HERE, 'film', 'poses.npy'), GOBO=os.path.join(HERE, 'film', 'gobo2.npy')); os.environ.pop('WAIT', None)
if wait: os.environ['WAIT'] = '1'
src = open(os.path.join(T, 'shot.py'), encoding='utf-8').read(); i = src.index('    for k in range(a, b + 1, st):\n        o = f"{OUT}/')
src = src[:i] + '    AFTER(s); PICTURES(s, bool(E("WAIT")))\n'
sys.argv = ['shot.py', str(min(ks)), str(max(ks)), '1']
exec(compile(src, 'shot.py', 'exec'), dict(__name__='__main__', __file__=os.path.join(T, 'shot.py'), AFTER=after, PICTURES=pictures))
