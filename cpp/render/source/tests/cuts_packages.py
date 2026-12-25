"""Builds the packages of N2's list of the cuts into OUT/<name>.pldn (a throwaway branch). From a checkout's root, in
tools/env. OUT/built.txt has a line for each, and why one was not built."""
import concurrent.futures, json, os, shutil, subprocess, sys
from pathlib import Path
ROOT = Path(__file__).resolve().parents[4]
out = Path(sys.argv[1]).resolve()
only = set(sys.argv[2:])
out.mkdir(exist_ok=True)
jobs = {}
for d in sorted((ROOT / "examples").iterdir()):
    if (d / "scene.py").exists():
        jobs[f"ex.{d.name}"] = [d / "scene.py"]
for d in sorted((ROOT / "perf/c11/library").iterdir()):
    if (d / "scene.py").exists():
        jobs[f"lib.{d.name}"] = [d / "scene.py"]
for d in sorted((ROOT / "perf/c11/unseen/1").iterdir()):
    if (d / "scene.py").exists():
        jobs[f"unseen.{d.name}"] = [d / "scene.py"]
own = ROOT / "cpp/render/source/tests/cuts_scenes.py"
for name in ("finish_flat", "finish_3d", "finish_glass", "copies_6000", "copies_100000", "glass"):
    jobs[f"own.{name}"] = [own, name]
for spec in ("shapes:1024", "shapes:16384", "letters:4096", "letters:16384", "curves:256", "curves:1024", "cards:64", "cards:1024", "films:256", "films:8192",
             "films_deep:4", "films_deep:16", "films_deep:64", "surfaces:256", "surfaces:2048", "suns:16", "panels:16", "labels:256"):
    jobs[f"count.{spec.replace(':', '')}"] = [own, spec]


def build(name):
    to = out / name
    run_dir = out / "rt" / name
    run_dir.mkdir(parents=True, exist_ok=True, mode=0o700)
    env = dict(os.environ, PALLADION_RUNTIME_DIR=str(run_dir), PALLADION_CACHE_DIR=str(out / "cache"))
    try:
        r = subprocess.run([sys.executable, *map(str, jobs[name]), "--build", "--no-cache", "--out", str(to)], cwd=ROOT, env=env, capture_output=True, text=True, timeout=1500)
        tail = (r.stderr or r.stdout)[-400:].replace("\n", " ")
    except subprocess.TimeoutExpired:
        r, tail = None, "timed out"
    subprocess.run([ROOT / "build/release/bin/palladion", "daemon", "stop", "--wait", "30"], cwd=ROOT, env=env, capture_output=True)
    made = sorted(to.rglob("*.pldn")) if to.exists() else []
    for p in made:
        n = name if len(made) == 1 else f"{name}.{p.stem if p.stem != 'scene' else p.parent.name}"
        shutil.copyfile(p, out / f"{n}.pldn")
    line = f"{name}: {len(made)} packages" + ("" if made else f", NOT BUILT: {tail}")
    print(line, flush=True)
    return line


names = [n for n in jobs if (not only or n in only) and not list(out.glob(f"{n}*.pldn"))]
with concurrent.futures.ThreadPoolExecutor(10) as pool:
    lines = list(pool.map(build, names))
with (out / "built.txt").open("a") as f:
    f.write("\n".join(lines) + "\n")
