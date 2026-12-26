#!/usr/bin/env python3
"""Writes packs/index.json, the list the app's game pack store reads, from packs/*/pack.json.
Run it after changing a pack (and raise the pack's "version"). --check only says whether it's up to date."""
import hashlib, json, pathlib, sys

root = pathlib.Path(__file__).resolve().parent.parent / 'packs'
out = root / 'index.json'
packs = []
for f in sorted(root.glob('*/pack.json')):
    b = f.read_bytes()
    p = json.loads(b)
    packs.append({'id': p['id'], 'name': p['name'], 'tells': p['tells'], 'needs': 'steps' if p.get('guide') else 'switch' if p.get('setup') else '',
                  'version': p['version'], 'min_build': p.get('min_build', 0), 'size': len(b), 'sha256': hashlib.sha256(b).hexdigest(), 'runs': p['runs']})
old = json.loads(out.read_text('utf8')) if out.exists() else {'serial': 0, 'packs': []}
if old['packs'] == packs:
    print(f'{len(packs)} packs, up to date')
    sys.exit(0)
if '--check' in sys.argv:
    print('packs/index.json is out of date: run tools/make-pack-index.py')
    sys.exit(1)
before = {p['id']: p for p in old['packs']}
for p in packs:
    o = before.get(p['id'])
    if o and o['sha256'] != p['sha256'] and o['version'] >= p['version'] and '--same-version' not in sys.argv:
        print(f"{p['id']}: the pack changed, so raise its version (or --same-version if nobody has it yet)")
        sys.exit(1)
lines = ',\n'.join('    ' + json.dumps(p, ensure_ascii=False) for p in packs)
out.write_bytes(f'{{\n  "schema": 1,\n  "serial": {old["serial"] + 1},\n  "packs": [\n{lines}\n  ]\n}}\n'.encode())
print(f'{len(packs)} packs written, list number {old["serial"] + 1}')
