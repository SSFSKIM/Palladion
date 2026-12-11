"""The `replay` gate job's check (C1 FD15's same-host rows, G4, G6; owner K9).

For each scene: run its script through a daemon the client starts itself, in a private
runtime directory, with the backend's validation on; stop that daemon; then render the package
again with the native `palladion` binary, which starts a daemon of its own, both processes in an
environment with no Python on the path and no Python variables; and require

- the replay's raw frames bit-identical to the first run's, every frame rendered in the
  replay (no reuse, no frame cache) so the path under test ran;
- the first run's frames are the package's, every one in order (the build job's frame count);
- G6's cache rows: the first run (its sheet and render together) writes the frame cache (a
  private cache root in the scratch directory), and a third pass, the native binary again
  with the cache on, renders nothing,
  serves every frame it does not reuse from the cache, and leaves frames bit-identical to the
  uncached replay's (cached against --no-cache);
- the first run's frames, with runs of equal frame keys rendered once, bit-identical to the
  replay's: the reuse changes no pixel;
- no call into the typesetting library while rendering or cutting the sheet, in the first run
  or the replay (FD3's closure), and at least one while building a scene that typesets;
- zero backend errors;
- `xbackend` frames, made only where the first run rendered on Metal (the mini), the
  reference side: four frames of the scene, chosen to cover each class of frame present
  (2D-only, Tier-1 content) among 32 probes, rendered with no cache by the frame job to PNGs
  under DIR/<name>/xbackend/ with whether each ran the 3D pass; these and the package kept in
  DIR/<name>/run/ are what `examples_xbackend.py` renders again on the other backend and
  compares (FD15). Every other check runs on every host;
- where the scene directory has picks.json, the entity-id query (`palladion pick`) naming the
  node key it lists at each point, with the scene's file and a line, and nothing drawn where
  it lists null (`picks.py`).

    python3 examples/tools/replay_check.py --out DIR [SCENE ...]   # default: examples/SUPPORTED

A SCENE is a directory of `examples/` holding a scene.py, given by its name or by a relative
path; its artifacts go to DIR/<name>. With no SCENE, every scene examples/SUPPORTED lists, each
with the flags its line gives (`--size`, say). Writes DIR/replay.json; exit 0 when every scene
passes.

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
import shlex
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from picks import check as pick_check  # noqa: E402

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


def supported() -> list[tuple[str, list[str]]]:
    """Each scene examples/SUPPORTED lists, with the flags its line gives."""
    out = []
    for line in (ROOT / "examples" / "SUPPORTED").read_text().splitlines():
        words = shlex.split(line.split("#", 1)[0])
        if words:
            out.append((words[0], words[1:]))
    return out


XBACKEND_FRAMES = 4  # the frames compared across backends, per scene
XBACKEND_PROBES = 32  # frames spread evenly and classified (2D-only or Tier-1) to choose them, plus the
# evenly spread XBACKEND_FRAMES where they fall between (so up to 34)


def xbackend_indices(count: int, k: int = XBACKEND_FRAMES) -> list[int]:
    """`k` frames spread evenly over a scene of `count` frames, first and last included."""
    if count <= 0:
        return []
    return sorted({round(i * (count - 1) / (k - 1)) for i in range(k)}) if k > 1 else [0]


def xbackend_probes(count: int) -> list[int]:
    """The frames whose class is looked at: XBACKEND_PROBES spread evenly, and the evenly spread
    XBACKEND_FRAMES among them."""
    return sorted(set(xbackend_indices(count, XBACKEND_PROBES)) | set(xbackend_indices(count)))


def xbackend_choice(count: int, classes: dict[int, bool]) -> list[int]:
    """The XBACKEND_FRAMES frames compared, from the scene's frame count and the class (Tier-1
    content or not) of each probe frame: the middle probe of each class present that the evenly
    spread frames miss, so a scene with both kinds of frame has both compared whatever their
    spacing, then the evenly spread
    frames in order until the budget is spent. A class the evenly spread frames already cover
    adds nothing, so a scene of one class compares exactly the evenly spread frames. A function of
    its arguments, so the comparing host derives the same choice from its own classification."""
    if sorted(classes) != xbackend_probes(count):
        raise ValueError("the classes are not those of the probe frames")
    spread = xbackend_indices(count)
    chosen: list[int] = []
    for cls in (True, False):
        members = [f for f in sorted(classes) if classes[f] is cls]
        if members and not any(classes[f] is cls for f in spread):
            chosen.append(members[len(members) // 2])
    for f in spread:
        if len(chosen) >= XBACKEND_FRAMES:
            break
        if f not in chosen:
            chosen.append(f)
    return sorted(chosen)


def frame_tier1(package: Path, f: int, sized: list[str], env: dict[str, str], png: Path) -> bool:
    """Renders frame `f` with no cache to `png` and says whether the 3D pass ran; raises on failure,
    or on a reply that is not frame `f` rendered (--no-cache: never served) with a boolean class."""
    q = subprocess.run([str(BIN / "palladion"), "frame", str(package), *sized, "--frame", str(f), "--png", str(png),
                        "--no-cache"], cwd="/", env=env, capture_output=True, text=True)
    if q.returncode != 0:
        raise RuntimeError(f"palladion frame {f} exited {q.returncode}: {q.stderr.strip()[-1000:]}")
    reply = json.loads(q.stdout)
    if reply.get("index") != f or reply.get("source") != "rendered" or not isinstance(reply.get("tier1"), bool):
        raise RuntimeError(f"palladion frame {f} replied {reply}: not frame {f} rendered with a boolean tier1")
    return reply["tier1"]


def xbackend_frames(package: Path, count: int, sized: list[str], env: dict[str, str], out: Path,
                    result: dict) -> None:
    """Renders the probe frames of `package` (`count` frames) with no cache, each to
    out/<frame>.png with its class (whether the 3D pass ran), chooses the frames to compare from
    those classes (xbackend_choice) and keeps only their PNGs, so a compared frame is the very
    render its class came from. Each chosen frame is also rendered with entity ids; its entity
    buffer (r32uint, raw, the PNG's size) is kept as <frame>.entity for a frame with Tier-1
    content, which xbackend-3d compares (K4's entity measure), and the render names the device.
    out/frames.json lists the frame count, every probe's class, the device, and the chosen
    frames. examples_xbackend.py calls this too, on the other host, with the package this host's
    replay kept."""
    out.mkdir(parents=True, exist_ok=True)
    try:
        classes = {f: frame_tier1(package, f, sized, env, out / f"{f:06d}.png") for f in xbackend_probes(count)}
        chosen = xbackend_choice(count, classes)
        for f in classes:
            if f not in chosen:
                (out / f"{f:06d}.png").unlink()
        listed, devices = [], set()
        for f in chosen:
            entry = {"frame": f, "file": f"{f:06d}.png", "tier1": classes[f]}
            with tempfile.TemporaryDirectory(dir=out) as tmp:
                e = subprocess.run([str(BIN / "palladion"), "render", str(package), *sized, "--frames", str(f),
                                    "--entity", "--no-cache", "--out", tmp], cwd="/", env=env, capture_output=True,
                                   text=True)
                buf = Path(tmp) / "frames" / f"{f:06d}.entity"
                if e.returncode != 0 or not buf.is_file():
                    raise RuntimeError(f"palladion render --entity {f} exited {e.returncode}: {e.stderr.strip()[-1000:]}")
                devices.add(json.loads((Path(tmp) / "frames.json").read_text())["device"])
                if classes[f]:
                    shutil.move(str(buf), str(out / f"{f:06d}.entity"))
                    entry["entity"] = f"{f:06d}.entity"
            listed.append(entry)
    except (RuntimeError, OSError, KeyError, ValueError) as e:
        result["failures"].append(f"xbackend frames: {e}")
        return
    if len(devices) != 1:
        result["failures"].append(f"xbackend frames: rendered on {sorted(devices)}, not one device")
        return
    (out / "frames.json").write_text(json.dumps({
        "format": "palladion.xbackend-frames/1", "count": count, "device": devices.pop(),
        "probes": [{"frame": f, "tier1": t} for f, t in sorted(classes.items())], "frames": listed}, indent=2) + "\n")


def check(scene: str, flags: list[str], scratch: Path, runtime: Path, no_python: Path, result: dict,
          dest: Path) -> None:
    """Runs and replays `scene` with both passes' outputs in `scratch` (run/, replay/, warm/),
    filling `result` as it goes, so what it found survives an exception from a later step."""
    fail = result["failures"].append
    first, replay, warm = scratch / "run", scratch / "replay", scratch / "warm"
    env = validation_env()
    env["PALLADION_RUNTIME_DIR"] = str(runtime)
    env["PALLADION_CACHE_DIR"] = str(scratch / "cache")  # private, and cold: G6's rows start empty
    p = subprocess.run([sys.executable, str(ROOT / "examples" / scene / "scene.py"), "--sheet", "--render", *flags,
                        "--out", str(first)], cwd=ROOT, env=env, capture_output=True, text=True)
    result["run_status"] = p.returncode
    if p.returncode != 0:
        fail(f"the scene script exited {p.returncode}: {p.stderr.strip()[-2000:]}")
        return
    report = json.loads((first / "report.json").read_text())
    jobs = {j["job"]: j for j in report["jobs"]}
    # The entries the first run as a whole wrote: its sheet and its render share the private
    # cache, and the sheet may store every key before the render runs (and its reply has no
    # stored count), so the entries on disk are counted, not the render's reply.
    first_entries = sum(1 for _ in (scratch / "cache").rglob("*.frame"))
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
    size = report.get("size") or [0, 0]
    sized = ["--preset", report["preset"]] + (["--size", f"{size[0]}x{size[1]}"] if size[0] else [])
    q = subprocess.run([str(BIN / "palladion"), "render", str(first / "scene.pldn"), "--out", str(replay),
                        "--no-reuse", "--no-cache", *sized], cwd="/", env=bare, capture_output=True, text=True)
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
    count = jobs["build"].get("frames")
    if not isinstance(count, int) or isinstance(count, bool) or count < 1:
        fail(f"the build job reported no frame count: {count!r}")
        count = len(a["frames"])
    elif [f["frame"] for f in a["frames"]] != list(range(count)):
        fail(f"the first run's frames are not the package's {count} frames in order "
             f"({len(a['frames'])} listed)")
    if [f["frame"] for f in a["frames"]] != [f["frame"] for f in b["frames"]]:
        fail("the replay's frames are not the first run's")
    replayed = rendered_counts(q.stdout)
    if replayed is None:
        fail(f"palladion render did not report its counts: {q.stdout.strip()}")
    elif replayed["rendered"] != len(b["frames"]) or replayed["frames"] != len(b["frames"]):
        fail(f"the replay rendered {replayed['rendered']} of {len(b['frames'])} frames: it must render every frame")
    if any("same_as" in f for f in b["frames"]):
        fail("the replay's manifest names a reused frame: it must render every frame")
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
    # G6, cached against --no-cache: the first run wrote the cache; a warm pass renders nothing.
    result["first_run_cache_entries"] = first_entries
    if first_entries < 1:
        fail(f"the first run wrote no frame cache entry (the render job stored {jobs['render'].get('cache_stored')})")
    w = subprocess.run([str(BIN / "palladion"), "render", str(first / "scene.pldn"), "--out", str(warm), *sized],
                       cwd="/", env=bare, capture_output=True, text=True)
    result["warm_output"] = w.stdout.strip()
    if w.returncode != 0:
        fail(f"the warm palladion render exited {w.returncode}: {w.stderr.strip()[-2000:]}")
        return
    c = json.loads((warm / "frames.json").read_text())
    counts = rendered_counts(w.stdout)
    if counts is None:
        fail(f"the warm palladion render did not report its counts: {w.stdout.strip()}")
        return
    result["warm_cached"] = counts["cached"]
    if counts["rendered"]:
        fail(f"the warm render rendered {counts['rendered']} frames: a warm cache renders none")
    if counts["cached"] < 1:
        fail("the warm render served no frame from the cache")
    # The whole sequence first: a warm pass that dropped or added a frame is not the replay.
    if [f["frame"] for f in c["frames"]] != [f["frame"] for f in b["frames"]] or counts["frames"] != len(b["frames"]):
        fail(f"the warm render's frames are not the replay's ({len(c['frames'])} listed, {counts['frames']} delivered, "
             f"{len(b['frames'])} replayed)")
        return
    for f, g in zip(b["frames"], c["frames"]):
        if f["render_key"] != g["render_key"] or (replay / f["file"]).read_bytes() != (warm / g["file"]).read_bytes():
            fail(f"frame {f['frame']}: the cached frame differs from the uncached replay's")
            result["first_differing_cached"] = f["frame"]
            break
    # The reference side of examples-xbackend is Metal (the mini's): elsewhere nothing consumes it.
    if str(a.get("device", "")).startswith("metal "):
        xbackend_frames(first / "scene.pldn", count, sized, bare, dest / "xbackend", result)
    picks = ROOT / "examples" / scene / "picks.json"
    if picks.exists():
        preset = json.loads((first / "report.json").read_text())["preset"]
        got, failed = pick_check(first / "scene.pldn", picks, a["width"], a["height"], preset, bare)
        result["picks"] = [g["got"] for g in got]
        for f in failed:
            fail(f)
    result.update(frames=len(a["frames"]), rendered_first=jobs["render"].get("rendered", 0),
                  rendered_replay=replayed["rendered"] if replayed else 0, device=a["device"])


KEPT = ("frames.json", "report.json", "*.pldn", "*.sheet.png", "*.sheet.png.json")  # of each pass


def rendered_counts(stdout: str) -> dict | None:
    """`palladion render`'s counts from its line: frames.json is fixed by the request (the render
    job is replayable), so whether a frame was rendered or served from the cache is the reply's."""
    m = re.search(r"rendered (\d+) of (\d+) frames \((\d+) reused, (\d+) cached\)", stdout)
    return dict(zip(("rendered", "frames", "reused", "cached"), map(int, m.groups()))) if m else None


def keep(scratch: Path, dest: Path, result: dict) -> None:
    """Copies to `dest` what a reader of `result` needs from `scratch`: each pass's KEPT files
    (never a raw frame) and, when a frame differed, that one pair, under differing/."""
    for part in ("run", "replay", "warm"):
        if not (scratch / part).is_dir():
            continue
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
    ap.add_argument("scenes", nargs="*")
    args = ap.parse_args()
    try:
        listed = [(s, []) for s in args.scenes] if args.scenes else supported()
        scenes = [scene_name(s) for s, _ in listed]
        flags = {scene_name(s): f for s, f in listed}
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
                    check(scene, flags[scene], scratch, runtime, no_python, r, out / scene)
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
