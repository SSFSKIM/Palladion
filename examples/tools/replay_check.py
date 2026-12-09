"""The `replay` gate job's check (C1 FD15's same-host rows, G4, G6; owner K9).

For each scene: run its script through a daemon the client starts itself, in a private
runtime directory, with the backend's validation on; stop that daemon; then render the package
again with the native `palladion` binary, which starts a daemon of its own, both processes in an
environment with no Python on the path and no Python variables; and require

- the replay's raw frames bit-identical to the first run's, every frame rendered in the
  replay (no reuse) so the path under test ran;
- the first run's frames, with runs of equal frame keys rendered once, bit-identical to the
  replay's: the reuse changes no pixel;
- no call into the typesetting library while rendering or cutting the sheet, in the first run
  or the replay (FD3's closure), and at least one while building a scene that typesets;
- zero backend errors;
- where the scene directory has picks.json, the entity-id query (`palladion pick`) naming the
  node key it lists at each pixel, with the scene's file and a line, and nothing drawn where
  it lists null.

    python3 examples/tools/replay_check.py --out DIR [SCENE ...]   # default: walking_skeleton

A SCENE is a directory of `examples/` holding a scene.py, given by its name or by a relative
path; its artifacts go to DIR/<name>. Writes DIR/replay.json; exit 0 when every scene passes.

The raw frames (about 8 MiB each) are written to and compared in a scratch directory, never
DIR: the gate fetches DIR from every host. DIR/<name> keeps each pass's manifest (frames.json,
a hash per frame), report, package and contact sheet; on a failure also the first differing
frame pair, and the scratch directory is kept and its path printed. DIR over ARTIFACT_CAP fails
the check, so the artifacts cannot grow back unnoticed.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BIN = ROOT / "build" / "release" / "bin"


def validation_env() -> dict[str, str]:
    env = dict(os.environ)
    if sys.platform == "darwin":
        env.update(MTL_DEBUG_LAYER="1", MTL_SHADER_VALIDATION="1", MTL_DEBUG_LAYER_ERROR_MODE="assert")
    else:
        env["PALLADION_GPU_VALIDATION"] = "1"
    return env


def daemon(env: dict[str, str], *args: str) -> subprocess.CompletedProcess:
    return subprocess.run([str(BIN / "palladion"), "daemon", *args], cwd="/", env=env, capture_output=True, text=True)


def pid(env: dict[str, str]) -> int | None:
    m = re.search(r"^running: palladiond pid (\d+)", daemon(env, "status").stdout)
    return int(m.group(1)) if m else None


def scene_name(arg: str) -> str:
    """The name of the example SCENE names, or ValueError. Only a directory of `examples/` is
    accepted, given by name or relative path: the artifact directory, which the check empties
    first, is built from this name and never from the argument."""
    p = Path(arg)
    if p.is_absolute():
        raise ValueError(f"{arg}: name a scene of examples/ by its name or a relative path, not an absolute path")
    examples = (ROOT / "examples").resolve()
    d = (examples / p if len(p.parts) == 1 else Path.cwd() / p).resolve()
    if d.parent != examples or d.name == "tools" or not (d / "scene.py").is_file():
        raise ValueError(f"{arg}: not a scene directory of examples/ (one holding a scene.py)")
    return d.name


ARTIFACT_CAP = 64 * 2**20  # bytes DIR may hold when the check ends
MARKER = ".palladion-replay-check"  # written into each artifact directory this script makes


def claim(d: Path) -> None:
    """Makes `d` this script's own: empties it only if this script made it (absent, empty, or
    holding the marker an earlier run wrote), else raises ValueError and deletes nothing."""
    if d.is_symlink() or (d.exists() and not d.is_dir()):
        raise ValueError(f"{d}: not a directory this check made; nothing was deleted")
    if d.is_dir() and any(d.iterdir()):
        if not (d / MARKER).is_file():
            raise ValueError(f"{d}: holds files and no {MARKER} marker, so this check did not make it; "
                             "nothing was deleted (name another --out)")
        shutil.rmtree(d)
    d.mkdir(parents=True, exist_ok=True)
    (d / MARKER).write_text("made by examples/tools/replay_check.py; emptied by its next run\n")


def check(scene: str, scratch: Path, runtime: Path, no_python: Path, result: dict) -> None:
    """Runs and replays `scene` with both passes' outputs in `scratch` (run/, replay/), filling
    `result` as it goes, so what it found survives an exception from a later step."""
    fail = result["failures"].append
    first, replay = scratch / "run", scratch / "replay"
    env = validation_env()
    env["PALLADION_RUNTIME_DIR"] = str(runtime)
    p = subprocess.run([sys.executable, str(ROOT / "examples" / scene / "scene.py"), "--sheet", "--render", "--out",
                        str(first)], cwd=ROOT, env=env, capture_output=True, text=True)
    result["run_status"] = p.returncode
    if p.returncode != 0:
        fail(f"the scene script exited {p.returncode}: {p.stderr.strip()[-2000:]}")
        return
    report = json.loads((first / "report.json").read_text())
    jobs = {j["job"]: j for j in report["jobs"]}
    result["client"] = report["client"]
    for name in ("sheet", "render"):
        if jobs[name].get("typeset_calls") != 0:
            fail(f"{name} called the typesetting library {jobs[name].get('typeset_calls')} times")
        if jobs[name].get("backend_errors") != 0:
            fail(f"{name} reported {jobs[name].get('backend_errors')} backend errors")
    result["build_typeset_calls"] = jobs["build"]["typeset_calls"]
    if jobs["build"]["typeset_calls"] < 1:
        fail("the build made no call into the typesetting library: the counter is not counting")

    # The replay: the native binary and a daemon it starts, with no Python on PATH (an empty
    # directory: python3 lives in /usr/bin on macOS) and no Python variables. The first run's
    # daemon, started from Python's environment, is stopped first.
    bare = {k: v for k, v in env.items() if not k.startswith("PYTHON") and k not in ("VIRTUAL_ENV", "PATH")}
    bare["PATH"] = str(no_python)
    first_pid = pid(bare)
    stop = daemon(bare, "stop")
    if stop.returncode != 0 or pid(bare) is not None:
        fail(f"the first run's daemon did not stop: {stop.stderr.strip()[-2000:]}")
        return
    q = subprocess.run([str(BIN / "palladion"), "render", str(first / "scene.pldn"), "--out", str(replay),
                        "--no-reuse"], cwd="/", env=bare, capture_output=True, text=True)
    result["replay_status"] = q.returncode
    result["replay_output"] = q.stdout.strip()
    if q.returncode != 0:
        fail(f"palladion render exited {q.returncode}: {q.stderr.strip()[-2000:]}")
        return
    replay_pid = pid(bare)
    if replay_pid is None or replay_pid == first_pid:
        fail(f"the replay did not run in a daemon of its own (first run's pid {first_pid}, replay's {replay_pid})")
    m = re.search(r"typeset calls (\d+), backend errors (\d+)", q.stdout)
    if not m:
        fail(f"palladion render did not report its typeset calls: {q.stdout.strip()}")
    else:
        result["replay_typeset_calls"] = int(m.group(1))
        if int(m.group(1)) != 0:
            fail(f"the replay called the typesetting library {m.group(1)} times")
        if int(m.group(2)) != 0:
            fail(f"the replay reported {m.group(2)} backend errors")
    a = json.loads((first / "frames.json").read_text())
    b = json.loads((replay / "frames.json").read_text())
    if [f["frame"] for f in a["frames"]] != [f["frame"] for f in b["frames"]]:
        fail("the replay's frames are not the first run's")
    if not all(f["rendered"] for f in b["frames"]):
        fail("the replay reused a frame: it must render every frame")
    diff = [f["frame"] for f, g in zip(a["frames"], b["frames"]) if f["blake3"] != g["blake3"]]
    if diff:
        fail(f"{len(diff)} frames differ between the run and the replay, first {diff[:5]}")
    for f, g in zip(a["frames"], b["frames"]):
        if (first / f["file"]).read_bytes() != (replay / g["file"]).read_bytes():
            fail(f"frame {f['frame']}'s bytes differ")
            result["first_differing"] = {"frame": f["frame"], "run": f["file"], "replay": g["file"]}
            break
    keys = [f["render_key"] for f in a["frames"]] == [f["render_key"] for f in b["frames"]]
    if not keys:
        fail("the replay's render keys differ from the first run's")
    picks = ROOT / "examples" / scene / "picks.json"
    for want in json.loads(picks.read_text())["picks"] if picks.exists() else []:
        x, y = want["at"]
        p = subprocess.run([str(BIN / "palladion"), "pick", str(first / "scene.pldn"), "--frame", str(want["frame"]),
                            "--at", f"{x},{y}"], cwd="/", env=bare, capture_output=True, text=True)
        if p.returncode != 0:
            fail(f"palladion pick exited {p.returncode}: {p.stderr.strip()[-2000:]}")
            break
        [got] = json.loads(p.stdout)["picked"]
        result.setdefault("picks", []).append(got)
        if want["key"] is None and got["entity"] != 0:
            fail(f"frame {want['frame']} pixel {x},{y}: expected the background, got {got}")
        elif want["key"] is not None and (got["key"] != want["key"] or not got["file"].endswith("scene.py")
                                          or got["line"] <= 0):
            fail(f"frame {want['frame']} pixel {x},{y}: expected {want['key']!r} at a line of scene.py, got {got}")
    result.update(frames=len(a["frames"]), rendered_first=sum(f["rendered"] for f in a["frames"]),
                  rendered_replay=sum(f["rendered"] for f in b["frames"]), device=a["device"])


KEPT = ("frames.json", "report.json", "*.pldn", "*.sheet.png", "*.sheet.png.json")  # of each pass


def keep(scratch: Path, dest: Path, result: dict) -> None:
    """Copies to `dest` what a reader of `result` needs from `scratch`: each pass's KEPT files
    (never a raw frame) and, when a frame differed, that one pair, under differing/."""
    for part in ("run", "replay"):
        for f in sorted({f for pattern in KEPT for f in (scratch / part).glob(pattern) if f.is_file()}):
            (dest / part).mkdir(parents=True, exist_ok=True)
            shutil.copy(f, dest / part / f.name)
    if d := result.get("first_differing"):
        (dest / "differing").mkdir(parents=True, exist_ok=True)
        for part in ("run", "replay"):
            shutil.copy(scratch / part / d[part], dest / "differing" / f"{part}-{Path(d[part]).name}")


def artifact_bytes(out: Path) -> int:
    return sum(f.stat().st_size for f in out.rglob("*") if f.is_file() and not f.is_symlink())


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("scenes", nargs="*", default=["walking_skeleton"])
    args = ap.parse_args()
    try:
        scenes = [scene_name(s) for s in args.scenes]
    except ValueError as e:
        ap.error(str(e))
    out = Path(args.out).resolve()
    examples = (ROOT / "examples").resolve()
    if out == examples or examples in out.parents:
        ap.error(f"--out {args.out}: inside examples/, where the check would empty a scene's own directory")
    out.mkdir(parents=True, exist_ok=True)
    try:
        for scene in scenes:  # every artifact directory, before anything runs
            claim(out / scene)
    except ValueError as e:
        ap.error(str(e))
    results = []
    scratches: list[tuple[dict, Path]] = []
    artifacts = [out] + ([Path(os.environ["PALLADION_ARTIFACTS"]).resolve()]
                         if os.environ.get("PALLADION_ARTIFACTS") else [])
    with tempfile.TemporaryDirectory(prefix="pldrt-", dir="/tmp") as rt:
        runtime = Path(rt) / "rt"
        runtime.mkdir(mode=0o700)
        no_python = Path(rt) / "bin"  # the replay's PATH: nothing on it
        no_python.mkdir()
        try:
            for scene in scenes:
                scratch = Path(tempfile.mkdtemp(prefix=f"pld-replay-{scene}-")).resolve()
                if any(scratch == a or a in scratch.parents for a in artifacts):
                    shutil.rmtree(scratch)
                    ap.error(f"the scratch directory {scratch} is inside the artifacts: set TMPDIR elsewhere")
                # Printed first, so a run killed at its timeout still names where its frames are.
                print(f"replay: {scene}: raw frames in {scratch}, removed if the check passes", flush=True)
                r: dict = {"scene": scene, "failures": [], "scratch": str(scratch)}
                results.append(r)
                scratches.append((r, scratch))
                try:
                    check(scene, scratch, runtime, no_python, r)
                except Exception as e:  # the evidence is kept, as for any failure
                    r["failures"].append(f"the check raised {type(e).__name__}: {e}")
                keep(scratch, out / scene, r)
        finally:
            subprocess.run([str(BIN / "palladion"), "daemon", "stop"], env={**os.environ,
                           "PALLADION_RUNTIME_DIR": str(runtime)}, capture_output=True)
            for log in runtime.glob("*.log"):  # the daemons' logs, kept beside the results
                shutil.copy(log, out / log.name)
    (out / "replay.json").write_text(json.dumps(results, indent=2) + "\n")
    ok = all(not r["failures"] for r in results)
    size = artifact_bytes(out)
    print(f"replay: {size / 2**20:.1f} MiB of artifacts in {out} (cap {ARTIFACT_CAP // 2**20} MiB)")
    if size > ARTIFACT_CAP:
        print("replay: FAIL: the artifacts exceed the cap; raw frames belong in the scratch directory")
        ok = False
    for r, scratch in scratches:  # removed only once the run as a whole, cap included, passed
        if ok:
            shutil.rmtree(scratch)
        else:
            print(f"replay: {r['scene']}: raw frames kept in {scratch}")
    for r in results:
        print(f"replay: {r['scene']}: {'pass' if not r['failures'] else 'FAIL'} "
              f"({r.get('frames', 0)} frames, {r.get('rendered_first', 0)} rendered then "
              f"{r.get('rendered_replay', 0)} on replay, {r.get('device', '?')})")
        for f in r["failures"]:
            print(f"replay:   {f}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
