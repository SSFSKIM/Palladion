"""The `replay` gate job's check (C1 FD15's same-host rows, G4, G6; owner K9).

For each scene: run its script through a daemon the client starts itself, in a private
runtime directory, with the backend's validation on; then render the package again with the
native `palladion` binary in an environment with no Python on its path; and require

- the replay's raw frames bit-identical to the first run's, every frame rendered in the
  replay (no reuse) so the path under test ran;
- the first run's frames, with runs of equal frame keys rendered once, bit-identical to the
  replay's: the reuse changes no pixel;
- no call into the typesetting library while rendering or cutting the sheet (FD3's closure),
  and at least one while building a scene that typesets;
- zero backend errors.

    python3 examples/tools/replay_check.py --out DIR [SCENE_DIR ...]   # default: walking_skeleton

Writes DIR/replay.json; exit 0 when every scene passes.
"""

from __future__ import annotations

import argparse
import json
import os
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


def check(scene: str, out: Path, runtime: Path) -> dict:
    result: dict = {"scene": scene, "failures": []}
    fail = result["failures"].append
    first, replay = out / scene / "run", out / scene / "replay"
    shutil.rmtree(out / scene, ignore_errors=True)
    env = validation_env()
    env["PALLADION_RUNTIME_DIR"] = str(runtime)
    p = subprocess.run([sys.executable, str(ROOT / "examples" / scene / "scene.py"), "--sheet", "--render", "--out",
                        str(first)], cwd=ROOT, env=env, capture_output=True, text=True)
    result["run_status"] = p.returncode
    if p.returncode != 0:
        fail(f"the scene script exited {p.returncode}: {p.stderr.strip()[-2000:]}")
        return result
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

    # The replay: the native binary, no Python on PATH, no Python variables.
    bare = {k: v for k, v in env.items() if not k.startswith("PYTHON") and k not in ("VIRTUAL_ENV", "PATH")}
    bare["PATH"] = "/usr/bin:/bin"
    q = subprocess.run([str(BIN / "palladion"), "render", str(first / "scene.pldn"), "--out", str(replay),
                        "--no-reuse"], cwd="/", env=bare, capture_output=True, text=True)
    result["replay_status"] = q.returncode
    result["replay_output"] = q.stdout.strip()
    if q.returncode != 0:
        fail(f"palladion render exited {q.returncode}: {q.stderr.strip()[-2000:]}")
        return result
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
            break
    keys = [f["render_key"] for f in a["frames"]] == [f["render_key"] for f in b["frames"]]
    if not keys:
        fail("the replay's render keys differ from the first run's")
    result.update(frames=len(a["frames"]), rendered_first=sum(f["rendered"] for f in a["frames"]),
                  rendered_replay=sum(f["rendered"] for f in b["frames"]), device=a["device"])
    return result


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("scenes", nargs="*", default=["walking_skeleton"])
    args = ap.parse_args()
    out = Path(args.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    results = []
    with tempfile.TemporaryDirectory(prefix="pldrt-", dir="/tmp") as rt:
        runtime = Path(rt) / "rt"
        runtime.mkdir(mode=0o700)
        try:
            for scene in args.scenes:
                results.append(check(scene, out, runtime))
        finally:
            subprocess.run([str(BIN / "palladion"), "daemon", "stop"], env={**os.environ,
                           "PALLADION_RUNTIME_DIR": str(runtime)}, capture_output=True)
            for log in runtime.glob("*.log"):  # the daemons' logs, kept beside the results
                shutil.copy(log, out / log.name)
    (out / "replay.json").write_text(json.dumps(results, indent=2) + "\n")
    ok = all(not r["failures"] for r in results)
    for r in results:
        print(f"replay: {r['scene']}: {'pass' if not r['failures'] else 'FAIL'} "
              f"({r.get('frames', 0)} frames, {r.get('rendered_first', 0)} rendered then "
              f"{r.get('rendered_replay', 0)} on replay, {r.get('device', '?')})")
        for f in r["failures"]:
            print(f"replay:   {f}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
