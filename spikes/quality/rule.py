"""What the choice between strips and whole pictures costs a shot: `palladion master` with whole pictures alone (0), with the
rule at each limit in tenths, there and back, each arm a daemon's second and later videos.
python3 spikes/quality/rule.py OUT.json LIMIT,... SHOT ... (TURNS=n of each arm each way; times are rough unless the host is held)"""
import json
import os
from pathlib import Path
import re
import shutil
from statistics import median
import subprocess
import sys
import tempfile
import time

from sources import BIN, ROOT, package

arms, turns = sys.argv[2].split(","), int(os.environ.get("TURNS", "3"))
rows = []
for shot in sys.argv[3:]:
    at = Path(tempfile.mkdtemp(prefix=f"rule-{shot}-", dir=ROOT))
    made, seen = None, {a: dict(shot=shot, arm=a, wall=[], job=[], says=[]) for a in arms}
    try:
        for a in arms + arms[::-1]:
            runtime = Path(tempfile.mkdtemp(prefix="pld-q-", dir="/tmp"))
            env = {**os.environ, "PALLADION_RUNTIME_DIR": str(runtime), "PALLADION_CACHE_DIR": f"{runtime}/cache", "PALLADION_FRAME_PATH": "loop",
                   "PALLADION_DAEMON": str(BIN / "palladiond"), "PYTHONPATH": str(ROOT / "python"), "PLD_RULE_LOG": "1",
                   **({"PLD_STRIPS": "0"} if a == "0" else {"PLD_STRIP_BELOW": a})}
            try:
                made = made or package(shot, at, env)
                for turn in range(turns + 1):
                    before = time.monotonic()
                    p = subprocess.run([str(BIN / "palladion"), "master", str(made), "--preset", os.environ.get("PRESET", "master-1080p"), "--no-cache",
                                        "--json", "--out", str(at / "a.mp4")], env=env, capture_output=True, text=True)
                    wall = time.monotonic() - before
                    if p.returncode:
                        raise RuntimeError(p.stderr[-800:])
                    e = json.loads(p.stdout)["encode"]
                    if turn:
                        seen[a]["wall"].append(round(wall, 3)), seen[a]["job"].append(round(e["job_seconds"] - e["plan_seconds"], 3))
                    seen[a].update(bytes=(at / "a.mp4").stat().st_size, frames=e["frames"], rendered=e["renderer"])
                log = "".join(f.read_text(errors="replace") for f in runtime.glob("*.log"))
                seen[a]["says"] = [x for x in re.findall(r"^(?:trial|rule): .*$", log, re.M)]
            finally:
                subprocess.run([BIN / "palladion", "daemon", "stop"], env=env, capture_output=True)
                shutil.rmtree(runtime, ignore_errors=True)
        for r in seen.values():
            rows.append(r)
            n = len(r["says"]) // (turns + 1)
            print(shot, r["arm"], "wall", median(r["wall"]), r["wall"], "jobs", median(r["job"]), f"{r['bytes'] / 1e6:.2f} MB", r["frames"], "frames;", " | ".join(r["says"][-n:]), flush=True)
    except Exception as e:  # noqa: BLE001
        print(shot, "FAILED", str(e)[-600:], flush=True)
    finally:
        shutil.rmtree(at, ignore_errors=True)
    Path(sys.argv[1]).write_text(json.dumps(rows))
