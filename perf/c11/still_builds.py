"""Does what authors wrote before still build? Every script of the unseen and the wide sets, with this checkout's SDK; before a landing is read, and before one lands.

    tools/env python3 -B -m perf.c11.still_builds NEW_DIRECTORY [--jobs 6]

Their authors wrote them from the guide of their day and nobody mends them, so a script that stops here stops at a user's too. An author's names (a shader's fields, a script's own arguments) come before ours."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

HERE = Path(__file__).parent
NOT_HERE = {"wide/1/astronomy/scene.py": "art"}  # what a script reads and the repository doesn't have (wide-1.md)


def scripts():
    found = [s for s in sorted([*HERE.glob("unseen/*/*/*.py"), *HERE.glob("wide/*/*/*.py")]) if s.name in ("scene.py", "changed.py")]
    return [s for s in found if (s.parent/NOT_HERE.get(str(s.relative_to(HERE)), ".")).exists()]


def built(script, directory):
    """None, or what the script said when it stopped."""
    at = directory/"-".join((*script.parent.relative_to(HERE).parts, script.stem))
    shutil.copytree(script.parent, at)
    env = dict(os.environ, PALLADION_CACHE_DIR=str(directory/"cache"))
    done = subprocess.run([sys.executable, "-B", script.name, "--build", "--rehearse", "--out", "out"], cwd=at, env=env, stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=1800)
    shutil.rmtree(at)
    return done.returncode and "\n    ".join(done.stderr.strip().splitlines()[-3:] or ["nothing"])


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("directory", type=Path)
    p.add_argument("--jobs", type=int, default=6)
    a = p.parse_args()
    a.directory.mkdir(parents=True)
    names = [str(s.relative_to(HERE)) for s in scripts()]
    with ThreadPoolExecutor(a.jobs) as pool:
        said = dict(zip(names, pool.map(lambda s: built(s, a.directory.resolve()), scripts())))
    broken = {n: s for n, s in said.items() if s}
    (a.directory/"still_builds.json").write_text(json.dumps(dict(scripts=len(said), broken=broken), indent=1)+"\n")
    print(len(said)-len(broken), "of", len(said), "still build", *(f"\n{n}: {s}" for n, s in broken.items()), sep=" ")
    sys.exit(bool(broken))
