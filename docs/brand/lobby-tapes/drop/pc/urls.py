import json,os,hashlib,urllib.request,re,glob,zipfile,io
from concurrent.futures import ThreadPoolExecutor
H={'User-Agent':'asset-fetch/1.0'}; get=lambda u:urllib.request.urlopen(urllib.request.Request(u,headers=H),timeout=300).read()
used=[l.split() for l in open('../drop/used.txt')]; files=sorted({u for u, in used})+[f for f in glob.glob('assets_hd/**/*',recursive=True) if os.path.isfile(f)]
files=[f for f in files if f.startswith('assets')]; h={f:hashlib.md5(open(f,'rb').read()).hexdigest() for f in files}
keys=set()
for f in files:
    p=f.split('/')
    if p[1]=='tex': keys.add(re.sub(r'_(diff|nor|rough|disp|ao|arm)\.\w+$','',p[-1]))
    elif p[1]!='leaf': keys.add(p[1])
def walk(x,o):
    if isinstance(x,dict):
        if 'url' in x and 'md5' in x: o[x['md5']]=(x['url'],x['size'])
        for v in x.values(): walk(v,o)
    return o
M={}
with ThreadPoolExecutor(8) as ex:
    for r in ex.map(lambda k:walk(json.loads(get('https://api.polyhaven.com/files/'+k)),{}),sorted(keys)): M.update(r)
sha=lambda b:hashlib.sha256(b).hexdigest(); out=[]; miss=[]
for f in files:
    if h[f] in M: out.append(dict(to='forest/'+f,url=M[h[f]][0],size=M[h[f]][1],sha256=sha(open(f,'rb').read())))
    else: miss.append(f)
left=set(miss)
for k in sorted({f.split('/')[2] for f in miss if '/leaf/' in f}):
    for r in ('2K-PNG','4K-PNG','8K-PNG'):
        u=f'https://ambientcg.com/get?file={k}_{r}.zip'
        try: b=get(u); z=zipfile.ZipFile(io.BytesIO(b))
        except Exception: continue
        D={hashlib.md5(z.read(n)).hexdigest():n for n in z.namelist()}; m={D[h[f]]:'forest/'+f for f in left if f'/{k}/' in f and h[f] in D}
        if m: out.append(dict(to=f'dl/{k}_{r}.zip',url=u,size=len(b),sha256=sha(b),pick=m)); left-={v[7:] for v in m.values()}
json.dump(out,open('../drop/files.json','w'),indent=0); print(len(out),'files',sum(o['size'] for o in out)/1e6,'MB; not matched',sorted(left)[:40],len(left),sum(os.path.getsize(f) for f in left)/1e6)
