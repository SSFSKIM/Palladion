"""C3 V6 M2: what ten following numbers cost per frame, at one and eight shutter steps,
against the same numbers with a node per candidate glyph and against ten constant numbers
(README). Builds the three forms (following_numbers.py), then
times `pld-ir keys` over every frame (the snapshot producer: evaluation and the frame
key) and `pld-ir evaluate` (the evaluator with its full scene dump: it formats every
node's transform and properties, hidden ones too, so it is no evaluator-alone figure), the arms' order rotating from run to run
so load drifts alike on each; each timed command runs under the machine's measurement lock
(tools/measure), with the load average recorded beside it. Prints one JSON line per
(run, arm, command) and writes them to <out>/following_numbers.jsonl.

`--check` builds each form once and runs each command once, untimed and without the lock:
the workload runs. From a checkout root, inside tools/env, with a release build of palladion,
palladiond, pld-ir and pld-measure:

    python3 perf/workloads/following_numbers/measure.py <out> [--frames 300] [--runs 9] [--check]

`--same` builds the following and candidates forms and compares what they draw at a few
frames through the counting (`pld-ir snapshot`: each overlay draw's outline and transform),
untimed: the two arms are a like-for-like pair only where it passes.
"""

from __future__ import annotations

import argparse
import json
import os
import platform
import struct
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
PLD_IR = ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir"
FORMS = ("following", "candidates", "constant")
SAME_FRAMES = (0, 1, 37, 75, 150, 226, 299)
COMMANDS = {"keys1": ["keys", "--steps", "1"], "keys8": ["keys", "--steps", "8"], "evaluate": ["evaluate"]}


def load() -> str:
    try:
        return " ".join(Path("/proc/loadavg").read_text().split()[:3])
    except OSError:
        return subprocess.run(["sysctl", "-n", "vm.loadavg"], capture_output=True, text=True).stdout.strip("{} \n")


def build(out: Path, form: str, frames: int) -> Path:
    env = dict(os.environ, PYTHONPATH=str(ROOT / "python"))
    subprocess.run([sys.executable, str(Path(__file__).with_name("following_numbers.py")), str(out / form), form,
                    "--frames", str(frames)], check=True, env=env)
    return out / form / f"{form}.pldn"


def timed(cmd: list[str], lock: bool) -> float:
    probe = ["python3", "-c", "import subprocess, sys, time; t = time.perf_counter(); "
             "subprocess.run(sys.argv[1:], check=True, stdout=subprocess.DEVNULL); print(time.perf_counter() - t)"]
    full = ([str(ROOT / "tools" / "measure")] if lock else []) + probe + cmd
    return float(subprocess.run(full, check=True, capture_output=True, text=True).stdout.strip())


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--frames", type=int, default=300)
    ap.add_argument("--runs", type=int, default=9)
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--same", action="store_true")
    a = ap.parse_args()
    out = Path(a.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    if a.same:
        sys.exit(same(out, a.frames))
    packages = {f: build(out, f, a.frames) for f in FORMS}
    runs = 1 if a.check else a.runs
    with open(out / "following_numbers.jsonl", "a") as log:
        for r in range(runs):
            for form in FORMS[r % len(FORMS):] + FORMS[:r % len(FORMS)]:
                for name, args in COMMANDS.items():
                    cmd = [str(PLD_IR), args[0], str(packages[form]), "--frames", f"0:{a.frames}", *args[1:]]
                    if a.check:
                        subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
                        print(json.dumps({"check": True, "form": form, "command": name}))
                        continue
                    s = timed(cmd, lock=True)
                    row = {"host": platform.system(), "run": r, "form": form, "command": name, "frames": a.frames,
                           "ms_per_frame": round(s * 1e3 / a.frames, 4), "load": load(),
                           "when": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())}
                    print(json.dumps(row))
                    log.write(json.dumps(row) + "\n")


def draws(package: Path, frame: int) -> list:
    """The overlay draws of `package` at `frame`: (outline, transform) each, sorted."""
    snap = json.loads(subprocess.run([str(PLD_IR), "snapshot", str(package), "--frame", str(frame)],
                                     capture_output=True, text=True, check=True).stdout)
    steps = (snap.get("overlay") or {}).get("steps") or []
    out = [(json.dumps(d.get("geometry"), sort_keys=True), [_f32(v) for v in d["transform"]["m"]])
           for d in (steps[0]["draws"] if steps else [])]
    return sorted(out, key=lambda d: (d[0], round(d[1][4], 5), round(d[1][5], 5)))  # by outline, then where


def _f32(v) -> float:
    """A float of `pld-ir`'s JSON: `f32:<hex bits>`, or a plain number."""
    if isinstance(v, str) and v.startswith("f32:"):
        return struct.unpack(">f", bytes.fromhex(v.removeprefix("f32:")))[0]
    return float(v)


def same(out: Path, frames: int) -> int:
    """0 where the following and candidates forms draw alike at every frame of SAME_FRAMES."""
    a, b = build(out, "following", frames), build(out, "candidates", frames)
    bad = 0
    for f in (f for f in SAME_FRAMES if f < frames):
        x, y = draws(a, f), draws(b, f)
        ok = len(x) == len(y) and all(g == h and all(abs(p - q) <= 1e-6 for p, q in zip(m, n, strict=True))
                                      for (g, m), (h, n) in zip(x, y))
        print(json.dumps({"same": ok, "frame": f, "draws": [len(x), len(y)]}))
        bad += not ok
    return 1 if bad else 0


if __name__ == "__main__":
    main()
