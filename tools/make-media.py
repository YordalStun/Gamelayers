#!/usr/bin/env python3
"""Gets the videos and sounds ready for a release of their own, and writes the list of them.

  tools/make-media.py <folder with the files> <tag, like media-1> <out folder> [--list installer/media.json]

A file that's the same as in the list so far keeps its old release and isn't put in the out folder, so
nobody downloads it twice. Everything in the out folder goes into the GitHub release with that tag.
"""
import argparse, json, pathlib, re, shutil, sys
from hashlib import sha256

ROOT = pathlib.Path(__file__).resolve().parent.parent
a = argparse.ArgumentParser()
a.add_argument("folder", type=pathlib.Path)
a.add_argument("tag")
a.add_argument("out", type=pathlib.Path)
a.add_argument("--list", type=pathlib.Path, default=ROOT / "installer" / "media.json")
o = a.parse_args()

if not re.fullmatch(r"media-[0-9]+", o.tag):
    sys.exit("The tag has to look like media-1.")
if o.out.exists() and any(o.out.iterdir()):
    sys.exit(f"{o.out} isn't empty.")
before = {m["name"]: m for m in json.loads(o.list.read_text())} if o.list.exists() else {}
if any(m["tag"] == o.tag for m in before.values()):
    sys.exit(f"{o.tag} is in the list already: a release that's out never changes, take the next number.")
o.out.mkdir(parents=True, exist_ok=True)
files, new = [], 0
for p in sorted(o.folder.iterdir()):
    if not p.is_file():
        continue
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]*", p.name) or ".t." in p.name:
        sys.exit(f"{p.name}: only letters, digits, dots and dashes, and no half-made files.")
    if p.stat().st_size >= 2 << 30:
        sys.exit(f"{p.name} is {p.stat().st_size / (1 << 30):.1f} GB: GitHub takes files of up to 2 GB. Cut it in two or make it smaller.")
    h = sha256()
    with open(p, "rb") as f:
        while b := f.read(1 << 20):
            h.update(b)
    m = {"name": p.name, "tag": o.tag, "size": p.stat().st_size, "sha256": h.hexdigest()}
    old = before.get(p.name)
    if old and (old["size"], old["sha256"]) == (m["size"], m["sha256"]):
        m = old
    else:
        shutil.copy2(p, o.out / p.name)
        new += m["size"]
    files.append(m)
if not files:
    sys.exit(f"There's nothing in {o.folder}.")
gone = sorted(set(before) - {m["name"] for m in files})
o.list.write_text("[\n" + ",\n".join("  " + json.dumps(m) for m in files) + "\n]\n")
print(f"{o.tag}: {sum(m['tag'] == o.tag for m in files)} new files, {new / 1048576:.1f} MB. In the list: {len(files)}, {sum(m['size'] for m in files) / 1048576:.1f} MB.",
      f"No longer in it: {', '.join(gone)}." if gone else "")
