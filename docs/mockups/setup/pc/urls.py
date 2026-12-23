import json,os,hashlib,urllib.request,re
from concurrent.futures import ThreadPoolExecutor
H={'User-Agent':'asset-fetch/1.0'}
get=lambda u:urllib.request.urlopen(urllib.request.Request(u,headers=H),timeout=60).read()
d=json.load(open('fin/imgs.json')); files=sorted({i['p'].split('scratchpad/')[-1] for i in d})
def md5(p): return hashlib.md5(open(p,'rb').read()).hexdigest()
loc={f:md5(f) for f in files}
keys=set()
for f in files:
    m=re.match(r'forest/assets/([^/]+)/',f)
    if not m: continue
    k=m[1]
    if k=='tex': keys.add(re.sub(r'_(diff|nor|rough|disp|ao|arm|nor_gl|metal|spec|bump)\.\w+$','',os.path.basename(f)))
    elif k!='leaf': keys.add(re.sub(r'_[124]k$','',k))
def walk(x,o):
    if isinstance(x,dict):
        if 'url' in x and 'md5' in x: o[x['md5']]=(x['url'],x['size'])
        for v in x.values(): walk(v,o)
    return o
def one(k):
    try: return k,walk(json.loads(get('https://api.polyhaven.com/files/'+k)),{})
    except Exception as e: return k,repr(e)
M={}
with ThreadPoolExecutor(8) as ex:
    for k,r in ex.map(one,sorted(keys)):
        if isinstance(r,str): print(k,r)
        else: M.update(r)
out=[];miss=[]
for f,h in loc.items():
    sha=hashlib.sha256(open(f,'rb').read()).hexdigest()
    if h in M: out.append(dict(f=f,url=M[h][0],size=M[h][1],sha256=sha))
    else: miss.append((f,os.path.getsize(f)))
json.dump(out,open('pc/tex.json','w'),indent=0); print(len(out),'matched',sum(o['size'] for o in out)/1e6,'MB'); print('not matched',len(miss),sum(m[1] for m in miss)/1e6,miss)
