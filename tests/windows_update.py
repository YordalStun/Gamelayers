#!/usr/bin/env python3
"""The whole way of an update on a real Windows PC, with a stand-in for GitHub on the same PC.

  python tests/windows_update.py <package folder> <folder for pictures>

1. The small setup gets everything (the line drops half-way once), installs it and opens the app.
2. An older app in the tray gets the update by itself and installs it while nobody uses the PC.
3. An older app that was closed before installing does it the next time it's opened.
4. A file that isn't what it should be is thrown away, and so is a release that isn't signed by us.
5. No internet: a PC without the app is told so, one that has it just opens it.
6. An update that won't install is tried twice, then left alone; the app keeps working.
7. A huge update (4.5 GB of videos): the line drops, the app is closed half-way, and a newer version
   comes out in between. Nothing is downloaded twice.
8. A small update with the same huge videos stays small and quick.
9. A drive that's nearly full, and one that fills up half-way: it says so, takes its files away and keeps working.
10. Uninstalling takes the downloads away too.
"""
import ctypes, hashlib, http.server, json, os, pathlib, re, shutil, subprocess, sys, tempfile, threading, time
import release_key

package, pictures = pathlib.Path(sys.argv[1]).resolve(), pathlib.Path(sys.argv[2]).resolve()
root = pathlib.Path(__file__).resolve().parent.parent
work = pathlib.Path(tempfile.mkdtemp(prefix="lt-update-"))
local = pathlib.Path(os.environ["LOCALAPPDATA"])
data, program = local / "LobbyTapes", local / "Programs" / "Lobby Tapes"
exe = program / "LobbyTapes.exe"
downloads, media_dir, app_log = data / "updates", data / "media", data / "logs" / "lobbytapes.log"
pictures.mkdir(parents=True, exist_ok=True)


class Big:
    """A big video that's made up while it's sent."""
    def __init__(self, size, seed):
        self.size, self.bytes = size, bytes((i * seed + seed) & 255 for i in range(65536)) * 65
        h = hashlib.sha256()
        for i in range(0, size, 1 << 22):
            h.update(self[i:i + (1 << 22)])
        self.sha256 = h.hexdigest()

    def __len__(self): return self.size

    def __getitem__(self, part):
        a, b = part.start, min(part.stop, self.size)
        return self.bytes[a % 65536:a % 65536 + b - a]


class Server(http.server.ThreadingHTTPServer):
    files = {}         # path -> bytes
    sent = {}          # path -> how much of it was sent
    drop_once = set()  # these stop half-way the first time
    seconds = 0        # how long a file takes
    ranges = []        # what was asked for again


class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass

    def do_GET(self):
        body = self.server.files.get(self.path)
        if body is None:
            return self.send_error(404)
        start = 0
        if m := re.fullmatch(r"bytes=(\d+)-", self.headers.get("Range", "")):
            start = int(m[1])
            self.server.ranges.append((self.path, start))
        self.send_response(206 if start else 200)
        self.send_header("Content-Length", str(len(body) - start))
        self.end_headers()
        end = len(body)
        if self.path in self.server.drop_once:
            self.server.drop_once.discard(self.path)
            end = len(body) // 2
        step = min(max(1, len(body) // 40), 1 << 22)
        for i in range(start, end, step):
            try:
                self.wfile.write(body[i:min(i + step, end)])
            except OSError:
                break  # the app was closed
            self.server.sent[self.path] = self.server.sent.get(self.path, 0) + min(i + step, end) - i
            if len(body) > 100_000 and self.server.seconds:
                time.sleep(self.server.seconds * step / len(body))
        self.close_connection = True


big = {}
server = Server(("127.0.0.1", 0), Handler)
threading.Thread(target=server.serve_forever, daemon=True).start()
URL = f"http://127.0.0.1:{server.server_address[1]}/r"


ours, LIST = release_key.Key(), "/r/latest/download/update.json"


def publish(release):
    """A folder made by tools/make-update.py, served the way GitHub does."""
    u = json.loads((release / "update.json").read_text())
    server.files = {LIST: (release / "update.json").read_bytes()}
    server.files[LIST + ".sig"] = ours.sign(server.files[LIST])
    for f in u["files"]:
        server.files[f"/r/download/{f['tag']}/{f['name']}"] = big.get(f["name"]) or (release / f["name"]).read_bytes()
    server.sent = {}
    return u


def env(**more):
    e = {k: v for k, v in os.environ.items() if not k.startswith("LOBBYTAPES_")}
    return e | {"LOBBYTAPES_UPDATE_URL": URL, "LOBBYTAPES_TEST_KEY": ours.public, "PATH": rf"{os.environ['SystemRoot']}\system32;{os.environ['SystemRoot']}"} | more


def wait(what, check, seconds=90):
    end = time.time() + seconds
    while time.time() < end:
        if r := check():
            return r
        time.sleep(0.25)
    for p in (downloads / "setup.log", app_log):
        print(f"--- {p.name}\n" + (p.read_text("utf-8", "replace")[-6000:] if p.exists() else "(not there)"))
    sys.exit(f"FAILED: {what} (waited {seconds} s)")


def running():
    """The process of the app, 0 if it isn't open."""
    h = ctypes.windll.user32.FindWindowW("LobbyTapesMain", None)
    pid = ctypes.c_ulong(0)
    if h:
        ctypes.windll.user32.GetWindowThreadProcessId(h, ctypes.byref(pid))
    return pid.value


def window_shown():
    return any(ctypes.windll.user32.IsWindowVisible(h) for c in ("LobbyTapesLibrary", "LobbyTapesSetupWindow")
               if (h := ctypes.windll.user32.FindWindowW(c, None)))


def said(text, since=0):
    return app_log.exists() and text in app_log.read_text("utf-8", "replace")[since:]


def log_end():
    return len(app_log.read_text("utf-8", "replace")) if app_log.exists() else 0


def setup_said(text, before=0):
    """More often than `before`: the setup keeps one log for every time it's opened."""
    p = downloads / "setup.log"
    return p.exists() and p.read_text("utf-8", "replace").count(text) > before


def quit_app():
    if exe.exists():
        subprocess.run([exe, "--quit"], timeout=70)
    wait("the app closes", lambda: not running(), 60)


def picture(name):
    """What's on the screen. Only to look at: some test machines have no screen to copy."""
    subprocess.run(["powershell", "-NoProfile", "-Command",
                    "Add-Type -AssemblyName System.Windows.Forms,System.Drawing;"
                    "$b=[Windows.Forms.Screen]::PrimaryScreen.Bounds;$i=New-Object Drawing.Bitmap $b.Width,$b.Height;"
                    "[Drawing.Graphics]::FromImage($i).CopyFromScreen(0,0,0,0,$i.Size);"
                    f"$i.Save('{pictures / name}')"], timeout=60, capture_output=True)


def step(t):
    print(f"\n== {t}", flush=True)


def make(out, *more, media=()):
    m = work / "media.json"
    m.write_text(json.dumps(list(media)))
    subprocess.run([sys.executable, root / "tools" / "make-update.py", package, out, "--media", m, *more], check=True)


if exe.exists():
    sys.exit("Lobby Tapes is already installed here: this test needs a PC without it.")

video = os.urandom(3_000_000)
release = work / "release"
release.mkdir()
(release / "clip.mp4").write_bytes(video)
clip = {"name": "clip.mp4", "tag": "media-1", "size": len(video), "sha256": hashlib.sha256(video).hexdigest()}
film = [p for p in sorted((root / "tests" / "film").iterdir()) if p.is_file()]  # the first setup's, small
for p in film:
    shutil.copy2(p, release / p.name)
make(release, media=[clip] + [{"name": p.name, "tag": "media-1", "size": p.stat().st_size,
                               "sha256": hashlib.sha256(p.read_bytes()).hexdigest()} for p in film])
u = publish(release)
N = u["build"]
small = work / "Lobby-Tapes-Setup.exe"
shutil.copy2(release / "Lobby-Tapes-Setup.exe", small)
app_file = next(f for f in u["files"] if f["kind"] == "app")
app_path = f"/r/download/{app_file['tag']}/{app_file['name']}"

step("0. No internet, and nothing installed")
p = subprocess.Popen([small], env=env(LOBBYTAPES_UPDATE_URL="http://127.0.0.1:9/r"))
wait("it says so", lambda: setup_said("No internet"), 60)
time.sleep(1.5)
picture("u0-offline-first.png")
assert p.poll() is None and not exe.exists()
p.kill()
p.wait()
print("ok: said so")

step("1. The small setup gets everything, installs it and opens the app")
server.seconds = 5
server.drop_once = {app_path}
here = log_end()
t0 = time.time()
p = subprocess.Popen([small], env=env())
wait("the program is being downloaded", lambda: (downloads / str(N) / (app_file["name"] + ".part")).exists(), 60)
time.sleep(1.5)
picture("u1-setup.png")
wait("the setup finishes", lambda: p.poll() is not None, 150)
if p.returncode:
    print((downloads / "setup.log").read_text("utf-8", "replace"))
    sys.exit(f"FAILED: the setup ended with {p.returncode}")
assert exe.exists(), "the app isn't installed"
assert (media_dir / "clip.mp4").read_bytes() == video, "the video isn't in its place"
for p in film:
    assert (media_dir / p.name).read_bytes() == p.read_bytes(), f"{p.name} isn't in its place"
assert any(path == app_path and start > 0 for path, start in server.ranges), "it didn't carry on after the line dropped"
wait("the app is open", lambda: running() and window_shown(), 20)
wait("the first setup plays its film", lambda: said("film: setup-logo.mp4", here), 20)
assert not said("can't be played", here), "a part of the film is missing"
time.sleep(4)
picture("u2-first-start.png")
print(f"ok: installed build {N} in {time.time() - t0:.0f} s, carried on at {server.ranges[0][1]:,} bytes after the drop")
quit_app()
server.seconds = 0

step("2. An older app in the tray updates itself while nobody uses the PC")
shutil.rmtree(downloads / str(N), ignore_errors=True)  # what the setup left: it would go in before the app even opens
here = log_end()
subprocess.Popen([exe, "--tray"], env=env(LOBBYTAPES_TEST_BUILD="1"))
first = wait("the app starts", running, 30)
wait("the new version is in", lambda: said(f"updated to build {N}", here), 120)
second = wait("the new version runs", running, 30)
assert second != first, "it's still the older app"
time.sleep(3)
assert not window_shown(), "it should have come back in the tray, not with its window"
print("ok: replaced and back in the tray")
wait("the download is tidied away", lambda: not (downloads / str(N)).exists(), 30)
assert not (downloads / "install.json").exists()
quit_app()

step("3. Closed before it could install: it does so when opened again")
here = log_end()
subprocess.Popen([exe], env=env(LOBBYTAPES_TEST_BUILD="1"))
wait("the new version is downloaded", lambda: (downloads / str(N) / "update.json").exists() and said("is ready to install", here), 60)
assert running(), "it shouldn't install while its window is open"
quit_app()
here = log_end()
t0 = time.time()
p = subprocess.Popen([exe], env=env(LOBBYTAPES_TEST_BUILD="1"))
wait("the new version opens", lambda: said(f"updated to build {N}", here) and running() and window_shown(), 90)
print(f"ok: updated and open again in {time.time() - t0:.0f} s")
wait("the setup closes", lambda: not ctypes.windll.user32.FindWindowW("LobbyTapesSetup", None), 20)
quit_app()

step("4. A file that isn't what it should be is thrown away")
stamp = exe.stat().st_mtime_ns
shutil.rmtree(downloads / str(N), ignore_errors=True)
good = server.files[app_path]
server.files[app_path] = good[:-1] + bytes([good[-1] ^ 1])
p = subprocess.Popen([small], env=env())
wait("it refuses the file", lambda: setup_said("isn't what it should be"), 60)
time.sleep(1.5)
picture("u3-refused.png")
wait("the app that was here opens", running, 30)
assert exe.stat().st_mtime_ns == stamp and not (downloads / str(N) / app_file["name"]).exists()
p.wait(30)
server.files[app_path] = good
quit_app()
signature = server.files.pop(LIST + ".sig")
for sig, says in ((None, "isn't signed yet"), (release_key.Key().sign(server.files[LIST]), "isn't signed by Lobby Tapes")):
    if sig:
        server.files[LIST + ".sig"] = sig
    server.sent = {}
    p = subprocess.Popen([small], env=env())
    wait(f"it says the release {says}", lambda: setup_said(says), 60)
    wait("the app that was here opens", running, 30)
    p.wait(30)
    assert app_path not in server.sent and exe.stat().st_mtime_ns == stamp, "it took something from it"
    quit_app()
server.files[LIST + ".sig"] = signature
print("ok: refused, and the version that was here opened")

step("5. No internet")
before = (downloads / "setup.log").read_text("utf-8", "replace").count("which is here already")
p = subprocess.Popen([small], env=env(LOBBYTAPES_UPDATE_URL="http://127.0.0.1:9/r", LOBBYTAPES_OFFLINE="1"))
wait("it opens the version that's here", lambda: setup_said("which is here already", before), 60)
time.sleep(0.7)
picture("u4-offline.png")
wait("the app is open", lambda: running() and window_shown(), 30)
p.wait(30)
assert exe.stat().st_mtime_ns == stamp
print("ok: said so, and the app opened")
quit_app()

step("6. An update that won't install is tried twice, then left alone")
bad = work / "bad"
make(bad, "--build", str(N + 1))
app = next(f for f in json.loads((bad / "update.json").read_text())["files"] if f["kind"] == "app")
shutil.copy2(pathlib.Path(os.environ["SystemRoot"]) / "System32" / "whoami.exe", bad / app["name"])  # ends with an error
b = json.loads((bad / "update.json").read_text())
for f in b["files"]:
    if f["kind"] == "app":
        f["size"], f["sha256"] = (bad / f["name"]).stat().st_size, hashlib.sha256((bad / f["name"]).read_bytes()).hexdigest()
(bad / "update.json").write_text(json.dumps(b))
publish(bad)
here = log_end()
subprocess.Popen([exe, "--tray"], env=env())
wait("it was tried twice", lambda: said(f"installing build {N + 1} (try 2)", here), 120)
wait("the app is back", lambda: said("(tried 2 times)", here) and running(), 60)
time.sleep(12)
assert running(), "the app didn't keep running"
assert not said(f"installing build {N + 1} (try 3)", here), "it keeps trying"
assert exe.stat().st_mtime_ns == stamp
print("ok: two tries, and the app still runs")
quit_app()

step("7. A huge update: the line drops, it's closed half-way, and a newer version comes out in between")
GB = 1 << 30
SIZE = GB * 3 // 2
big.update({f"big-{c}.mp4": Big(SIZE, seed) for c, seed in (("a", 3), ("b", 5), ("c", 7))})


def entry(name):
    return {"name": name, "tag": "media-2", "size": len(big[name]), "sha256": big[name].sha256}


def release_with(folder, build, *names):
    out = work / folder
    make(out, "--build", str(build), media=[clip] + [entry(n) for n in names])
    (out / "clip.mp4").write_bytes(video)
    return publish(out)


def sent(names):
    return sum(server.sent.get(f"/r/download/media-2/{n}", 0) for n in names)


def close():
    t = time.time()
    quit_app()
    return time.time() - t


names = sorted(big)
(downloads / "install.json").unlink(missing_ok=True)
shutil.rmtree(downloads / str(N + 1), ignore_errors=True)  # the broken one from step 6
print(f"{shutil.disk_usage(local).free / GB:.0f} GB free")
release_with("huge", N - 1, *names)
server.drop_once = {"/r/download/media-2/big-a.mp4"}
server.seconds = 8
t0 = time.time()
subprocess.Popen([exe, "--tray"], env=env(LOBBYTAPES_TEST_BUILD="1"))
wait("half of it is here", lambda: server.sent.get("/r/download/media-2/big-b.mp4", 0) > SIZE // 2, 180)
took = close()
assert took < 10, f"closing the app took {took:.0f} s"
first = sent(names)
print(f"closed after {time.time() - t0:.0f} s, in {took:.1f} s, with {first / GB:.1f} GB here")
release_with("huge2", N, *names)
server.seconds = 0
here = log_end()
t0 = time.time()
subprocess.Popen([exe, "--tray"], env=env(LOBBYTAPES_TEST_BUILD="1"))
wait("the huge update is in", lambda: said(f"updated to build {N}", here), 300)
total = first + sent(names)
print(f"ok: in after {time.time() - t0:.0f} s, {total / GB:.2f} GB sent for {3 * SIZE / GB:.2f} GB of videos")
assert total < 3 * SIZE + 100_000_000, "it downloaded something twice"
for n in names:
    with open(media_dir / n, "rb") as f:
        assert hashlib.file_digest(f, "sha256").hexdigest() == big[n].sha256, f"{n} isn't right"
wait("the new version runs", running, 30)
wait("the download is tidied away", lambda: not (downloads / str(N)).exists(), 30)
quit_app()

step("8. A small update with the same huge videos stays small")
release_with("small", N, *names)
here = log_end()
t0 = time.time()
subprocess.Popen([exe], env=env(LOBBYTAPES_TEST_BUILD="1"))
wait("it's ready", lambda: said("is ready to install", here), 60)
print(f"ok: ready {time.time() - t0:.1f} s after opening, {sum(server.sent.values()) / 1048576:.0f} MB sent")
assert not sent(names) and time.time() - t0 < 30, "it went through the videos again"
quit_app()
shutil.rmtree(downloads / str(N), ignore_errors=True)

step("9. A drive that's nearly full, and one that fills up half-way")
filler, more = work / "filler.bin", work / "more.bin"


def leave_free(gb, file):
    n = shutil.disk_usage(local).free - int(gb * GB)
    assert n > 0, "this test needs an emptier drive"
    subprocess.run(["fsutil", "file", "createnew", file, str(n)], check=True, capture_output=True)


big["big-d.mp4"] = Big(SIZE, 11)
try:
    leave_free(1.8, filler)
    release_with("full", N, *names, "big-d.mp4")
    here = log_end()
    subprocess.Popen([exe, "--tray"], env=env(LOBBYTAPES_TEST_BUILD="1"))
    wait("it says there's no room", lambda: said("There isn't enough free space", here), 60)
    assert not sent(["big-d.mp4"]) and running()
    quit_app()
    print("ok: said so before downloading anything")
    filler.unlink()
    leave_free(3.2, filler)
    server.seconds = 20
    here = log_end()
    subprocess.Popen([exe, "--tray"], env=env(LOBBYTAPES_TEST_BUILD="1"))
    wait("a part of it is here", lambda: sent(["big-d.mp4"]) > SIZE // 4, 60)
    leave_free(0.05, more)
    wait("it notices", lambda: said("This drive is full", here), 60)
    time.sleep(1)
    assert running(), "the app didn't keep running"
    assert not list(downloads.glob("*.part")) and not (downloads / str(N)).exists(), "its files are still there"
    assert (media_dir / "big-a.mp4").stat().st_size == SIZE, "the videos that were in use are gone"
    print("ok: stopped, its files are gone, and the app still runs")
finally:
    for f in (more, filler):
        f.unlink(missing_ok=True)
quit_app()
server.seconds = 0

step("10. Uninstalling takes the downloads away too")
subprocess.run([program / "Uninstall Lobby Tapes.exe", "/S"], timeout=60)
wait("it's gone", lambda: not exe.exists() and not media_dir.exists() and not downloads.exists(), 30)
print("ok: gone\n\nEverything about updates works")
shutil.rmtree(work, ignore_errors=True)
