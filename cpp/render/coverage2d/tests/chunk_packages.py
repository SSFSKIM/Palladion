"""THROWAWAY: builds the five scenes whose composite is timed into OUT/<name>.pldn. From a checkout's root, in tools/env."""
import os, shutil, subprocess, sys
from pathlib import Path
ROOT = Path(__file__).resolve().parents[4]
out = Path(sys.argv[1]).resolve()
out.mkdir(parents=True, exist_ok=True)
SCENES = dict(illustration="library/illustration", raindrop="library/raindrop", accumulation="unseen/1/accumulation", ivt="unseen/1/ivt", orbits="unseen/1/orbits")
for name, where in SCENES.items():
    if (out / f"{name}.pldn").exists(): continue
    to = out / "made" / name
    r = subprocess.run([sys.executable, ROOT / "perf/c11" / where / "scene.py", "--build", "--no-cache", "--out", to], cwd=ROOT,
                       env=dict(os.environ, PALLADION_CACHE_DIR=str(out / "cache")), capture_output=True, text=True, timeout=1500)
    made = sorted(to.rglob("*.pldn")) if to.exists() else []
    if len(made) != 1: sys.exit(f"{name}: {len(made)} packages: {(r.stderr or r.stdout)[-800:]}")
    shutil.copyfile(made[0], out / f"{name}.pldn")
    print(name, "built", flush=True)
subprocess.run([ROOT / "build/release/bin/palladion", "daemon", "stop", "--wait", "30"], cwd=ROOT, capture_output=True)
shutil.rmtree(out / "made", ignore_errors=True), shutil.rmtree(out / "cache", ignore_errors=True)
