#!/usr/bin/env python3
"""The trial's films as packages of this checkout's engine: films.py DIRECTORY [NAME...]. Each is NAME.pldn, and of a film of
several shots NAME-1.pldn and on. A film that fails is named and the others are made."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import video  # noqa: E402

ROOT, BIN = video.ROOT, video.BUILD / "bin"
LIBRARY = (*video.SHOTS, "raindrop")
SCRIPTS = {"painted": HERE / "painted.py", "life_star": ROOT / "perf/c11/unseen/2/life_star/scene.py", "cats": ROOT / "perf/c11/unseen/1/cats/scene.py"}


def script(name, out):
    with tempfile.TemporaryDirectory(prefix="pld-", dir="/tmp") as tmp:
        root = Path(tmp)
        (root / "rt").mkdir(mode=0o700)
        env = dict(os.environ, PALLADION_RUNTIME_DIR=str(root / "rt"), PALLADION_CACHE_DIR=str(root / "cache"), PALLADION_DAEMON=str(BIN / "palladiond"), PALLADION_DAEMON_IDLE_EXIT="60")
        shutil.copytree(SCRIPTS[name].parent, root / "src", ignore=shutil.ignore_patterns("__pycache__"))
        try:
            subprocess.run([sys.executable, root / "src" / SCRIPTS[name].name, "--build", "--rehearse", "--no-cache", "--out", root / "out"], env=env, cwd=root / "src", check=True, timeout=1500)
        finally:
            subprocess.run([BIN / "palladion", "daemon", "stop", "--wait", "30"], env=env, capture_output=True)
        found = sorted((root / "out").rglob("*.pldn"))
        print(name, [str(p.relative_to(root / "out")) for p in found], flush=True)
        for i, p in enumerate(found):
            shutil.copyfile(p, out / (f"{name}.pldn" if len(found) == 1 else f"{name}-{i + 1}.pldn"))


out = Path(sys.argv[1]).resolve()
out.mkdir(parents=True, exist_ok=True)
failed = []
for name in sys.argv[2:] or (*LIBRARY, *SCRIPTS):
    try:
        script(name, out) if name in SCRIPTS else video.build_packages([name], out)
    except Exception as e:
        failed.append(name)
        print(f"{name}: {e}", file=sys.stderr, flush=True)
print("made:", *sorted(p.name for p in out.glob("*.pldn")), "failed:", *failed)
sys.exit(bool(failed))
