"""Edit-loop time by phase (K9.c; C1 FD16's new row): a scene run again and again against one warm
daemon, the way an agent iterates, with each run's time split by the child that owns it.

    python3 perf/tools/editloop/editloop.py --scene foundation_seams [--runs 7] [--edit 'OLD=NEW{k}']
        [--file look.slang] [--build] [--flags "--size 1920x1080"] [--no-cache] --out DIR

Each run is `scene.py --lint --sheet` (the build, lint and a twelve-cell contact sheet: what an
agent looks at after an edit) on a copy of the scene's directory, so the edit never touches the
checkout. The first run warms the daemon and is not counted. Every run uses this probe's own
runtime directory (so its own palladiond, which it stops at the end) and its own frame-cache
directory, both removed at the end: a timed run shares no daemon or cache with another session.
Phases, from report.json:

    to_wire     `scene.to_wire()` inside `palladion.run`: lowering the constructed scene to the wire
    protocol    what the client measured of each job beyond the daemon's own time (K3's wire)
    stages      each build stage in the daemon (K1's, K3's typeset and layout, C3's glyphs, C6's blobs)
    write       writing the .pldn
    build_other the build job's daemon time outside its stages and the write (request handling,
                reading the written package back)
    lint        the lint job (K9's swept checks)
    sheet       the twelve cells (render, through the frame cache unless --no-cache)
    other_jobs  the daemon time of any other job the flags ask for (--dump, --render, ...)
    script      the rest of the run's wall time: interpreter start, imports, building the scene
                object (C3's SDK; a scene that typesets before `palladion.run`, as vertex_form does,
                measures there through the daemon) and the runner's own work; not split further
    import      for scale, the median wall time of `python3 -c "import palladion"` alone, measured
                after the runs (so the loop runs uninterrupted against its warm daemon)
    total       the run's wall time, start to exit

With `--edit OLD=NEW`, each run first replaces the text OLD in the copy with NEW, where NEW must
hold `{k}`, the run's number, so every run, the warm-up included, sees a scene it has not seen.
`--file` names another file of the scene's directory that the text is in, as a shader's. `--build` ends each run at the package,
with no lint and no sheet, which needs no GPU: what an edit costs before anything is drawn.
Each run records how many sheet cells it rendered (`sheet_rendered`); an edit that reaches the
sheet's frames with new values renders them; a run that renders none says so (its frames' render
keys were all seen before, which an edit can also cause). Writes DIR/editloop.json with every run and the medians.
"""

from __future__ import annotations

import argparse
import json
import os
import shlex
import shutil
import signal
import statistics
import subprocess
import sys
import tempfile
import time
from contextlib import ExitStack
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
PALLADION = ROOT / "build" / "release" / "bin" / "palladion"


def phases(report: dict, wall: float) -> dict:
    jobs = {j["job"]: j for j in report["jobs"]}
    out = {"to_wire": report.get("builder_seconds", 0.0)}
    out["protocol"] = sum(max(0.0, j["seconds"] - j.get("job_seconds", j["seconds"])) for j in report["jobs"])
    for name, seconds in jobs["build"].get("stages", []):
        out[f"stage:{name}"] = seconds
    out["write"] = jobs["build"].get("write_seconds", 0.0)
    out["build_other"] = max(0.0, jobs["build"].get("job_seconds", 0.0) - out["write"]
                             - sum(seconds for _, seconds in jobs["build"].get("stages", [])))
    out["lint"] = jobs.get("lint", {}).get("job_seconds", 0.0)
    out["sheet"] = jobs.get("sheet", {}).get("job_seconds", 0.0)
    out["other_jobs"] = sum(j.get("job_seconds", j["seconds"]) for j in report["jobs"]
                            if j["job"] not in ("build", "lint", "sheet"))
    out["sheet_rendered"] = jobs.get("sheet", {}).get("rendered", 0)
    out["script"] = max(0.0, wall - out["to_wire"] - sum(j["seconds"] for j in report["jobs"]))
    out["total"] = wall
    return out


def scene_dir(name: str) -> Path | None:
    """The scene directory of examples/ that `name` names (a bare name), or None."""
    examples = (ROOT / "examples").resolve()
    d = (examples / name).resolve()
    if Path(name).name != name or d.parent != examples or d.name == "tools" or not (d / "scene.py").is_file():
        return None
    return d


def import_seconds(env: dict[str, str]) -> float:
    t0 = time.perf_counter()
    subprocess.run([sys.executable, "-c", "import palladion"], cwd=ROOT, env=env, check=True, capture_output=True)
    return time.perf_counter() - t0


def main() -> int:
    """The probe, with the process's SIGTERM disposition as it found it on every way out (it is
    called in process by tests, and its handler must not outlive it)."""
    previous = signal.getsignal(signal.SIGTERM)
    try:
        return probe()
    finally:
        if previous is not None:  # None: a handler not installed from Python, which cannot be put back
            signal.signal(signal.SIGTERM, previous)


def probe() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--scene", required=True)
    ap.add_argument("--runs", type=int, default=7)
    ap.add_argument("--edit", default=None)
    ap.add_argument("--file", default="scene.py")
    ap.add_argument("--build", action="store_true")
    ap.add_argument("--flags", default="")
    ap.add_argument("--no-cache", action="store_true")
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    src = scene_dir(a.scene)
    if src is None:
        ap.error(f"--scene {a.scene!r}: not a scene directory of examples/ (a name, holding a scene.py)")
    if a.runs < 1:
        ap.error("--runs must be at least 1")
    old, new = a.edit.split("=", 1) if a.edit and "=" in a.edit else (None, None)
    if a.edit is not None:
        if old is None or not old:
            ap.error("--edit takes OLD=NEW")
        if "{k}" not in new:
            ap.error("--edit: NEW must hold {k}, so each run's scene is one it has not seen")
        if not (src / a.file).is_file() or old not in (src / a.file).read_text():
            ap.error(f"--edit: {old!r} is not in the scene's {a.file}")
    if not PALLADION.exists():
        ap.error(f"{PALLADION}: build palladion first (the probe stops its own daemon with it)")
    out = Path(a.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    flags = shlex.split(a.flags) + (["--no-cache"] if a.no_cache else [])
    # SIGTERM (a cancelled gate node, a timeout) unwinds like an exception, so the cleanup runs;
    # it is held while scratch is being made or cleaned up and acted on once that is done.
    term = {"open": False, "pending": False}

    def on_term(n, _f):
        if term["open"]:
            sys.exit(128 + n)
        term["pending"] = True

    def cancellable(open_: bool) -> None:
        term["open"] = open_
        if open_ and term["pending"]:
            sys.exit(128 + signal.SIGTERM)

    signal.signal(signal.SIGTERM, on_term)
    runs = []
    with ExitStack() as stack:
        # Each directory is removed by the stack from the moment it exists. The scene copy sits
        # beside the original, so the scene's project (examples/palladion.json), its lock directory
        # and its import of the SDK resolve as they do for the original.
        work = Path(stack.enter_context(tempfile.TemporaryDirectory(prefix=f".editloop-{a.scene}-", dir=src.parent)))
        private = Path(stack.enter_context(tempfile.TemporaryDirectory(prefix="pldedit-", dir="/tmp")))  # short: socket
        runtime = private / "rt"
        runtime.mkdir(mode=0o700)
        # The daemon lives until the probe stops it (0: no idle exit), whatever the machine sets:
        # one that idled out between runs would make the next run a cold start.
        env = {**os.environ, "PALLADION_RUNTIME_DIR": str(runtime), "PALLADION_CACHE_DIR": str(private / "cache"),
               "PALLADION_DAEMON_IDLE_EXIT": "0"}
        def stop() -> None:
            """Stops this probe's daemon only: the runtime directory is its own. A stop that fails
            is raised; the daemon then also exits on its own when its socket's directory goes."""
            try:
                q = subprocess.run([str(PALLADION), "daemon", "stop", "--wait", "30"], cwd=ROOT, env=env,
                                   capture_output=True, text=True, timeout=60)
            except (OSError, subprocess.TimeoutExpired) as e:
                raise RuntimeError(f"palladion daemon stop: {e}") from e
            if q.returncode != 0:
                raise RuntimeError(f"palladion daemon stop exited {q.returncode}: {q.stderr.strip()[-500:]}")
        stack.callback(stop)  # runs before the directories go, so a failed stop is reported first
        stack.callback(cancellable, False)  # runs first on the way out: teardown is not interrupted
        cancellable(True)
        shutil.copytree(src, work, dirs_exist_ok=True, symlinks=True)
        script = work / "scene.py"
        edited = work / a.file
        text = edited.read_text()
        for k in range(a.runs + 1):
            if old is not None:
                edited.write_text(text.replace(old, new.replace("{k}", str(k + 1))))
            run_out = work / "out"
            t0 = time.perf_counter()
            p = subprocess.run([sys.executable, str(script), *(["--build"] if a.build else ["--lint", "--sheet"]), *flags, "--out", str(run_out)],
                               cwd=ROOT, env=env, capture_output=True, text=True)
            wall = time.perf_counter() - t0
            if p.returncode != 0:
                print(p.stderr[-3000:], file=sys.stderr)
                return 1
            report = json.loads((run_out / "report.json").read_text())
            if k > 0:  # the first run warms the daemon
                runs.append(phases(report, wall))
        imports = [import_seconds(env) for _ in range(a.runs)]
    if term["pending"]:  # a SIGTERM held through teardown ends the probe now, with nothing left behind
        sys.exit(128 + signal.SIGTERM)
    keys = list(runs[0])
    median = {key: statistics.median(r[key] for r in runs) for key in keys}
    median["import"] = statistics.median(imports)
    rendered = [r["sheet_rendered"] for r in runs]
    result = {"format": "palladion.editloop/1", "scene": a.scene, "edit": a.edit, "flags": a.flags,
              "no_cache": a.no_cache, "load": os.getloadavg(), "runs": runs, "import_seconds": imports,
              "sheet_rendered_per_run": rendered, "median": median}
    (out / "editloop.json").write_text(json.dumps(result, indent=2) + "\n")
    for key in median:
        print(f"{key:16s} {median[key] * (1 if key == 'sheet_rendered' else 1000):10.2f}"
              f"{'' if key == 'sheet_rendered' else ' ms'}")
    if a.edit is not None and not a.build:
        print(f"sheet cells rendered per run: {rendered}"
              + ("" if all(rendered) else " (a run rendered no cell: every one of its frames' render keys was seen before)"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
