#!/usr/bin/env python3
"""tools/sign-release.ps1 on a real Windows, with the PowerShell that every PC has. Its key and password are made up here."""
import json, pathlib, shutil, subprocess, sys, tempfile
import release_key

script = pathlib.Path(__file__).resolve().parent.parent / "tools" / "sign-release.ps1"
work = pathlib.Path(tempfile.mkdtemp(prefix="lt-sign-"))
key, listed = work / "keys" / "release-key.json", work / "update.json"
listed.write_bytes('{"build": 7, "notes": "caf\u00e9\\n"}\n'.encode())
PW = "only for this test"


def run(*args, password=PW):
    return subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script, *args, "-KeyFile", key, "-Password", password],
                          capture_output=True, text=True, timeout=120)


def check(ok, what, r=None):
    print("  ok  " if ok else "FAILED", what, flush=True)
    if not ok:
        sys.exit(f"{r.stdout}\n{r.stderr}" if r else 1)


try:
    r = run("new-key", password="short")
    check(r.returncode and not key.exists(), "a short password is refused", r)
    r = run("new-key")
    check(r.returncode == 0 and key.exists(), "a key is made", r)
    k = json.loads(key.read_text())
    check(k["public"] in r.stdout.split(), "it shows the public half", r)
    before = key.read_bytes()
    r = run("new-key")
    check(r.returncode and key.read_bytes() == before, "a second one doesn't take its place", r)
    sig = work / "update.json.sig"
    r = run("sign", "-List", listed, password="not the password")
    check(r.returncode and not sig.exists() and "not the password" in r.stdout + r.stderr, "the wrong password signs nothing", r)
    r = run("sign", "-List", listed)
    check(r.returncode == 0 and sig.exists(), "the right one does", r)
    check(release_key.right(k["public"], listed.read_bytes(), sig.read_text()), "the signature is right")
    check(not release_key.right(k["public"], listed.read_bytes() + b" ", sig.read_text()), "and only for that list")
    key.write_text(json.dumps(k | {"public": release_key.Key().public}))
    r = run("sign", "-List", listed)
    check(r.returncode != 0, "a changed key file is noticed", r)
finally:
    shutil.rmtree(work, ignore_errors=True)
print("All good")
