"""`palladion master` on both frame paths, timed in pairs from one build (C12): the present renderer's and the frame
loop's (PALLADION_FRAME_PATH=loop), into a finished video through the hardware encoder.

Three packages: a 2D film (perf/c11/library/linearity), a 3D shot (its classroom), and the classroom under a title. For
each, at each size, in blocks that alternate which path goes first: a daemon started for it makes the video (`first`), and
then the same video again (`again`). No frame or chunk is kept between the two (--no-cache), and only one daemon is alive.

    tools/env python3 cpp/media/tests/loop_time.py --out DIR [--blocks 3] [--presets master-1080p,master-4k]
        [--packages film,shot,titled] [--cold-driver] [--kept-pipelines]

A package made beforehand goes in as NAME=FILE.pldn (perf/c11/film.py's eleven minutes: long=film.pldn).
--cold-driver gives each daemon an empty NVIDIA shader cache, so that `first` compiles every pipeline. --kept-pipelines
gives all daemons one cache directory, as a user's have, so that the loop's but the first find their pipelines there. Under
a host hold: it takes none itself. Needs palladion, palladiond and pld-ir built in release. Writes DIR/loop-time.json: for every run the
command's wall time, the plan's and the jobs' own seconds, and the frames drawn beside the frames of the video.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from master_check import BIN, ROOT, out_of

PRESETS = ("master-1080p", "master-4k")
# what a daemon is told: nothing, which is today's renderer before the default changes; today's renderer by its name, once it
# has one; the loop with today's 2D pass; the loop with C12's; nothing (what a user gets, once the default has changed)
PATHS = {"present": {}, "today": {"PALLADION_FRAME_PATH": "present"}, "loop": {"PALLADION_FRAME_PATH": "loop", "PALLADION_2D": "tier0"},
         "n5": {"PALLADION_FRAME_PATH": "loop", "PALLADION_2D": "coverage2d"}, "default": {}}


SHOT = '''
import sys
sys.path.insert(0, "{classroom}")
import palladion as P
from scene import classroom
s = classroom(revised=False)
if {titled}:
    title = P.Text("The classroom", font_size=48, key="title")
    title.node.translation = (0.0, 3.0, 0.0)
    s.add(title.node)
P.run(s)
'''


def packages(names: list[str], at: Path, base: dict[str, str]) -> dict[str, Path]:
    found = {n.split("=")[0]: Path(n.split("=")[1]).resolve(strict=True) for n in names if "=" in n}
    if "film" in names:
        sys.path[:0] = [str(ROOT / "python"), str(ROOT / "cpp/render/source/tests")]
        from video import build_packages
        found["film"] = build_packages(["linearity"], at)["linearity"]["path"]
    runtime = Path(tempfile.mkdtemp(prefix="pld-run-", dir="/tmp"))
    env = {**base, "PALLADION_RUNTIME_DIR": str(runtime), "PALLADION_DAEMON": str(BIN / "palladiond")}
    try:
        for name in ("shot", "titled"):
            if name in names:
                script = at / f"{name}.py"
                script.write_text(SHOT.format(classroom=ROOT / "perf/c11/library/classroom", titled=name == "titled"))
                out_of([sys.executable, script, "--build", "--out", at / name], env=env)
                found[name] = at / name / f"{name}.pldn"
    finally:
        subprocess.run([str(BIN / "palladion"), "daemon", "stop"], env=env, check=False, capture_output=True)
        shutil.rmtree(runtime, ignore_errors=True)
    return found


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--blocks", type=int, default=3)
    ap.add_argument("--presets", default=",".join(PRESETS))
    ap.add_argument("--packages", default="film,shot,titled")
    ap.add_argument("--cold-driver", action="store_true")
    ap.add_argument("--kept-pipelines", type=Path, help="one cache directory for all daemons")
    ap.add_argument("--paths", default="present,loop")
    a = ap.parse_args()
    paths = a.paths.split(",")
    a.out.mkdir(parents=True, exist_ok=True)
    scratch = Path(tempfile.mkdtemp(prefix="pld-loop-time-"))
    base = {k: v for k, v in os.environ.items() if k not in ("PALLADION_FRAME_PATH", "PALLADION_2D")}
    rows: list[dict] = []
    try:
        made = packages(a.packages.split(","), scratch, base)
        for preset in a.presets.split(","):
            for name, package in made.items():
                for block in range(a.blocks):
                    for path in paths[block % len(paths):] + paths[:block % len(paths)]:
                        runtime = Path(tempfile.mkdtemp(prefix="pld-run-", dir="/tmp"))
                        env = {**base, "PALLADION_RUNTIME_DIR": str(runtime), "PALLADION_DAEMON": str(BIN / "palladiond"),
                               "PALLADION_CACHE_DIR": str(a.kept_pipelines.resolve() if a.kept_pipelines else runtime / "cache"), **PATHS[path]}
                        if a.cold_driver:
                            (runtime / "driver").mkdir()
                            env["__GL_SHADER_DISK_CACHE_PATH"] = str(runtime / "driver")
                        try:
                            for turn in ("first", "again"):
                                t = time.perf_counter()
                                p = subprocess.run([str(BIN / "palladion"), "master", str(package), "--preset", preset,
                                                    "--no-cache", "--out", str(scratch / "video.mp4"), "--json"], env=env,
                                                   check=False, capture_output=True, text=True)
                                wall = time.perf_counter() - t
                                if p.returncode:
                                    sys.exit(f"{path} {name} {preset}: {p.stderr[-3000:]}")
                                e = json.loads(p.stdout)["encode"]
                                log = "".join(f.read_text(errors="replace") for f in runtime.glob("*.log"))
                                ready = re.search(r"(\d+) pipelines were ready in ([\d.]+) s", log)
                                rows.append({"package": name, "preset": preset, "path": path, "block": block, "turn": turn,
                                             "wall": wall, "encode": e["seconds"], "plan": e["plan_seconds"],
                                             "jobs": e["job_seconds"], "frames": e["frames"], "drawn": e["rendered"],
                                             "reused": e["reused"], "chunks": e["chunks"], "device": e["device"],
                                             "pipelines": [int(ready[1]), float(ready[2])] if ready else None,
                                             "renderer": e.get("renderer"), "refused": log.count("FRAME_LOOP_REFUSED")})
                                print(" ".join(f"{k}={v:.3f}" if isinstance(v, float) else f"{k}={v}"
                                               for k, v in rows[-1].items() if k != "device"), flush=True)
                        finally:
                            subprocess.run([str(BIN / "palladion"), "daemon", "stop"], env=env, check=False,
                                           capture_output=True)
                            shutil.rmtree(runtime, ignore_errors=True)
    finally:
        shutil.rmtree(scratch, ignore_errors=True)
        told = {"cold_driver": a.cold_driver, "kept_pipelines": bool(a.kept_pipelines), "rows": rows}
        (a.out / "loop-time.json").write_text(json.dumps(told, indent=1) + "\n")
    print("\nmedian wall seconds (jobs' own), frames drawn of the video's")
    for key in dict.fromkeys((r["preset"], r["package"], r["turn"]) for r in rows):
        line = []
        for path in paths:
            of = [r for r in rows if (r["preset"], r["package"], r["turn"]) == key and r["path"] == path]
            line.append(f"{path} {statistics.median(r['wall'] for r in of):.2f} ({statistics.median(r['jobs'] for r in of):.2f}), "
                        f"{of[0]['drawn']} of {of[0]['frames']}")
        print(f"{' '.join(key)}: {'; '.join(line)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
