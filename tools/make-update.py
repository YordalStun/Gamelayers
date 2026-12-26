#!/usr/bin/env python3
"""Puts a release together: the files people download from GitHub and update.json, the list the app and
the small setup read (common/include/gl/update.h).

  tools/make-update.py <package folder> <release folder> [--build N] [--news NEWS.md] [--media media.json] [--extra FILE ...]

The package folder is what tools/package.sh made. The news is the first part of NEWS.md. Videos and
pictures stay in a release of their own (installer/media.json lists them), so an update doesn't bring
them again.
"""
import argparse, hashlib, json, pathlib, shutil, sys

ROOT = pathlib.Path(__file__).resolve().parent.parent


def sha256(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        while b := f.read(1 << 20):
            h.update(b)
    return h.hexdigest()


def news(p):
    """The lines under the first heading, without markdown."""
    out, inside = [], False
    for line in p.read_text(encoding="utf-8").splitlines():
        if line.startswith("## "):
            if inside:
                break
            inside = True
        elif inside and line.strip():
            out.append(line.strip().removeprefix("- ").strip())
    return "\n".join(out)


def main():
    a = argparse.ArgumentParser()
    a.add_argument("package", type=pathlib.Path)
    a.add_argument("out", type=pathlib.Path)
    a.add_argument("--build", type=int, help="only for tests: pretend to be this build")
    a.add_argument("--news", type=pathlib.Path, default=ROOT / "NEWS.md")
    a.add_argument("--media", type=pathlib.Path, default=ROOT / "installer" / "media.json")
    a.add_argument("--extra", type=pathlib.Path, nargs="*", default=[])
    o = a.parse_args()

    version, _, build = (o.package / "BUILD.txt").read_text().split()[:3]  # "0.1.0 build 57 (abc1234)"
    if "-dirty" in (o.package / "BUILD.txt").read_text():
        sys.exit("This was built from files that aren't in git: not a release.")
    build = int(build)
    n = o.build or build
    tag = f"build-{n}"
    text = news(o.news)
    if not text:
        sys.exit(f"{o.news} doesn't say what's new.")

    o.out.mkdir(parents=True, exist_ok=True)
    label = f"{version}-build{build}"
    files = []
    for kind, src, name in (("setup", "Lobby-Tapes-Setup.exe", "Lobby-Tapes-Setup.exe"),
                            ("app", f"LobbyTapes-Setup-{label}.exe", f"LobbyTapes-{label}-full.exe")):
        shutil.copy2(o.package / src, o.out / name)
        files.append({"kind": kind, "name": name, "tag": tag, "size": (o.out / name).stat().st_size, "sha256": sha256(o.out / name)})
    for m in json.loads(o.media.read_text()):
        files.append({"kind": "media", **{k: m[k] for k in ("name", "tag", "size", "sha256")}})
    servers = []  # the crew server gets its own from here (server/src/updater.cpp)
    for e in o.extra:
        shutil.copy2(e, o.out / e.name)
        for system, end in (("win64", "-win64.zip"), ("linux-x64", "-linux-x64.tar.gz")):
            if e.name.startswith("LobbyTapesServer-") and e.name.endswith(end):
                servers.append({"system": system, "name": e.name, "tag": tag, "size": e.stat().st_size, "sha256": sha256(e)})
    (o.out / "update.json").write_text(json.dumps({"build": n, "version": version, "notes": text, "files": files, "servers": servers}, indent=2) + "\n")

    lines = "\n".join(f"- {l}" for l in text.splitlines())
    (o.out.parent / f"{o.out.name}-notes.md").write_text(
        f"**New here? Download `Lobby-Tapes-Setup.exe` below and open it.** It gets the rest by itself.\n\n"
        f"Already have Lobby Tapes? It updates itself. To do it now: Settings, About, Updates.\n\n{lines}\n", encoding="utf-8")
    print(f"{tag}: {len(files)} files, {sum(f['size'] for f in files) / 1048576:.1f} MB")


main()
