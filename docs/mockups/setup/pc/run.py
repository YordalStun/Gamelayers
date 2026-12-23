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
    if CUBE: L = [o for o in L if o['to'].startswith('dl/')]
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
        for d in o.get('into', []):
            d = W / d
            if (d / o['has']).exists(): continue
            zipfile.ZipFile(W / o['to']).extractall(d)
            for q in d.glob('*.data/platlib'):  # belongs next to the module
                for f in q.iterdir(): os.replace(f, d / f.name)


# ---- rendering -------------------------------------------------------------------------------------
LEVELS = ['on the graphics card', 'on the graphics card, using less memory', 'on the graphics card, with smaller textures', 'on the processor (much slower)']
state = {'device': ''}


def level(new=None):
    p = W / 'level.txt'
    if new is not None: p.write_text(str(new))
    return int(p.read_text()) if p.exists() else int(os.environ.get('LEVEL', '0'))


def blender(folder, jobs, mode='film', far=False, open_=False, on_done=None, testing=False):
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
        if l.startswith('DEVICE '):
            state['device'] = l.split(' ', 2)[2]; state['kind'] = l.split(' ')[1]
            if state['kind'] == 'CPU' and level() < 3 and not CUBE:
                p.kill(); p.wait(); print(); stop('Blender can\'t use the graphics card. Update its driver (NVIDIA app, or nvidia.com/drivers), restart the PC and open RENDER again.')
        if 'ALLDONE' in l: state['all'] = True
        if re.search(r'out of (GPU )?memory|failed to (allocate|build)|not enough memory', l, re.I): memory = True
        if m := re.match(r'done (.+) ([\d.]+)$', l):
            if on_done: on_done(pathlib.Path(m[1]), float(m[2]))
    p.wait()
    if not state['all'] and memory and level() < (2 if testing else 1):  # halfway, the pictures have to stay alike: no smaller textures then
        level(level() + 1); print(); say(f'That was too much for the card\'s memory. Trying {LEVELS[level()]}.')
    elif not state['all'] and memory and not testing: print(); stop('The graphics card\'s memory is full. Close games, browsers and other programs, and open RENDER again.')
    return state['all']


PY = W / 'blender' / '5.3' / 'python' / 'bin' / ('python.exe' if WIN else 'python3.13')
FINE = {1: ('like mine', 6, 10, 4, 48), 2: ('finer', 64, 96, 32, 256), 3: ('finest', 256, 256, 64, 1024)}  # light samples: walk, door, leaves, stops


def spp(name, q): return FINE[q][4 if name.startswith('plate') else 3 if name.startswith('leaf') else 2 if name == 'door' else 1]


def cost(name, q, r):  # seconds for one picture on this PC
    return r['fixed'] + r['sample'] * spp(name, q) * (.2 if name == 'door' else .5 if name.startswith('leaf') else 1)


def memory_gb():
    if not WIN: return os.sysconf('SC_PAGE_SIZE') * os.sysconf('SC_PHYS_PAGES') / 1e9
    class M(ctypes.Structure): _fields_ = [('n', ctypes.c_ulong), ('load', ctypes.c_ulong)] + [(k, ctypes.c_ulonglong) for k in 'abcdefg']
    m = M(); m.n = ctypes.sizeof(M); ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(m)); return m.a / 1e9


# ---- the video -------------------------------------------------------------------------------------
def film(lo, hi, pictures, out, threads, on_frame=None, png=None):
    """Puts one piece of the video together. True when it's there."""
    if (out / f'keep{lo:04d}.mkv').exists() and (out / f'look{lo:04d}.mp4').exists(): return True
    e = dict(os.environ, PIC=str(pictures), NUMBA_NUM_THREADS=str(threads), PYTHONPATH='')
    if png: e['PNG'] = str(png)
    if CUBE: e['OW'] = '1280'
    p = subprocess.Popen([str(PY), '-X', 'utf8', '-I', str(W / 'film' / 'film.py'), str(lo), str(hi), str(out)], env=e, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding='utf-8', errors='replace', creationflags=0x4000 if WIN else 0)
    ok = False
    for l in p.stdout:
        LOG.write(l); ok |= l.startswith('PIECE ')
        if l.startswith('frame ') and on_frame: on_frame(float(l.split()[2]))
    return p.wait() == 0 and ok


def whole_film(r):
    out = PIC / 'film'; out.mkdir(parents=True, exist_ok=True); send = W.parent / 'SEND THIS BACK'
    parts = [('WATCH THE WALK.mp4', 240, 2450), ('WATCH THE OTHER ENDING.mp4', 3000, 3189)] if not CUBE else [('WATCH THE WALK.mp4', 240, 242)]
    P = [(lo, min(lo + 48, b)) for _, a, b in parts for lo in range(a, b, 48)]; total = sum(b - a for a, b in P)
    cores = os.cpu_count() or 4; workers = max(1, min(4, cores // 6, int((memory_gb() - 6) // 5))); st = {'n': 0}; t0 = time.time(); lock = threading.Lock()
    say(f'Putting the video together ({total} pictures, {workers} at a time).')
    fresh = [p for p in P if not ((out / f'keep{p[0]:04d}.mkv').exists() and (out / f'look{p[0]:04d}.mp4').exists())]; st['n'] = done0 = total - sum(b - a for a, b in fresh)
    def tick(_):
        with lock:
            st['n'] += 1; k = st['n'] - done0; line(f'{st["n"]} of {total}   about {span((time.time() - t0) / k * (total - st["n"]))} to go')
    def piece(p): return film(*p, PIC, out, max(2, cores // workers), tick) or film(*p, PIC, out, max(2, cores // workers))
    with concurrent.futures.ThreadPoolExecutor(workers) as ex:
        if not all(ex.map(piece, fresh)): stop('A piece of the video didn\'t work. Open RENDER again: it only makes what is missing.')
    print(); send.mkdir(exist_ok=True); ff = next((W / 'lib' / 'imageio_ffmpeg' / 'binaries').glob('ffmpeg*'))
    def join(files, to):
        t = out / 'list.txt'; t.write_text(''.join(f"file '{f.name}'\n" for f in files)); q = to.with_name('part-' + to.name)
        c = subprocess.run([str(ff), '-y', '-v', 'error', '-f', 'concat', '-i', str(t), '-c', 'copy', '-movflags', '+faststart', str(q)] if to.suffix == '.mp4' else [str(ff), '-y', '-v', 'error', '-f', 'concat', '-i', str(t), '-c', 'copy', str(q)], capture_output=True, text=True)
        LOG.write(c.stderr)
        if c.returncode: stop('The video couldn\'t be saved. Is the drive full?')
        os.replace(q, to)
    for name, a, b in parts: join([out / f'look{lo:04d}.mp4' for lo, _ in P if a <= lo < b], W.parent / name)
    groups = [[]]; size = 0
    for lo, hi in P:
        f = out / f'keep{lo:04d}.mkv'; n = f.stat().st_size
        if size + n > 1.8e9: groups.append([]); size = 0
        groups[-1].append((lo, hi, f)); size += n
    for f in send.glob('walk-*'): f.unlink()
    for i, g in enumerate(groups, 1): join([f for *_, f in g], send / f'walk-{i}.mkv')
    (send / 'walk.json').write_text(json.dumps(dict(files={f'walk-{i}.mkv': [[lo, hi] for lo, hi, _ in g] for i, g in enumerate(groups, 1)}, quality=r.get('quality'), device=r['device'], level=level())))
    return send


def clean(d):
    for f in d.glob('*.[tu].exr'): f.unlink()


def test():
    note = W / 'test.json'
    if note.exists(): return json.loads(note.read_text())
    say('First a test: three pictures and a tiny video, to see how fast this PC is and whether it looks like mine.'); say()
    d = PIC / 'test'; T = []
    while True:
        shutil.rmtree(d, ignore_errors=True); (d / 'w').mkdir(parents=True); T.clear(); l0 = level(); t0 = time.time(); stopit = threading.Event()
        def clock():
            while not stopit.wait(1): line(f'{"Rendering" if T else "Loading the forest (the first time takes a few minutes)"}... {span(time.time() - t0)}' + (f'   ({len(T)} of 3)' if T else ''))
        threading.Thread(target=clock, daemon=True).start()
        ok = blender(d / 'w', ['270:6', '271:6', '272:64'], far=True, on_done=lambda p, s: T.append(time.time()), testing=True); stopit.set(); time.sleep(.1)
        if ok and len(T) == 3: break
        if level() == l0:
            if level() >= 2: stop('The test picture didn\'t work.')
            level(level() + 1); print(); say(f'That didn\'t work. Trying {LEVELS[level()]}.')
    print(); a, b = T[1] - T[0], T[2] - T[1]; each = max(.01, (b - a) / 58)
    r = {'six': a, 'finer': b, 'sample': each, 'fixed': max(.2, a - 6 * each), 'device': state['device'], 'kind': state.get('kind', ''), 'level': level()}
    out = subprocess.run([str(PY), '-X', 'utf8', '-I', str(W / 'look.py'), str(d / 'w')], capture_output=True, text=True); LOG.write(out.stdout + out.stderr)
    if m := re.search(r'OFF ([\d.]+)', out.stdout): r['off'] = float(m[1])
    say('Making the tiny video...'); F = []
    if not film(270, 273, d, d, max(2, (os.cpu_count() or 4) - 1), F.append, W.parent / 'TEST PICTURE.png'): stop('The pictures work, but the video doesn\'t.')
    r['film'] = F[-1]; note.write_text(json.dumps(r)); return r


def main():
    if WIN: ctypes.windll.kernel32.SetThreadExecutionState(0x80000001)  # the PC stays awake while this is open
    say(); say('LOBBY TAPES - the walk through the forest, in 4K'); say()
    if not BLENDER.exists(): stop('Blender isn\'t in the folder. Open it with RENDER.')
    if 'onedrive' in str(W).lower(): stop('This folder is inside OneDrive, which would upload all 25 GB of it. Move it to the start of a drive, like C:\\walk, and open RENDER there.')
    free = shutil.disk_usage(W).free / 1e9; begun = (PIC / 'w').exists()
    if free < 40 and not CUBE and not os.environ.get('ONLY') and '--test' not in sys.argv and not begun: stop(f'This drive has {free:.0f} GB free. It needs about 40 GB. Move this folder to a drive with more room.')
    get_everything()
    r = test()
    if '--test' in sys.argv: say(json.dumps(r)); return
    level(r['level'])  # every start begins the way the test went
    order = [l.split() for l in (W / 'fin' / 'jobs' / 'order').read_text().splitlines() if l.strip()]; todo = []
    if only := os.environ.get('ONLY'): only = only.split(','); order = [o for o in order if o[0] in only]
    if CUBE: order = order[:2]
    for name, folder, mode, *x in order:
        J = (W / 'fin' / 'jobs' / name).read_text().split(); n = int(os.environ.get('FEW', '2' if CUBE else '0')); todo.append((name, folder, mode, bool(x), J[:n] if n else J))
    def there(name, folder, mode, opened, j):
        n = int(j.split(':')[0]); return (PIC / folder / f'{n if mode.startswith("plate") and not CUBE else format(n, "04d")}{"o" if opened and not CUBE else ""}.exr').exists()
    left = [(t, j) for t in todo for j in t[4] if not there(*t[:4], j)]; total = sum(len(t[4]) for t in todo)
    guess = {q: sum(cost(t[0], q, r) for t, _ in left) for q in FINE}; say()
    say(f'Renders on:   {r["device"]}' + ('' if r['level'] == 0 else f'   ({LEVELS[r["level"]]})'))
    if 'off' in r: say(f'Looks like mine:   {"yes" if r["off"] < 3 else "NOT SURE, send me the test picture first"}   (difference {r["off"]:.1f}%)')
    say(f'One picture:  {r["six"]:.0f} seconds like mine, {r["finer"]:.0f} seconds finer   (mine took about 340)'); say()
    q = r.get('quality')
    if left and not q:
        best = 3 if guess[3] < 10 * 3600 else 2 if guess[2] < 16 * 3600 else 1
        for k, what in ((1, 'like mine'), (2, 'finer: sharper leaves and bark'), (3, 'finest: the last bit of detail')): say(f'  {k}  {what.ljust(34)} {"up to" if k == 3 else "about"} {span(guess[k])}' + ('   <- I\'d take this one' if k == best else ''))
        say(); say('"TEST PICTURE" next to RENDER is one moment of the finished walk, straight from this PC.')
        say('You can close this window whenever you like. Open RENDER again and it carries on.'); say(); a = ''
        if not os.environ.get('NOPAUSE'):
            try: a = input(f'  Type 1, 2 or 3 and press Enter (just Enter = {best}), or close this window... ').strip()
            except EOFError: pass
            print()
        q = r['quality'] = int(os.environ.get('QUALITY', 0)) or (int(a) if a in ('1', '2', '3') else best); (W / 'test.json').write_text(json.dumps(r))
    if left: say(f'Rendering {len(left)} pictures, {FINE[q][0]}. The PC stays usable, but close this for gaming: it takes the whole graphics card.'); say()
    st = {'n': total - len(left), 'w': 0., 'left': guess[q] if left else 0., 'last': 0.}; t0 = time.time()
    def show():
        rate = (time.time() - t0) / st['w'] if st['w'] > 20 * r['fixed'] else 1.; s = st['left'] * rate
        line(f'{st["n"]} of {total} pictures   last one {st["last"]:.0f} s   about {span(s)} to go   ready {time.strftime("%a %H:%M", time.localtime(time.time() + s))}')
    failed = []; before = None  # one part that fails doesn't cost the night: the others go on
    for name, folder, mode, opened, J in todo:
        need = [j for j in J if not there(name, folder, mode, opened, j)]; bad = 0
        if not need: continue
        d = PIC / folder; d.mkdir(parents=True, exist_ok=True); clean(d); k = cost(name, q, r)
        def write(): (W / 'now.txt').write_text(' '.join(':'.join([j.split(':')[0], str(spp(name, q)), *j.split(':')[2:]]) for j in need))
        def done(p, s): st['n'] += 1; st['w'] += k; st['left'] = max(0, st['left'] - k); st['last'] = s; show()
        write(); show()
        while bad < 3:
            n0 = st['n']
            if blender(d, ['@../now.txt'], mode, bool(re.fullmatch(r'leg[1-6]|plate[1-6]|leaf.*', name)), opened, done): break
            clean(d); bad = 0 if st['n'] > n0 else bad + 1; need = [j for j in J if not there(name, folder, mode, opened, j)]; write()
            if bad == 2 and level() < 1: level(1)
            time.sleep(3)
        else:
            failed.append(name); LOG.write(f'gave up on {name} for now\n')
            if failed[-2:] == [before, name] or not any((PIC / 'w').glob('*.exr')): stop(f'It stopped at "{name}" and doesn\'t get further.')
        before = name
    if left: print()
    if failed: stop(f'Everything else is done, but this part didn\'t work: {", ".join(failed)}.')
    if os.environ.get('ONLY'): return
    send = whole_film(r); say(); say('ALL DONE.'); say()
    say('"WATCH THE WALK" is the video to look at, without the screens, buttons and sound.')
    say('Send me everything in the folder "SEND THIS BACK": the READ ME says how. It looks grey in a player, that\'s how it should be.')
    say('Keep this folder until the finished video is there.')
    if WIN and not os.environ.get('NOPAUSE'): os.startfile(send)


try: main()
except KeyboardInterrupt: print(); say('Stopped. Open RENDER again to carry on.')
