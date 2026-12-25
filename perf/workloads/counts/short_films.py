"""How long a film's first video takes, and the same again, by its length and by what its frames cost to describe.

    tools/env python3 perf/workloads/counts/short_films.py OUT --arms NAME=DIRECTORY ... [--films KIND:COUNT:SECONDS[:STEPS] ...] [--turns 3]

An arm is a directory with `palladion` and `palladiond` of one build. The arms take turns, each with a daemon of its own that has drawn
a video of another package first. A film is one of scenes.py's shots at 60 frames a second, STEPS of blur (1: sharp), 1080p.
The first video plans the film and draws it; the second finds the plan and draws all of it again (no store). One row of JSON
for each, OUT/rows.jsonl, and a table of the medians. Run it on a card that nobody else uses meanwhile.
"""
import argparse
import json
import os
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
FILMS = [f"{kind}:{s}" for kind in ("curves:256", "curves:64", "shapes:1024", "labels:64") for s in (2, 5, 10)]
FILMS += ["curves:256:2:8", "curves:256:10:8", "shapes:64:60", "curves:64:20", "curves:256:20"]
SHOT = """
import sys
sys.path[:0] = [{here!r}, {root!r}, {root!r} + "/python"]
import palladion as P
import scenes
scenes.FPS = 60
P.run(scenes.scene_of({spec!r}, {seconds}))
"""


def package(film: str, out: Path) -> Path:
    kind, count, seconds, *_ = film.split(":")
    made = out / "packages" / f"{kind}-{count}-{seconds}.pldn"
    if made.exists():
        return made
    with tempfile.TemporaryDirectory() as tmp:
        script = Path(tmp) / "shot.py"
        script.write_text(SHOT.format(here=str(HERE), root=str(HERE.parents[2]), spec=f"{kind}:{count}", seconds=float(seconds)))
        subprocess.run([sys.executable, script, "--build", "--out", f"{tmp}/out"], check=True, capture_output=True, text=True)
        made.parent.mkdir(parents=True, exist_ok=True)
        next(Path(tmp, "out").glob("*.pldn")).rename(made)
    return made


def video(arm: Path, pldn: Path, steps: str, env: dict, out: Path) -> dict:
    began = time.perf_counter()
    p = subprocess.run([arm / "palladion", "master", pldn, "--preset", "master-1080p", "--shutter-steps", steps, "--no-cache", "--json", "--out", out / "video.mp4"],
                       env=env, capture_output=True, text=True, timeout=300)
    wall = time.perf_counter() - began
    if p.returncode:
        raise SystemExit(f"{pldn.name}: {p.stderr.strip()[-600:]}")
    e = json.loads(p.stdout)["encode"]
    return {"wall_s": wall, "plan_s": e["plan_seconds"], "job_s": e["job_seconds"], "frames": e["frames"], "drawn": e["rendered"], "renderer": e.get("renderer")}


def main():
    a = argparse.ArgumentParser()
    a.add_argument("out", type=Path)
    a.add_argument("--arms", nargs="+", required=True)
    a.add_argument("--films", nargs="+", default=FILMS)
    a.add_argument("--turns", type=int, default=3)
    a = a.parse_args()
    out = a.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    arms = {n: Path(d).resolve() for n, d in (x.split("=", 1) for x in a.arms)}
    packages = {f: package(f, out) for f in ["shapes:256:4", *a.films]}
    rows = []
    with open(out / "rows.jsonl", "a") as file:
        for turn in range(a.turns):
            for name in list(arms) if turn % 2 == 0 else list(arms)[::-1]:
                with tempfile.TemporaryDirectory(prefix="pld-") as runtime:
                    env = dict(os.environ, PALLADION_RUNTIME_DIR=runtime, PALLADION_DAEMON_IDLE_EXIT="20")
                    for steps in ("1", "8", "1", "8"):
                        video(arms[name], packages["shapes:256:4"], steps, env, out)
                    for film in a.films:
                        steps = (film.split(":") + ["1"])[3]
                        for which in ("first", "again"):
                            row = dict(turn=turn, arm=name, film=film, which=which, **video(arms[name], packages[film], steps, env, out))
                            rows.append(row)
                            print(json.dumps(row), file=file, flush=True)
                    subprocess.run([arms[name] / "palladion", "daemon", "stop"], env=env, capture_output=True)
    print(f"{'film':18}{'frames':>7}" + "".join(f"{n + ' ' + w:>20}" for w in ("first", "again") for n in arms) + "   s, whole command")
    for film in a.films:
        mine = [r for r in rows if r["film"] == film]
        cells = [statistics.median(r["wall_s"] for r in mine if r["arm"] == n and r["which"] == w) for w in ("first", "again") for n in arms]
        print(f"{film:18}{mine[0]['frames']:7}" + "".join(f"{c:20.3f}" for c in cells))


if __name__ == "__main__":
    main()
