"""`palladion master` on both frame paths, timed in pairs from one build (C12): the renderer before the forty-sixth landing
(PALLADION_FRAME_PATH=present) and the frame loop, into a finished video through the hardware encoder.

Three packages: a 2D film (perf/c11/library/linearity), a 3D shot (its classroom), and the classroom under a title. For
each, at each size, in blocks that alternate which path goes first: a daemon started for it makes the video (`first`), and
then the same video again (`again`). No frame or chunk is kept between the two (--no-cache), and only one daemon is alive.

    tools/env python3 cpp/media/tests/loop_time.py --out DIR [--blocks 3] [--presets master-1080p,master-4k]
        [--packages film,shot,titled] [--paths today,default,default-8] [--cold-driver] [--kept-pipelines DIR]

A package made beforehand goes in as NAME=FILE.pldn (perf/c11/film.py's eleven minutes: long=film.pldn).
A daemon finds the pipelines that others of this user made. --cold-driver gives each a place of its own with none and
switches NVIDIA's own cache off, so that `first` compiles every pipeline; --kept-pipelines gives all of them one of their own,
where all but the first find them. Under a host hold: it takes none itself. Needs palladion, palladiond and pld-ir built in release. Writes DIR/loop-time.json: for every run the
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
# What a daemon is told: the renderer before, by its name; the loop with that one's 2D pass; the loop with C12's; nothing, as a
# user's is.
PATHS = {"today": {"PALLADION_FRAME_PATH": "present"}, "loop": {"PALLADION_FRAME_PATH": "loop", "PALLADION_2D": "tier0"},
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
    ap.add_argument("--kept-pipelines", type=Path, help="where all daemons keep them (XDG_CACHE_HOME)")
    ap.add_argument("--paths", default="today,default", help=f"of {', '.join(PATHS)}, each with -8 or -10 behind it for --bits")
    a = ap.parse_args()
    paths = a.paths.split(",")
    if not all(re.fullmatch(rf"({'|'.join(PATHS)})(-8|-10)?", p) for p in paths):
        ap.error("--paths: " + a.paths)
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
                               "PALLADION_CACHE_DIR": str(runtime / "cache"),
                               **PATHS[path.split("-")[0]]}
                        if a.cold_driver or a.kept_pipelines:
                            env["XDG_CACHE_HOME"] = str(runtime / "user" if a.cold_driver else a.kept_pipelines.resolve())
                        if a.cold_driver:  # whatever this shell says of the driver's own cache
                            env.pop("__GL_SHADER_DISK_CACHE_PATH", None)
                            env["__GL_SHADER_DISK_CACHE"] = "0"
                        try:
                            for turn in ("first", "again"):
                                t = time.perf_counter()
                                # sharp: only the loop has motion blur by default
                                p = subprocess.run([str(BIN / "palladion"), "master", str(package), "--preset", preset,
                                                    "--shutter-steps", "1", "--no-cache", "--out", str(scratch / "video.mp4"), "--json",
                                                    *(["--bits", path.split("-")[1]] if "-" in path else [])], env=env,
                                                   check=False, capture_output=True, text=True)
                                wall = time.perf_counter() - t
                                if p.returncode:
                                    sys.exit(f"{path} {name} {preset}: {p.stderr[-3000:]}")
                                e = json.loads(p.stdout)["encode"]
                                log = "".join(f.read_text(errors="replace") for f in runtime.glob("*.log"))
                                # Its own: a new daemon makes a preview's too, beside its first job.
                                ready = re.search(rf"(\d+) pipelines were ready in ([\d.]+) s.*: {env.get('PALLADION_2D') or 'coverage2d'}, "
                                                  f"formulas by {'Kernel' if preset.startswith('master') else 'Tape'}", log)
                                rows.append({"package": name, "preset": preset, "path": path, "block": block, "turn": turn,
                                             "wall": wall, "encode": e["seconds"], "plan": e["plan_seconds"],
                                             "jobs": e["job_seconds"], "frames": e["frames"], "bits": e["bits"], "drawn": e["rendered"],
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
