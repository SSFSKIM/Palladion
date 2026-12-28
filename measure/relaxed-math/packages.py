"""Every example, shot and unseen film as a package: packages.py OUT. From the checkout's root, in tools/env. OUT/list.json: name, frames, fps."""
import concurrent.futures as cf, json, os, shutil, subprocess, sys
from pathlib import Path
sys.path[:0] = ["cpp/render/source/tests", "perf/c11"]
import video, suite
ROOT, out = video.ROOT, Path(sys.argv[1]).resolve()
out.mkdir(parents=True, exist_ok=True)
jobs = {n: ("shot", n) for n in [*suite.SHOTS, *suite.NATIVE_CUTS]}
for f in sorted((ROOT / "examples").glob("*/scene.py")):
    jobs.setdefault(f.parent.name, ("scene", f))
for f in sorted((ROOT / "perf/c11/unseen").glob("*/*/scene.py")):
    kind = f.parent.parent.name
    jobs[("again_" if kind == "1-again" else "unseen_") + f.parent.name] = ("scene", f)
REHEARSE = {"unseen_" + n for n in "1d_motion asymptotes atom_spectra computing_limits graphs life_star molarity_representations properties_k riemann_sums".split()}
def one(name):
    kind, src = jobs[name]
    pack = out / f"{name}.pldn"
    if pack.exists(): return name, None
    try:
        if kind == "shot":
            sub = out / f"{name}.d"; shutil.rmtree(sub, ignore_errors=True); sub.mkdir()
            shutil.move(video.build_packages([src], sub)[src]["path"], pack); shutil.rmtree(sub)
            return name, None
        root = out / f"{name}.d"; shutil.rmtree(root, ignore_errors=True)
        rt = Path(f"/tmp/n2rlx-{os.getuid()}-{name}"); shutil.rmtree(rt, ignore_errors=True); rt.mkdir(mode=0o700)
        env = dict(os.environ, PALLADION_RUNTIME_DIR=str(rt), PALLADION_CACHE_DIR=str(out / "cache"))
        r = subprocess.run([sys.executable, src, "--build", "--no-cache", *(["--rehearse"] if name in REHEARSE else []), "--out", root], cwd=ROOT, env=env, capture_output=True, text=True, timeout=1500)
        subprocess.run([video.BUILD / "bin/palladion", "daemon", "stop", "--wait", "30"], cwd=ROOT, env=env, capture_output=True, timeout=60)
        shutil.rmtree(rt, ignore_errors=True)
        if r.returncode: return name, f"exit {r.returncode}: {(r.stderr or r.stdout)[-400:]}"
        made = sorted(root.rglob("*.pldn"), key=lambda p: -p.stat().st_size)  # of a film of several scenes, the largest
        if not made: return name, "no package among " + str([p.name for p in root.iterdir()])
        jobs_made = [j for f in root.rglob("report.json") for j in json.loads(f.read_text()).get("jobs", []) if j.get("job") == "build"]
        (out / f"{name}.frames").write_text(json.dumps([[j.get("package_hash"), j.get("frames")] for j in jobs_made]))
        shutil.copyfile(made[0], pack); shutil.rmtree(root)
        return name, None
    except Exception as e:
        return name, repr(e)[-400:]
with cf.ThreadPoolExecutor(int(os.getenv("JOBS", "6"))) as pool:
    for name, why in pool.map(one, jobs):
        if why: print("FAILED", name, why, flush=True)
rows = []
for name in jobs:
    p = out / f"{name}.pldn"
    if p.exists():
        r = subprocess.run([video.BUILD / "cpp/ir/pld-ir", "keys", p, "--steps", "1"], capture_output=True)
        said = out / f"{name}.frames"
        frames = len(r.stdout.splitlines()) if not r.returncode else min((f for _, f in json.loads(said.read_text()) if f), default=0) if said.exists() else 0
        if not frames: print("no frame count", name); p.unlink()
        else: rows.append({"name": name, "frames": frames})
(out / "list.json").write_text(json.dumps(rows))
print(len(rows), "of", len(jobs), "packages")
