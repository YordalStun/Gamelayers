#!/usr/bin/env python3
"""Writes themes/index.json, the list the app reads, from every themes/<id>/theme.json and the files next to it.

  tools/make-theme-index.py            write it (the serial goes up when something changed)
  tools/make-theme-index.py --check    only say whether it's up to date (the build does this)

A theme that people have already: raise its version when you change a file. Files: <place>.jpg stands still and
<place>.mp4 moves, for library, game, match, crew and settings. library.jpg has to be there.
<from>-<to>.mp4 with <from>-<to>.json is the way from one page to another, and an .m4a with the same name as a page or a
way is its sound. See docs/THEMES.md.
"""
import argparse, hashlib, json, pathlib, re, sys

ROOT = pathlib.Path(__file__).resolve().parent.parent / "themes"
PLACES = ["library", "game", "match", "crew", "settings"]
ORDER = ["forest", "deep-sea"]  # the first ones in the picker; others follow by name

def one(folder):
    t = json.loads((folder / "theme.json").read_text(encoding="utf-8"))
    if t["id"] != folder.name or not re.fullmatch(r"[a-z0-9][a-z0-9-]*", t["id"]) or t["id"] == "low":
        sys.exit(f"{folder.name}: its id has to be the folder's name, small letters and dashes")
    for k, v in t.get("colours", {}).items():
        if not re.fullmatch(r"#[0-9a-fA-F]{6}", v):
            sys.exit(f"{folder.name}: {k} isn't a colour like #0a100b")
    files = []
    for name in [f"{p}.{e}" for p in PLACES for e in ("jpg", "mp4")]:  # the page you see first is fetched first
        p = folder / name
        if not p.exists():
            continue
        b = p.read_bytes()
        if len(b) > 40 << 20:
            sys.exit(f"{folder.name}/{name} is {len(b) >> 20} MB. Everything in here stays in the project for good: keep it under 40 MB.")
        files.append({"name": name, "size": len(b), "sha256": hashlib.sha256(b).hexdigest()})
    def sound(p):
        b = p.read_bytes()
        if len(b) > 3 << 20:
            sys.exit(f"{folder.name}/{p.name} is {len(b) >> 20} MB: a sound stays under 3 MB")
        return {"name": p.name, "size": len(b), "sha256": hashlib.sha256(b).hexdigest()}
    sounds = [{"place": q, **sound(folder / f"{q}.m4a")} for q in PLACES if (folder / f"{q}.m4a").exists()]
    moves = []
    for a, b in [(a, b) for a in PLACES for b in PLACES if a != b]:  # library-game.mp4 with library-game.json: how the pages move in it
        p = folder / f"{a}-{b}.mp4"
        if not p.exists():
            continue
        x, how = p.read_bytes(), json.loads(p.with_suffix(".json").read_text(encoding="utf-8"))
        if len(x) > 40 << 20:
            sys.exit(f"{folder.name}/{p.name} is {len(x) >> 20} MB: keep it under 40 MB")
        if set(how) - {"grows", "leaving", "coming", "covered"}:
            sys.exit(f"{folder.name}/{p.stem}.json: only grows, leaving, coming and covered belong in it")
        moves.append({"from": a, "to": b, "name": p.name, "size": len(x), "sha256": hashlib.sha256(x).hexdigest(), **how, **({"sound": sound(p.with_suffix(".m4a"))} if p.with_suffix(".m4a").exists() else {})})
    if not any(f["name"] == "library.jpg" for f in files):
        sys.exit(f"{folder.name}: library.jpg is missing")
    extra = {p.name for p in folder.iterdir()} - {"theme.json"} - {f["name"] for f in files} - {m["name"] for m in moves} - {m["name"][:-3] + "json" for m in moves} - {x["name"] for x in sounds} - {m["sound"]["name"] for m in moves if "sound" in m}
    if extra:
        sys.exit(f"{folder.name}: what are {', '.join(sorted(extra))}?")
    return {**{k: t[k] for k in ("id", "name", "line", "version", "min_build")}, "colours": t.get("colours", {}), "files": files, **({"sounds": sounds} if sounds else {}), **({"moves": moves} if moves else {})}

def compact(x):  # rows of numbers on one line
    s = json.dumps(x, indent=1)
    return re.sub(r"\[[-\d.,\s\[\]e]+\]", lambda m: re.sub(r"\s+", "", m.group(0)), s)

a = argparse.ArgumentParser()
a.add_argument("--check", action="store_true")
o = a.parse_args()
themes = [one(p.parent) for p in ROOT.glob("*/theme.json")]
themes.sort(key=lambda t: (ORDER.index(t["id"]) if t["id"] in ORDER else 99, t["name"]))
out = ROOT / "index.json"
old = json.loads(out.read_text(encoding="utf-8")) if out.exists() else {"serial": 0, "themes": []}
if old["themes"] == themes:
    print(f"themes/index.json is up to date: {len(themes)} themes, number {old['serial']}")
    sys.exit()
if o.check:
    sys.exit("themes/index.json is out of date: run tools/make-theme-index.py")
was = {t["id"]: t for t in old["themes"]}
for t in themes:
    if t["id"] in was and was[t["id"]] != t and was[t["id"]]["version"] == t["version"]:
        print(f"note: {t['id']} changed but is still version {t['version']}")
out.write_text(compact({"schema": 1, "serial": old["serial"] + 1, "themes": themes}) + "\n", encoding="utf-8", newline="\n")
print(f"themes/index.json: {len(themes)} themes, number {old['serial'] + 1}, " + ", ".join(f"{t['name']} {sum(f['size'] for f in t['files'] + t.get('sounds', []) + t.get('moves', []) + [m['sound'] for m in t.get('moves', []) if 'sound' in m]) / 1e6:.1f} MB" for t in themes))
