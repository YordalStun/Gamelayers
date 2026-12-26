#!/usr/bin/env python3
"""The crew server updating itself, with real programs and a stand-in for GitHub on this machine.

  python tests/server_update.py <folder with gl_server and what comes with it>

1. By itself: the line drops half-way once, the newer version takes over, the first program stays.
2. Commands on the console are answered while and after that.
3. Switched off, it does nothing, until the owner presses the button in the app.
4. A version that doesn't come up is taken out again, and isn't tried a second time.
5. A file that isn't what it should be, or doesn't run here at all, never gets that far.
6. A release that isn't signed, or not by us, is left alone.
7. Ending the program ends the server, also after an update.
"""
import base64, hashlib, http.client, http.server, json, os, pathlib, re, shutil, signal, socket, ssl, subprocess, sys, tarfile, tempfile, threading, time, zipfile
import release_key

WIN = os.name == "nt"
package = pathlib.Path(sys.argv[1]).resolve()
work = pathlib.Path(tempfile.mkdtemp(prefix="lt-server-update-"))
NAME = "gl_server.exe" if WIN else "gl_server"
files, drop_once, asked = {}, set(), []


class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass

    def do_GET(self):
        asked.append(self.path)
        body = files.get(self.path)
        if body is None:
            return self.send_error(404)
        start = int(m[1]) if (m := re.fullmatch(r"bytes=(\d+)-", self.headers.get("Range", ""))) else 0
        self.send_response(206 if start else 200)
        self.send_header("Content-Length", str(len(body) - start))
        self.end_headers()
        end = len(body)
        if self.path in drop_once:
            drop_once.discard(self.path)
            end //= 2
        try:
            self.wfile.write(body[start:end])
        except OSError:
            pass


github = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
threading.Thread(target=github.serve_forever, daemon=True).start()
ours, LIST = release_key.Key(), "/r/latest/download/update.json"
env = {**os.environ, "LOBBYTAPES_TEST_KEY": ours.public, "LOBBYTAPES_UPDATE_URL": f"http://127.0.0.1:{github.server_port}/r"}


def release(build, change=None, wrong=False, key=ours):
    """Puts a release up: this same server under another number, or whatever `change` makes of it."""
    top = f"LobbyTapesServer-0-build{build}"
    src = work / top
    shutil.rmtree(src, ignore_errors=True)
    shutil.copytree(package, src, ignore=shutil.ignore_patterns("update"))
    if change:
        change(src)
    name = top + ("-win64.zip" if WIN else "-linux-x64.tar.gz")
    if WIN:
        with zipfile.ZipFile(work / name, "w", zipfile.ZIP_STORED) as z:
            for f in src.rglob("*"):
                if f.is_file():
                    z.write(f, f.relative_to(work))
    else:
        with tarfile.open(work / name, "w:gz", compresslevel=1) as t:
            t.add(src, top)
    data = (work / name).read_bytes()
    shutil.rmtree(src)
    files[f"/r/download/build-{build}/{name}"] = data
    sha = hashlib.sha256(data).hexdigest()
    app = [{"kind": k, "name": n, "tag": "t", "size": 1, "sha256": "0" * 64} for k, n in (("setup", "a.exe"), ("app", "b.exe"))]
    files.pop(LIST + ".sig", None)
    files[LIST] = json.dumps({
        "build": build, "version": "0", "notes": "New.", "files": app,
        "servers": [{"system": "win64" if WIN else "linux-x64", "name": name, "tag": f"build-{build}", "size": len(data), "sha256": "f" * 64 if wrong else sha}]}).encode()
    if key:
        files[LIST + ".sig"] = key.sign(files[LIST])
    return f"/r/download/build-{build}/{name}"


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class Server:
    def __init__(self, name):
        self.program, self.data, self.port = work / name / "program", work / name / "data", free_port()
        shutil.copytree(package, self.program, ignore=shutil.ignore_patterns("update"))
        self.home = self.program if WIN else self.data / "program"
        self.p = None

    def run(self, *args):
        return subprocess.run([self.program / NAME, "--data", self.data, *args], env=env, capture_output=True, text=True, timeout=60)

    def start(self):
        self.p = subprocess.Popen([self.program / NAME, "--data", self.data, "--port", str(self.port), "--bind", "127.0.0.1"], env=env,
                                  stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.until(self.answers, "the server starts")

    def answers(self):
        try:
            socket.create_connection(("127.0.0.1", self.port), 1).close()
            return True
        except OSError:
            return False

    def state(self):
        try:
            return json.loads((self.home / "update" / "state.json").read_text())
        except (OSError, ValueError):
            return {}

    def log(self):
        return (self.data / "logs" / "server.log").read_text(encoding="utf-8", errors="replace")

    def until(self, f, what, seconds=40):
        end = time.time() + seconds
        while time.time() < end:
            if f():
                return print("  ok  ", what, flush=True)
            time.sleep(0.1)
        print(self.log()[-4000:], self.state())
        sys.exit(f"FAILED: {what}")

    def updated(self, build):
        s = self.state()
        return s.get("build") == build and not s.get("trial") and self.answers()

    def stop(self):
        self.p.kill()  # as hard as it gets
        self.p.wait()
        self.until(lambda: not self.answers(), "ending the program ends the server")


def check(ok, what):
    print("  ok  " if ok else "FAILED", what, flush=True)
    if not ok:
        sys.exit(1)


def by_itself():
    print("By itself")
    s = Server("one")
    drop_once.add(release(100001))
    s.start()
    s.until(lambda: s.updated(100001), "the newer version takes over by itself, after the line dropped once")
    check(s.p.poll() is None, "the program that was started is still the same one")
    check("updated itself to build 100001" in s.log(), "the owner's log says so")
    r = s.run("--status")
    check(r.returncode == 0 and json.loads(r.stdout)["build"], "the console still answers")
    release(100002)
    s.until(lambda: s.updated(100002), "and the one after that")
    if not WIN:
        s.p.send_signal(signal.SIGTERM)
        check(s.p.wait(20) == 0, "asked to stop, it stops")
        s.start()
        s.until(lambda: s.updated(100002), "started again, the newest version runs")
        check("put in by hand" not in s.log(), "without starting over")
    s.stop()


def broken():
    print("Versions that don't work")
    s = Server("two")

    def dies(folder):  # says its version, but doesn't run
        if WIN:
            shutil.copy(pathlib.Path(os.environ["SystemRoot"]) / "System32" / "cmd.exe", folder / NAME)
        else:
            (folder / NAME).write_text('#!/bin/sh\ncase "$*" in *--version*) echo "0 build 0 (x)";; *) exit 3;; esac\n')

    release(200001, dies)
    s.start()
    s.until(lambda: s.state().get("failed") == 200001 and s.answers(), "a version that doesn't come up is taken out again")
    s.until(lambda: "tried build 200001, but it didn't run here" in s.log(), "the owner's log says so")
    before = sum("200001" in a for a in asked)
    time.sleep(5)
    check(sum("200001" in a for a in asked) == before and s.p.poll() is None, "it isn't tried again")

    release(200002, lambda f: (f / NAME).write_bytes(b"not a program"))
    s.until(lambda: "Build 200002 doesn't run on this server" in s.log(), "one that can't even start here never goes in")
    release(200003, wrong=True)
    s.until(lambda: "isn't what it should be" in s.log(), "a file with the wrong fingerprint is thrown away")
    check(s.answers() and s.state().get("build") != 200003, "the server just goes on")
    release(200004)
    s.until(lambda: s.updated(200004), "the next good one goes in")
    s.stop()


def signed():
    print("Only what we signed")
    s = Server("four")
    release(400001, key=None)
    s.start()
    s.until(lambda: "isn't signed yet" in s.log(), "a release nobody signed is left alone")
    release(400002, key=release_key.Key())
    s.until(lambda: "isn't signed by Lobby Tapes" in s.log(), "so is one signed by somebody else")
    release(400003)
    files[LIST] = files[LIST].replace(b"400003", b"400004")
    time.sleep(5)
    check(not s.state().get("build") and not any("/download/build-4" in a for a in asked), "and one that was changed after signing. Nothing was downloaded")
    release(400005)
    s.until(lambda: s.updated(400005), "a signed one goes in")
    s.stop()


def pushed():
    print("When the owner says so")
    openssl = shutil.which("openssl")
    if not openssl:
        return print("  --   no openssl here to be the owner with")
    s = Server("three")
    files.clear()
    s.run("--init", "--host", "localhost", "--port", str(s.port))
    s.run("--create-group", "Crew")
    pw = re.search(r"Temporary password: (\S+)", s.run("--add-user", "sam", "--group", "Crew", "--role", "owner").stdout)[1]
    setup = json.loads((s.data / "setup" / "sam.gl-cert").read_text())
    (work / "sam.p12").write_bytes(base64.b64decode(setup["p12_base64"]))
    for extra in (["-legacy"], []):
        if subprocess.run([openssl, "pkcs12", "-in", work / "sam.p12", "-out", work / "sam.pem", "-nodes", "-passin", "pass:" + setup["p12_password"], *extra], capture_output=True).returncode == 0:
            break
    ctx = ssl.create_default_context(cadata=setup["ca_pem"])
    ctx.load_cert_chain(work / "sam.pem")
    token = ""

    def call(method, path, body=None):
        c = http.client.HTTPSConnection("localhost", s.port, context=ctx, timeout=10)
        c.request(method, path, json.dumps(body or {}) if method == "POST" else None, {"Authorization": "Bearer " + token, "Content-Type": "application/json"})
        r = c.getresponse()
        return r.status, json.loads(r.read() or b"{}")

    s.start()
    login = {"username": "sam", "password": pw, "machine_id": "pc", "client_build": 1}
    token = call("POST", "/api/login", login)[1]["token"]
    call("POST", "/api/password", {"old_password": pw, "new_password": "sams-own-password"})
    login["password"] = "sams-own-password"
    st, j = call("POST", "/api/login", login)
    check(st == 200, "the owner signs in")
    token = j["token"]
    check(call("POST", "/admin/settings", {"auto_update": False})[0] == 200, "updating by itself is switched off")
    release(300001)
    s.until(lambda: call("GET", "/admin/overview")[1]["update"]["newest"] == 300001, "the owner sees there's a newer version")
    time.sleep(3)
    check(s.state().get("build", 0) == 0, "but it's left alone")
    check(call("POST", "/admin/update/install")[0] == 200, "until the owner presses the button")
    s.until(lambda: s.updated(300001), "then it goes in")
    u = call("GET", "/admin/overview")[1]["update"]
    check(u["build"] == 300001 and not u["by_itself"] and not u["newest"], "still signed in, on the new version")
    s.stop()


part = sys.argv[2] if len(sys.argv) > 2 else ""
try:
    for f in (by_itself, broken, signed, pushed):
        if part in ("", f.__name__):
            f()
finally:
    shutil.rmtree(work, ignore_errors=True)
print("All good")
