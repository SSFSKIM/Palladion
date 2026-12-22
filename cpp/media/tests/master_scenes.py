"""Every scene of draws.py's list through `palladion master`, today's path and the frame loop's by turns (loop_time.py): one
file of rows a scene, so that a scene which fails does not end the others.

    python3 cpp/media/tests/master_scenes.py OUT [--presets master-1080p] [--blocks 2] [--scenes NAME...]"""
import argparse, json, statistics, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "cpp/render/source/tests"))
import draws  # noqa: E402

ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument("out", type=Path)
ap.add_argument("--presets", default="master-1080p")
ap.add_argument("--blocks", type=int, default=2)
ap.add_argument("--scenes", nargs="+")
ap.add_argument("--paths", default="present,loop,n5")
a = ap.parse_args()
out = a.out.resolve()
(out / "packages").mkdir(parents=True, exist_ok=True)
rows, failed = [], {}
for name, how in draws.catalog().items():
    if a.scenes and name not in a.scenes:
        continue
    made = out / "packages" / f"{name}.path"
    try:
        if not made.exists():
            made.write_text(str(draws.build(name, how, out / "packages")))
        p = subprocess.run([sys.executable, "-u", "-B", ROOT / "cpp/media/tests/loop_time.py", "--out", out / name, "--packages",
                            f"{name}={made.read_text()}", "--presets", a.presets, "--blocks", str(a.blocks), "--paths", a.paths, "--kept-pipelines", out / "kept"], capture_output=True, text=True, timeout=1200)
        if p.returncode:
            raise ValueError((p.stderr or p.stdout).strip()[-600:])
        got = json.loads((out / name / "loop-time.json").read_text())["rows"]
    except Exception as e:  # noqa: BLE001 (the next scene still counts)
        failed[name] = f"{type(e).__name__}: {e}"
        print("FAILED", name, failed[name][-300:].replace("\n", " | "), flush=True)
        continue
    rows += got
    for preset in a.presets.split(","):
        cell = lambda path, turn, key: statistics.median(r[key] for r in got if (r["preset"], r["path"], r["turn"]) == (preset, path, turn))
        f = got[0]["frames"]
        paths = a.paths.split(",")
        print(f"{name:18} {preset} {f:5} frames  drawn {'/'.join(str(int(cell(p, 'again', 'drawn'))) for p in paths)}  "
              + "  ".join(f"{turn}: " + ", ".join(f"{p} {cell(p, turn, 'jobs'):.2f} s" + (f" x{cell(paths[0], turn, 'jobs') / cell(p, turn, 'jobs'):.2f} (command x{cell(paths[0], turn, 'wall') / cell(p, turn, 'wall'):.2f})" if p != paths[0] else "")
                          for p in paths) for turn in ("first", "again")), flush=True)
(out / f"scenes-{a.presets}.json").write_text(json.dumps(dict(rows=rows, failed=failed), indent=1) + "\n")
print(len({r["package"] for r in rows}), "scenes timed,", len(failed), "failed")
sys.exit(1 if failed else 0)
