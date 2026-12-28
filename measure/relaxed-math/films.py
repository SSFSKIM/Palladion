"""Whole films with relaxed math off and on, in turns: films.py PACKAGES OUT MSL ROUNDS. 1080p by a finished film's preset, 8 steps; the flat one by the 2D program. From a checkout's root, in tools/env."""
import json, os, subprocess, sys
from pathlib import Path
from statistics import median
sys.path.insert(0, "cpp/render/source/tests")
import rate, video
packages, out, msl, rounds = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve(), int(sys.argv[4]); out.mkdir(parents=True, exist_ok=True)
frames = {r["name"]: r["frames"] for r in json.loads((packages / "list.json").read_text())}
FILMS = [("classroom", "lit"), ("church_window", "lit"), ("illustration", "flat")]
def run(name, kind, arm, i):
    path = out / f"{name}-{arm}-{i}.json"
    env = rate.environment(False, out, False) | {"PLD_OVERLAY": "coverage2d"}
    if arm != "base": env["PALLADION_GPU_MSL_DIR"] = str(msl / arm)
    n = frames[name]
    if kind == "lit":
        env |= {"PLD_PRESET": "master-1080p", "PLD_RAYS": "1"}
        pool, window, *rest = rate.default_settings(8, 1080)[-2]
        args = ["pld-first-3d", packages / f"{name}.pldn", path, 0, n, 1920, 1080, 8, "rate", "lit", pool, window, *rest]
    else:
        args = ["pld-source-2d", packages / f"{name}.pldn", path, n, 1920, 1080, "rate", "hardware", os.cpu_count(), video.default_window()[0], 4, 1, "coverage2d", "frames"]
    with path.with_suffix(".log").open("w") as f:
        code = subprocess.run([f"build/release/bin/{args[0]}", *map(str, args[1:])], stdout=f, stderr=f, env=env, timeout=900).returncode
    if code: print(path.stem, "FAILED", code, path.with_suffix(".log").read_text()[-300:], flush=True); return None
    return n / (json.loads(path.read_text())["elapsed_ns"] / 1e9)
bad = 0
for name, kind in FILMS:
    got = {"base": [], "final": []}
    for i in range(rounds):
        for a in (list(got) if i % 2 == 0 else list(got)[::-1]):
            if v := run(name, kind, a, i): got[a].append(v)
            else: bad = 1
    if all(got.values()): print(rate.table([{"whole film": f"{name}, {frames[name]} frames, {kind}", "math": {"base": "safe", "final": "relaxed"}[a], "fps": median(v), "least": min(v), "most": max(v), "to safe": median(v) / median(got["base"])} for a, v in got.items()]), flush=True)
sys.exit(bad)
