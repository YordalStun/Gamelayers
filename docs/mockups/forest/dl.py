import json,os,urllib.request,zipfile,io
from concurrent.futures import ThreadPoolExecutor
H={'User-Agent':'asset-fetch/1.0'}
def get(u): return urllib.request.urlopen(urllib.request.Request(u,headers=H),timeout=600).read()
def save(u,p):
    if os.path.exists(p): return
    os.makedirs(os.path.dirname(p),exist_ok=True); b=get(u); open(p,'wb').write(b)
def model(a):
    k,res=a
    try:
        f=json.loads(get('https://api.polyhaven.com/files/'+k))['blend'];r=res if res in f else sorted(f)[0]
        b=f[r]['blend'];d=f'assets/{k}';save(b['url'],f'{d}/{k}.blend')
        for p,i in b['include'].items():
            assert '..' not in p; save(i['url'],f'{d}/{p}')
        return k,r,b['size']>>20
    except Exception as e: return k,'ERR',repr(e)
def tex(k):
    try:
        f=json.loads(get('https://api.polyhaven.com/files/'+k)); o=[]
        for m,n in(('Diffuse','diff'),('nor_gl','nor'),('Rough','rough'),('Displacement','disp')):
            if m in f:
                fm=f[m]['2k']; e='jpg' if 'jpg' in fm else 'png'; save(fm[e]['url'],f'assets/tex/{k}_{n}.{e}'); o.append(n)
        return k,o
    except Exception as e: return k,'ERR',repr(e)
def acg(k):
    try:
        z=zipfile.ZipFile(io.BytesIO(get(f'https://ambientcg.com/get?file={k}_2K-PNG.zip')));os.makedirs('assets/leaf/'+k,exist_ok=True)
        for n in z.namelist():
            if n.endswith('.png'): open(f'assets/leaf/{k}/'+os.path.basename(n),'wb').write(z.read(n))
        return k,z.namelist()
    except Exception as e: return k,'ERR',repr(e)
M=[(k,'1k') for k in 'nettle_plant shrub_sorrel_01 moss_01 grass_medium_01 dry_branches_medium_01 bark_debris_01 fir_tree_01 fir_sapling_medium tree_small_02 weed_plant_02 celandine_01 searsia_burchellii'.split()]+[(k,'2k') for k in 'fern_02 tree_stump_01 dead_tree_trunk_02 rock_moss_set_01 root_cluster_02 pine_roots'.split()]
with ThreadPoolExecutor(6) as ex:
    for r in ex.map(model,M): print(r)
    for r in ex.map(tex,'tree_bark_03 jolcham_oak_bark_01 bark_brown_02 bark_willow_02 forest_leaves_03 leaves_forest_ground forest_leaves_02 dry_decay_leaves'.split()): print(r)
    for r in ex.map(acg,'LeafSet014 LeafSet024 LeafSet008 LeafSet015'.split()): print(r)
