"""Fetches the sharp scans for the close-up (all CC0: Poly Haven, ambientCG) into assets_hd/. Run from the forest's working folder."""
import io, json, os, urllib.request, zipfile
from concurrent.futures import ThreadPoolExecutor
H = {"User-Agent": "asset-fetch/1.0"}; get = lambda u: urllib.request.urlopen(urllib.request.Request(u, headers=H), timeout=600).read()
def save(u, p):
    if not os.path.exists(p): os.makedirs(os.path.dirname(p), exist_ok=True); b = get(u); open(p + ".part", "wb").write(b); os.replace(p + ".part", p)
def tex(k):
    f = json.loads(get("https://api.polyhaven.com/files/" + k)); o = []
    for m, n in (("Diffuse", "diff"), ("nor_gl", "nor"), ("Rough", "rough"), ("Displacement", "disp"), ("AO", "ao")):
        if m in f: q = f[m]["8k"]; e = "png" if n == "disp" and "png" in q else "jpg" if "jpg" in q else sorted(q)[0]; save(q[e]["url"], f"assets_hd/tex/{k}_{n}.{e}"); o.append(n + "." + e)
    return k, o
def model(k):
    f = json.loads(get("https://api.polyhaven.com/files/" + k))["blend"]; r = "4k" if "4k" in f else sorted(f)[-1]; b = f[r]["blend"]; d = f"assets_hd/{k}"; save(b["url"], f"{d}/{k}.blend")
    for p, i in b["include"].items(): assert ".." not in p; save(i["url"], f"{d}/{p}")
    return k, r
def leaf(k):
    for r in ("8K-PNG", "4K-PNG"):
        try: z = zipfile.ZipFile(io.BytesIO(get(f"https://ambientcg.com/get?file={k}_{r}.zip")))
        except Exception: continue
        os.makedirs("assets_hd/leaf/" + k, exist_ok=True)
        for n in z.namelist():
            if n.endswith(".png"): m = os.path.basename(n).replace(r, "HD"); open(f"assets_hd/leaf/{k}/{m}", "wb").write(z.read(n))
        return k, r
with ThreadPoolExecutor(6) as ex:
    J = [ex.submit(tex, "forest_leaves_02")] + [ex.submit(model, k) for k in ("moss_01", "root_cluster_02", "pine_roots", "bark_debris_01", "shrub_sorrel_01", "dry_branches_medium_01")] + [ex.submit(leaf, k) for k in ("LeafSet014", "LeafSet008", "LeafSet015", "LeafSet024")]
    for j in J:
        try: print(j.result(), flush=True)
        except Exception as e: print("missing", repr(e), flush=True)
