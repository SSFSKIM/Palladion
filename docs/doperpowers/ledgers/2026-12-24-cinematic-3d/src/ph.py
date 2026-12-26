"""ph.py <dir> <res> name... : fetch Poly Haven models (.blend with its images) or surfaces (jpg/exr maps) or skies (hdr) by name, into <dir>/<name>/"""
import sys, os, json, urllib.request, concurrent.futures as cf, re
UA = {"User-Agent": "generic-client"}
def get(u): return urllib.request.urlopen(urllib.request.Request(u, headers=UA), timeout=120).read()
def put(u, p):
    os.makedirs(os.path.dirname(p), exist_ok=True)
    if not os.path.exists(p):
        b = get(u); open(p + ".part", "wb").write(b); os.replace(p + ".part", p)
    return os.path.getsize(p)
def near(d, res): return res if res in d else sorted(d, key=lambda k: abs(int(k[:-1]) - int(res[:-1])))[0]
def one(root, name, res):
    assert re.fullmatch(r"[A-Za-z0-9_\-]+", name); fs = json.loads(get(f"https://api.polyhaven.com/files/{name}")); d = os.path.join(root, name); jobs = []
    if "hdri" in fs: r = near(fs["hdri"], res); jobs.append((fs["hdri"][r]["hdr"]["url"], f"{name}.hdr"))
    elif "fbx" in fs or "Diffuse" not in fs:
        r = near(fs["blend"], res); b = fs["blend"][r]["blend"]; jobs.append((b["url"], f"{name}.blend"))
        for k, i in b.get("include", {}).items():
            k = os.path.normpath(k); assert not k.startswith(("..", "/")); jobs.append((i["url"], k))
    else:
        for k in ("Diffuse", "Rough", "nor_gl", "Displacement", "Metal", "AO", "Translucent", "Alpha", "Mask"):
            if k in fs:
                m = fs[k]; q = m[near(m, res)]; f = (q.get("png") if k == "Displacement" else None) or q.get("jpg") or list(q.values())[0]; jobs.append((f["url"], os.path.basename(f["url"])))
    n = sum(put(u, os.path.join(d, k)) for u, k in jobs); return f"{name}: {len(jobs)} files, {n / 1e6:.1f} MB"
if __name__ == "__main__":
    root, res, names = sys.argv[1], sys.argv[2], sys.argv[3:]
    with cf.ThreadPoolExecutor(8) as ex:
        for n, f in {n: ex.submit(one, root, n, res) for n in names}.items():
            try: print(f.result(), flush=True)
            except Exception as e: print(n, "FAILED", repr(e), flush=True)
