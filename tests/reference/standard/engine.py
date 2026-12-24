#!/usr/bin/env python3
"""The first set (set.json) as the engine draws it, on processors: packages, the chosen frames, the engine's pictures.

    tools/env python3 tests/reference/standard/engine.py --out DIR [--bin BUILD_BIN] [--jobs N] [NAME ...]

For each scene: its script compiled into DIR/NAME/, three frames by its name (frames.py) and those the set
asks for beside them (`also`), each drawn by the
frame loop on Mesa's CPU driver without a shutter at each of the set's sizes, DIR/NAME/FRAME-WxH.png. DIR/NAME/frames.json
says what was drawn: the package (its hash), the frame in it, the picture's key, or what refused it. A scene that is
already there is left alone but for the pictures it lacks.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(HERE))
from frames import chosen  # noqa: E402


def packages(directory):
    """What a finished build shows, in order: [(package file, first frame, end)]."""
    from palladion.ir import container, schema_fb as fb
    films = list(directory.glob("*.film.json"))
    if films:
        film = json.loads(films[0].read_text())
        return [(directory / s["package"], s["first"], s["end"]) for s in film["shots"]]
    package, = directory.glob("*.pldn")
    pkg = fb.ScenePackage.GetRootAs(container.read(package.read_bytes()).ir, 0)
    return [(package, 0, pkg.Baked().Solved(pkg.Composition().Timing().Root()).End())]


def package_hash(package):
    from palladion.ir import container
    return container.read(package.read_bytes()).package_hash.hex()


def tail(text, lines=6):
    return "\n".join(text.strip().splitlines()[-lines:])


# Runs a script with shadows and the automatic fill on, on a tree where they are a step of their own (3D light, until it lands).
FILLED = ("import runpy, sys; import palladion.core.lighting as light; light.DEFAULT_FILL = light.DEFAULT_SHADOWS = light.DEFAULT_SKY_SHADOWS = True; sys.argv = sys.argv[1:]; "
          "sys.path.insert(0, sys.argv[0].rpartition('/')[0]); runpy.run_path(sys.argv[0], run_name='__main__')")


def scene(name, about, out, sizes, tool, env, fill):
    directory = out / name
    record = directory / "frames.json"
    if record.exists():
        row = json.loads(record.read_text())
    else:
        directory.mkdir(parents=True, exist_ok=True)
        done = subprocess.run([sys.executable, *(("-c", FILLED) if fill else ()), ROOT / about["script"], "--build", "--out", directory / "build"], env=env | about.get("env", {}), cwd=ROOT,
                              capture_output=True, text=True)
        row = {"script": about["script"]}
        if done.returncode:
            row["not_built"] = tail(done.stderr or done.stdout)
        else:
            shown = packages(directory / "build")
            row["length"] = sum(end - first for _, first, end in shown)
            row["frames"] = []
    if "frames" in row:
        have = {f["at"] for f in row["frames"]}
        for at in chosen(name, row["length"]) + about.get("also", []):
            if at in have:
                continue
            within = at
            for package, first, end in packages(directory / "build"):
                if within < end - first:
                    break
                within -= end - first
            row["frames"].append({"at": at, "package": str(package.relative_to(directory)), "hash": package_hash(package),
                                  "frame": first + within, "pictures": {}})
    for f in row.get("frames", ()):
        for size in sizes:
            png = directory / f"{f['at']}-{size}.png"
            if png.exists() and size in f["pictures"]:
                continue
            done = subprocess.run([tool, "frame", directory / f["package"], "--preset", "master-1080p", "--size", size, "--shutter-steps", "1",
                                   "--frame", str(f["frame"]), "--png", png, "--no-cache"], env=env, capture_output=True, text=True)
            if done.returncode:
                f["pictures"][size] = {"refused": tail(done.stderr or done.stdout)}
            else:
                said = json.loads(done.stdout.strip().splitlines()[-1])
                f["pictures"][size] = {k: said.get(k) for k in ("renderer", "render_key", "frame_key")}
        record.write_text(json.dumps(row, indent=1) + "\n")
    record.write_text(json.dumps(row, indent=1) + "\n")
    return row


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("names", nargs="*")
    p.add_argument("--out", type=Path, required=True)
    p.add_argument("--bin", type=Path, default=ROOT / "build/release/bin")
    p.add_argument("--fill", action="store_true", help="scenes that state no fill get the automatic one")
    p.add_argument("--jobs", type=int, default=4)
    a = p.parse_args()
    about = json.loads((HERE / "set.json").read_text())
    names = a.names or list(about["scenes"])
    a.out = a.out.resolve()
    a.out.mkdir(parents=True, exist_ok=True)
    failed = 0
    with tempfile.TemporaryDirectory(prefix="c9-standard-", dir="/tmp") as root:
        env = dict(os.environ, PALLADION_RUNTIME_DIR=root, PALLADION_CACHE_DIR=f"{root}/cache", PALLADION_DAEMON=str(a.bin / "palladiond"),
                   PALLADION_FRAME_PATH="loop", PALLADION_GPU_ADAPTER="llvmpipe", PALLADION_DAEMON_IDLE_EXIT="600")
        env["VK_DRIVER_FILES"] = env["PALLADION_LAVAPIPE_ICD"]
        try:
            with ThreadPoolExecutor(a.jobs) as pool:
                rows = pool.map(lambda n: (n, scene(n, about["scenes"][n], a.out, about["sizes"], a.bin / "palladion", env, a.fill)), names)
                for name, row in rows:
                    said = row.get("not_built") or "; ".join(
                        f"{f['at']} {size}: {'refused, ' + p['refused'].splitlines()[-1] if 'refused' in p else p['renderer']}"
                        for f in row["frames"] for size, p in f["pictures"].items())
                    failed += "not_built" in row or "refused" in said
                    print(f"{name}: {said}", flush=True)
        finally:
            subprocess.run([a.bin / "palladion", "daemon", "stop"], env=env, capture_output=True)
    return bool(failed)


if __name__ == "__main__":
    sys.exit(main())
