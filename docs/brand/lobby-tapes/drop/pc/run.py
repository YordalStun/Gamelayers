# Renders the opening (the tape falls, the camera pans up into the walk) on this PC. Opened by RENDER.bat; everything stays in this folder and it carries on where it stopped.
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
    if CUBE: L = [o for o in L if 'into' in o]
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
    x = W / 'forest' / 'forest3.blend'
    if not x.exists() and not CUBE:
        say('Unpacking the forest...')
        with lzma.open(str(x) + '.xz') as f, open(str(x) + '.part', 'wb') as g: shutil.copyfileobj(f, g, 1 << 20)
        os.replace(str(x) + '.part', x)
    for o in L:
        if 'pick' in o and not CUBE and not all((W / p).exists() for p in o['pick'].values()):  # some scans come as a zip
            z = zipfile.ZipFile(W / o['to'])
            for n, p in o['pick'].items(): q = W / p; q.parent.mkdir(parents=True, exist_ok=True); q.write_bytes(z.read(n))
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


def blender(folder, samples, jobs, on_done=None, testing=False):
    """One Blender for a list of pictures. True when all of them are there."""
    e = dict(os.environ, PYTHONUTF8='1', PYTHONPATH='', LEVEL=str(level())); e.pop('TESTING', None)
    if testing: e['TESTING'] = '1'
    cmd = [str(BLENDER), '-b', '--factory-startup', '--python-use-system-env', '--python-exit-code', '1', '-P', str(W / 'open.py'), '--', WIDTH, str(folder), str(samples), *jobs]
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

PY = next(iter(sorted((W / 'blender' / '5.3' / 'python' / 'bin').glob('python.exe' if WIN else 'python3.1[0-9]'))), None)
FINE = {1: ('good', 32), 2: ('finer', 96), 3: ('finest', 256)}  # light samples; the full HD film has 10
HOLD, LOOP, LAST = 182, 120, 260
PARTS = [('', 0, LAST + 1), ('wait', HOLD, HOLD + LOOP)] if not CUBE else [('', 0, 2), ('wait', HOLD, HOLD + 2)]


def memory_gb():
    if not WIN: return os.sysconf('SC_PAGE_SIZE') * os.sysconf('SC_PHYS_PAGES') / 1e9
    class M(ctypes.Structure): _fields_ = [('n', ctypes.c_ulong), ('load', ctypes.c_ulong)] + [(k, ctypes.c_ulonglong) for k in 'abcdefg']
    m = M(); m.n = ctypes.sizeof(M); ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(m)); return m.a / 1e9



def film(tag, lo, hi, d, out, threads, on_frame=None, png=None):
    """Puts one piece of the video together. True when it's there."""
    if (out / f'{tag}keep{lo:04d}.mkv').exists() and (out / f'{tag}look{lo:04d}.mp4').exists(): return True
    e = dict(os.environ, NUMBA_NUM_THREADS=str(threads), PYTHONPATH='')
    p = subprocess.Popen([str(PY), '-X', 'utf8', '-I', str(W / 'film' / 'film.py'), str(d), str(out), str(lo), str(hi), *([tag] if tag else []), *([f'png={png}'] if png else [])], env=e, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding='utf-8', errors='replace', creationflags=0x4000 if WIN else 0); ok = False
    for l in p.stdout:
        LOG.write(l); ok |= l.startswith('PIECE ')
        if l.startswith('frame ') and on_frame: on_frame()
    return p.wait() == 0 and ok


def whole_film(r):
    out = PIC / 'film'; out.mkdir(parents=True, exist_ok=True); send = W.parent / 'SEND THIS BACK'; send.mkdir(exist_ok=True)
    P = [(t, lo, min(lo + 48, b)) for t, a, b in PARTS for lo in range(a, b, 48)]; total = sum(b - a for _, a, b in PARTS); n = [0]; lock = threading.Lock()
    cores = os.cpu_count() or 4; workers = max(1, min(3, cores // 6, int((memory_gb() - 6) // 5))); say(f'Putting the video together ({total} pictures).')
    def tick():
        with lock: n[0] += 1; line(f'{n[0]} of {total}')
    def piece(p): return film(*p, PIC / 'w', out, max(2, cores // workers), tick) or film(*p, PIC / 'w', out, max(2, cores // workers))
    with concurrent.futures.ThreadPoolExecutor(workers) as ex:
        if not all(ex.map(piece, P)): stop('A piece of the video didn\'t work. Open RENDER again: it only makes what is missing.')
    print(); ff = next((W / 'lib' / 'imageio_ffmpeg' / 'binaries').glob('ffmpeg*'))
    def join(files, to):
        t = out / 'list.txt'; t.write_text(''.join(f"file '{f.name}'\n" for f in files)); q = to.with_name('part-' + to.name)
        c = subprocess.run([str(ff), '-y', '-v', 'error', '-f', 'concat', '-i', str(t), '-c', 'copy', *(['-movflags', '+faststart'] if to.suffix == '.mp4' else []), str(q)], capture_output=True, text=True); LOG.write(c.stderr)
        if c.returncode: stop('The video couldn\'t be saved. Is the drive full?')
        os.replace(q, to)
    look = [out / f'{t}look{lo:04d}.mp4' for t, lo, _ in P]
    join([f for f in look if 'wait' not in f.name], W.parent / 'WATCH THE OPENING.mp4'); join([f for f in look if 'wait' in f.name], W.parent / 'WATCH THE LOOP.mp4')
    join([out / f'keep{lo:04d}.mkv' for t, lo, _ in P if not t], send / 'opening.mkv'); join([out / f'waitkeep{lo:04d}.mkv' for t, lo, _ in P if t], send / 'loop.mkv')
    (send / 'opening.json').write_text(json.dumps(dict(quality=r.get('quality'), device=r['device'], level=level(), width=WIDTH)))
    return send


def test():
    note = W / 'test.json'
    if note.exists(): return json.loads(note.read_text())
    level(int(os.environ.get('LEVEL', '0')))  # a test that failed earlier doesn't count
    say('First a test: two pictures, to see how fast this PC is.'); say(); d = PIC / 'test'; T = []
    while True:
        shutil.rmtree(d, ignore_errors=True); d.mkdir(parents=True); T.clear(); l0 = level(); t0 = time.time(); stopit = threading.Event()
        def clock():
            while not stopit.wait(1): line(f'{"Rendering" if T else "Loading the forest (the first time takes a few minutes)"}... {span(time.time() - t0)}' + (f'   ({len(T)} of 3)' if T else ''))
        threading.Thread(target=clock, daemon=True).start()
        ok = blender(d, 8, ['170:8', '171:8', '172:64'], lambda p, s: T.append(s), True); stopit.set(); time.sleep(.1)
        if ok and len(T) == 3: break
        if level() == l0:
            if level() >= 2: stop('The test picture didn\'t work.')
            level(level() + 1)
        print(); say(f'That didn\'t work. Trying {LEVELS[level()]}.')
    print(); each = max(.01, (T[2] - T[1]) / 56); r = dict(fixed=max(.2, T[1] - 8 * each), sample=each, device=state['device'], level=level())
    os.replace(d / '0172-64.exr', d / '0172.exr'); say('Making the test picture...')
    if not film('', 172, 173, d, d, max(2, (os.cpu_count() or 4) - 1), None, W.parent / 'TEST PICTURE.png'): stop('The pictures work, but putting the video together doesn\'t.')
    note.write_text(json.dumps(r)); return r


def main():
    if WIN: ctypes.windll.kernel32.SetThreadExecutionState(0x80000001)  # the PC stays awake while this is open
    say(); say('LOBBY TAPES - the new opening, in 4K'); say()
    if not BLENDER.exists() or PY is None: stop('Blender isn\'t in the folder. Open it with RENDER.')
    if 'onedrive' in str(W).lower(): stop('This folder is inside OneDrive, which would upload all of it. Move it to the start of a drive, like C:\\tape, and open RENDER there.')
    free = shutil.disk_usage(W).free / 1e9
    if free < 30 and not CUBE and '--test' not in sys.argv and not (PIC / 'w').exists(): stop(f'This drive has {free:.0f} GB free. It needs about 30 GB. Move this folder to a drive with more room.')
    get_everything(); r = test()
    if '--test' in sys.argv: say(json.dumps(r)); return
    level(r['level']); d = PIC / 'w'; d.mkdir(parents=True, exist_ok=True)
    def missing(t, a, b): return [k for k in range(a, b) if not (d / f'{t}{k:04d}.exr').exists()]
    total = sum(b - a for _, a, b in PARTS); left = sum(len(missing(*p)) for p in PARTS); cost = {q: r['fixed'] + r['sample'] * FINE[q][1] for q in FINE}
    say(f'Renders on:   {r["device"]}' + ('' if r['level'] == 0 else f'   ({LEVELS[r["level"]]})')); q = r.get('quality')
    if left and not q:
        best = 3 if cost[3] * left < 9 * 3600 else 2 if cost[2] * left < 12 * 3600 else 1; say()
        for k, what in ((1, 'good'), (2, 'finer: sharper moss and leaves'), (3, 'finest: the last bit of detail')): say(f'  {k}  {what.ljust(34)} up to {span(cost[k] * left)}' + ('   <- I\'d take this one' if k == best else ''))
        say(); say('"TEST PICTURE" next to RENDER is one moment of the film, straight from this PC.'); say('You can close this window whenever you like. Open RENDER again and it carries on.'); say(); a = ''
        if not os.environ.get('NOPAUSE'):
            try: a = input(f'  Type 1, 2 or 3 and press Enter (just Enter = {best}), or close this window... ').strip()
            except EOFError: pass
        q = r['quality'] = int(os.environ.get('QUALITY', 0)) or (int(a) if a in ('1', '2', '3') else best); (W / 'test.json').write_text(json.dumps(r))
    if left: print(); say(f'Rendering {left} pictures, {FINE[q][0]}. The PC stays usable, but close this for gaming: it takes the whole graphics card.'); say()
    n, t0, first = [total - left], time.time(), total - left
    def done(p, s):
        n[0] += 1; g = (time.time() - t0) / (n[0] - first) * (total - n[0]); line(f'{n[0]} of {total} pictures   last one {s:.0f} s   about {span(g)} to go   ready {time.strftime("%a %H:%M", time.localtime(time.time() + g))}')
    for part in PARTS:
        bad = 0
        while need := missing(*part):
            for f in d.glob('*.t.exr'): f.unlink()
            (W / 'now.txt').write_text(' '.join(map(str, need)))
            if blender(d, FINE[q][1], [('w' if part[0] else '') + '@' + str(W / 'now.txt')], done): break
            bad = 0 if len(missing(*part)) < len(need) else bad + 1
            if bad == 2 and level() < 1: level(1)
            if bad == 3: stop('It stopped and doesn\'t get further.')
            time.sleep(3)
    if left: print()
    send = whole_film(r); say(); say('ALL DONE.'); say(); say('"WATCH THE OPENING" and "WATCH THE LOOP" are the videos to look at, without the screens and sound.')
    say('Send me what\'s in the folder "SEND THIS BACK": the READ ME says how. It looks grey in a player, that\'s how it should be.'); say('Keep this folder until the finished video is there.')
    if WIN and not os.environ.get('NOPAUSE'): os.startfile(send)


try: main()
except KeyboardInterrupt: print(); say('Stopped. Open RENDER again to carry on.')
