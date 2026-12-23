# Renders the walk on this PC. Opened by RENDER.bat; everything stays in this folder and it carries on where it stopped.
import concurrent.futures, ctypes, hashlib, json, lzma, os, pathlib, re, shutil, ssl, subprocess, sys, threading, time, urllib.request, zipfile

W = pathlib.Path(__file__).resolve().parent
PIC = W.parent / 'pictures'
WIN = os.name == 'nt'
BLENDER = W / 'blender' / ('blender.exe' if WIN else 'blender')
CUBE = bool(os.environ.get('CUBE'))       # tries the folder out without the forest
WIDTH = os.environ.get('WIDTH', '3840')
LOG = open(W / 'log.txt', 'a', encoding='utf-8', buffering=1)


def say(t=''):
    print('  ' + t, flush=True); LOG.write(t + '\n')


def line(t):  # one line that keeps changing
    print('\r  ' + t.ljust(100)[:100], end='', flush=True)


def stop(t):
    print(); say(t); say(); say('If it keeps happening, send me the file "log.txt" from the "work" folder.'); sys.exit(1)


def span(s):
    s = int(s); h, m = s // 3600, s % 3600 // 60
    return f'{h} h {m:02d} min' if h else f'{m} min' if m else f'{s} s'


# ---- what it needs ---------------------------------------------------------------------------------
def sha(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        while b := f.read(1 << 20): h.update(b)
    return h.hexdigest()


TLS = ssl.create_default_context()
try:
    import certifi; TLS.load_verify_locations(certifi.where())
except ImportError: pass


def fetch(o):
    p = W / o['to']
    if p.exists() and p.stat().st_size == o['size']: return 0
    p.parent.mkdir(parents=True, exist_ok=True); t = p.with_name(p.name + '.part')
    for n in range(6):
        try:
            with urllib.request.urlopen(urllib.request.Request(o['url'], headers={'User-Agent': 'asset-fetch/1.0'}), timeout=60, context=TLS) as r, open(t, 'wb') as f:
                shutil.copyfileobj(r, f, 1 << 18)
            if sha(t) == o['sha256']: os.replace(t, p); return o['size']
            why = 'not the right file'
        except OSError as e: why = str(e)
        LOG.write(f'{o["url"]}: {why}\n'); time.sleep(2 + 3 * n)
    raise OSError(f'{p.name}: {why}')


def get_everything():
    L = json.loads((W / 'files.json').read_text(encoding='utf-8'))
    if CUBE: L = [o for o in L if o['to'].startswith('py/')]
    todo = [o for o in L if not ((W / o['to']).exists() and (W / o['to']).stat().st_size == o['size'])]
    if todo:
        total = sum(o['size'] for o in todo); done = 0
        say(f'Getting the forest\'s textures ({total / 1e6:.0f} MB), only this once.')
        with concurrent.futures.ThreadPoolExecutor(6) as ex:
            try:
                for f in concurrent.futures.as_completed([ex.submit(fetch, o) for o in todo]):
                    done += f.result(); line(f'{done / 1e6:.0f} of {total / 1e6:.0f} MB')
            except OSError as e: ex.shutdown(cancel_futures=True); stop(f'Something didn\'t come in ({e}). Is the internet on? Open RENDER again: it carries on from there.')
        print()
    x = W / 'forest' / 'forest4.blend'
    if not x.exists() and not CUBE:
        say('Unpacking the forest...')
        with lzma.open(str(x) + '.xz') as f, open(str(x) + '.part', 'wb') as g: shutil.copyfileobj(f, g, 1 << 20)
        os.replace(str(x) + '.part', x)
    for o in L:
        if o['to'].endswith('.whl') and not (W / 'py' / o['has']).exists():
            zipfile.ZipFile(W / o['to']).extractall(W / 'py')
            for d in (W / 'py').glob('*.data/platlib'):  # belongs next to the module
                for f in d.iterdir(): os.replace(f, W / 'py' / f.name)


# ---- rendering -------------------------------------------------------------------------------------
LEVELS = ['on the graphics card', 'on the graphics card, using less memory', 'on the graphics card, with smaller textures', 'on the processor (much slower)']
state = {'device': ''}


def level(new=None):
    p = W / 'level.txt'
    if new is not None: p.write_text(str(new))
    return int(p.read_text()) if p.exists() else int(os.environ.get('LEVEL', '0'))


def blender(folder, jobs, mode='film', far=False, open_=False, on_done=None):
    """One Blender for a list of pictures. True when all of them are there."""
    e = dict(os.environ, PYTHONUTF8='1', PYTHONPATH='', LEVEL=str(level()), MODE=mode, WIDE='1')
    for k, v in (('FAR', far), ('OPEN', open_)):
        e.pop(k, None)
        if v: e[k] = '1'
    e.pop('TAG', None)
    if open_: e['TAG'] = 'o'
    cmd = [str(BLENDER), '-b', '--factory-startup', '--python-use-system-env', '--python-exit-code', '1', '-P', str(W / 'fin' / 'pc.py'), '--', WIDTH, str(folder), *jobs]
    p = subprocess.Popen(cmd, cwd=W / 'forest', env=e, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding='utf-8', errors='replace', creationflags=0x4000 if WIN else 0)
    state['all'] = False; memory = False
    for l in p.stdout:
        l = l.rstrip()
        if not l or 'CUEW' in l: continue
        LOG.write(l + '\n')
        if l.startswith('DEVICE '): state['device'] = l.split(' ', 2)[2]; state['kind'] = l.split(' ')[1]
        if 'ALLDONE' in l: state['all'] = True
        if re.search(r'out of (GPU )?memory|failed to (allocate|build)|not enough memory', l, re.I): memory = True
        if m := re.match(r'done (.+) ([\d.]+)$', l):
            if on_done: on_done(pathlib.Path(m[1]), float(m[2]))
    p.wait()
    if not state['all'] and memory and level() < 3:
        level(level() + 1); print(); say(f'That was too much for the card\'s memory. Trying {LEVELS[level()]}.')
    return state['all']


def clean(d):
    for f in d.glob('*.[tu].exr'): f.unlink()


def test():
    note = W / 'test.json'
    if note.exists(): return json.loads(note.read_text())
    say('First a test: two pictures, to see how fast this PC is and whether they look the same as mine.'); say()
    d = PIC / 'test'; T = []
    while True:
        shutil.rmtree(d, ignore_errors=True); T.clear(); l0 = level(); t0 = time.time(); stopit = threading.Event()
        def clock():
            while not stopit.wait(1): line(f'Loading the forest and rendering... {span(time.time() - t0)}' + (f'   ({len(T)} of 2)' if T else ''))
        threading.Thread(target=clock, daemon=True).start()
        ok = blender(d, ['270:6', '271:6'], far=True, on_done=lambda p, s: T.append(s)); stopit.set(); time.sleep(.1)
        if ok and len(T) == 2: break
        if level() == l0: stop('The test picture didn\'t work.')
    print()
    r = {'each': T[1], 'first': T[0], 'device': state['device'], 'kind': state.get('kind', ''), 'level': level()}
    out = subprocess.run([str(W / 'blender' / '5.3' / 'python' / 'bin' / ('python.exe' if WIN else 'python3.13')), '-X', 'utf8', str(W / 'look.py'), str(d / '0270.exr'), str(W.parent / 'TEST PICTURE.png')], capture_output=True, text=True)
    LOG.write(out.stdout + out.stderr)
    if m := re.search(r'OFF ([\d.]+)', out.stdout): r['off'] = float(m[1])
    note.write_text(json.dumps(r)); return r


def main():
    if WIN: ctypes.windll.kernel32.SetThreadExecutionState(0x80000001)  # the PC stays awake while this is open
    say(); say('LOBBY TAPES - the walk through the forest, in 4K'); say()
    if not BLENDER.exists(): stop('Blender isn\'t in the folder. Open it with RENDER.')
    free = shutil.disk_usage(W).free / 1e9
    if free < 30 and not CUBE and not (PIC / 'w').exists(): stop(f'This drive has {free:.0f} GB free. It needs about 30 GB. Move this folder to a drive with more room.')
    get_everything()
    r = test()
    if '--test' in sys.argv: say(json.dumps(r)); return
    each = r['each']; kind = {'OPTIX': 'NVIDIA, fastest way', 'CUDA': 'NVIDIA', 'HIP': 'AMD', 'ONEAPI': 'Intel'}.get(r['kind'], '')
    say(f'Renders on:     {r["device"]}' + (f'  ({kind})' if kind else ''))
    say(f'Per picture:    {each:.0f} seconds   (mine takes about 340)')
    if 'off' in r: say(f'Same look:      {"yes" if r["off"] < 4 else "NOT SURE, send me the test picture first"}   (difference {r["off"]:.1f}%)')
    order = [l.split() for l in (W / 'fin' / 'jobs' / 'order').read_text().splitlines() if l.strip()]
    if CUBE: order = order[:2]
    todo = []; weigh = lambda name, spp: 1. if spp <= 6 and not name.startswith('leaf') else .35 if name.startswith('leaf') else 5.
    for name, folder, mode, *x in order:
        J = [j for j in (W / 'fin' / 'jobs' / name).read_text().split()]
        if CUBE: J = J[:2]
        todo.append((name, folder, mode, bool(x), J))
    def there(name, folder, mode, opened, j):
        n = int(j.split(':')[0]); return (PIC / folder / f'{n if mode.startswith("plate") else format(n, "04d")}{"o" if opened else ""}.exr').exists() or (CUBE and (PIC / folder / f'{n:04d}.exr').exists())
    left = [(t, j) for t in todo for j in t[4] if not there(*t[:4], j)]; total = sum(len(t[4]) for t in todo)
    guess = sum(weigh(t[0], int(j.split(':')[1])) for t, j in left) * each
    say(f'Everything:     {len(left)} pictures to go, about {span(guess)}'); say()
    if left and not (PIC / 'w').exists():
        say('There is a file "TEST PICTURE" next to RENDER now: that is one moment of the walk, without the sunbeams yet.')
        say('You can close this window whenever you like. Open RENDER again and it carries on.'); say()
        if not os.environ.get('NOPAUSE'):
            try: input('  Press Enter to render the whole walk now, or close this window... ')
            except EOFError: pass
            print()
    say('Rendering. The PC stays usable, but close this for gaming: it takes the whole graphics card.'); say()
    st = {'t': time.time(), 'n': total - len(left), 'w': 0., 'left': guess / max(each, .01), 'cur': ''}; t0 = time.time()
    def show(): 
        s = time.time() - t0; rate = s / st['w'] if st['w'] > 3 else each; e = time.time() + st['left'] * rate
        line(f'{st["n"]} of {total} pictures   last one {st.get("last", each):.0f} s   about {span(st["left"] * rate)} to go   ready {time.strftime("%a %H:%M", time.localtime(e))}')
    for name, folder, mode, opened, J in todo:
        need = [j for j in J if not there(name, folder, mode, opened, j)]; bad = 0
        if not need: continue
        d = PIC / folder; d.mkdir(parents=True, exist_ok=True); clean(d)
        far = bool(re.fullmatch(r'leg[1-6]|plate[1-6]|leaf.*', name)); (W / 'now.txt').write_text(' '.join(need))
        def done(p, s, name=name):
            k = weigh(name, 48 if mode.startswith('plate') else 6); st['n'] += 1; st['w'] += k; st['left'] = max(0, st['left'] - k); st['last'] = s; show()
        show()
        while bad < 3:
            n0 = st['n']
            if blender(d, ['@' + str(W / 'now.txt')], mode, far, opened, done): break
            clean(d); bad = 0 if st['n'] > n0 else bad + 1; need = [j for j in J if not there(name, folder, mode, opened, j)]; (W / 'now.txt').write_text(' '.join(need))
            if bad == 2 and level() < 3: level(level() + 1)
            time.sleep(3)
        else: stop(f'It stopped at "{name}" and doesn\'t get further.')
    print(); say(); say('ALL DONE. Every picture is in the folder "pictures". Tell me, and I give you the last step.')


try: main()
except KeyboardInterrupt: print(); say('Stopped. Open RENDER again to carry on.')
