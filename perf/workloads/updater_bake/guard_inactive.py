"""The node guard's inactive cost: two trees timed against each other with no stepped call active,
in fresh processes, A then B, round after round, so load drifts alike on both.

- **micro:** per-call ns of the hot node reads and writes (`Prop.__get__`, `Prop.__set__`,
  `Node.base`) and two method-level reads (`get_fill_opacity`, `get_x`); each figure the median of
  7 runs, each run the best of 5 repeats of timeit.
- **macro:** process CPU seconds of the plain compile (`to_wire`, nothing rendered, no bake) of
  every scene of `scenes/` that compiles on both trees (found once, untimed, before the wait), summed per tree per round.

Each tree is a checkout root; a child process puts that root's `python/` first on `sys.path`, so
nothing of the other tree or of this checkout's package is imported. The scenes are data from this
checkout. The report gives, per case, each tree's median over rounds, the same-tree spread (min to
max over rounds) and the B minus A difference beside it.

The timed part re-runs itself under the machine's measurement lock (tools/measure), then waits for
the one-minute load to fall below `--quiet-load` (default 4) and records it, start and end.
`--check` runs every case once per tree, untimed and without the lock. From a checkout root:

    python3 perf/workloads/updater_bake/guard_inactive.py --a <tree A root> --b <tree B root> [--rounds 10] [--check]
"""

from __future__ import annotations

import argparse
import json
import os
import statistics
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
SCENES = Path(__file__).with_name("scenes")

MICRO = '''
import json, statistics, sys, timeit
sys.path.insert(0, sys.argv[1])
from palladion import Dot
d = Dot(key="d")
n = d.node
cases = {"Prop.__get__": lambda: n.translation,
         "Prop.__set__": lambda: setattr(n, "angle", 0.0),
         "Node.base": lambda: n.base("translation"),
         "Dot.get_fill_opacity": d.get_fill_opacity,
         "Dot.get_x": d.get_x}
quick = sys.argv[2] == "check"
out = {}
for name, f in cases.items():
    num = (20000 if name != "Dot.get_x" else 2000) // (100 if quick else 1)
    meds = [min(timeit.repeat(f, number=num, repeat=1 if quick else 5)) / num * 1e9
            for _ in range(1 if quick else 7)]
    out[name] = statistics.median(meds)
print(json.dumps(out))
'''

MACRO = '''
import importlib.util, json, sys, time
from pathlib import Path
sys.path.insert(0, sys.argv[1])
import palladion  # noqa: F401  (the tree's own package, first on the path)
total, built, refused = 0.0, [], {}
only = set(filter(None, sys.argv[3].split(","))) if len(sys.argv) > 3 else None  # given, even empty, it filters
for p in sorted(Path(sys.argv[2]).glob("*.py")):
    if only is not None and p.stem not in only:
        continue
    spec = importlib.util.spec_from_file_location(f"guard_scene_{p.stem}", p)
    m = importlib.util.module_from_spec(spec)
    try:
        spec.loader.exec_module(m)
        s = m.make()
        t = time.process_time()
        s.to_wire()
        total += time.process_time() - t
        built.append(p.stem)
    except Exception as e:  # noqa: BLE001: a scene that does not compile on this tree is listed
        refused[p.stem] = f"{type(e).__name__}: {str(e)[:160]}"
print(json.dumps({"cpu_s": total, "built": built, "refused": refused}))
'''


def child(code: str, tree: Path, *args: str) -> dict:
    r = subprocess.run([sys.executable, "-I", "-c", code, str(tree / "python"), *args],
                       capture_output=True, text=True, cwd=str(tree))
    if r.returncode != 0:
        raise SystemExit(f"guard_inactive: a child on {tree} failed:\n{r.stderr[-2000:]}")
    return json.loads(r.stdout.strip().splitlines()[-1])


def quiet(below: float, wait_s: int) -> float:
    t = time.monotonic()
    while os.getloadavg()[0] >= below:
        if time.monotonic() - t > wait_s:
            print(f"guard_inactive: one-minute load {os.getloadavg()[0]:.2f} stayed at or above {below} "
                  f"for {wait_s} s; nothing timed", file=sys.stderr)
            sys.exit(3)
        time.sleep(5)
    return time.monotonic() - t


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--a", required=True, type=Path, help="tree A's checkout root (the base)")
    ap.add_argument("--b", required=True, type=Path, help="tree B's checkout root (the change)")
    ap.add_argument("--rounds", type=int, default=10)
    ap.add_argument("--check", action="store_true", help="every case once per tree, untimed")
    ap.add_argument("--quiet-load", type=float, default=4.0)
    ap.add_argument("--quiet-wait", type=int, default=900)
    ap.add_argument("--timed", action="store_true", help="the inner entry, which tools/measure runs")
    a = ap.parse_args()
    trees = {"A": a.a.resolve(), "B": a.b.resolve()}
    if not a.check and not a.timed:
        measure = str(ROOT / "tools" / "measure")
        os.execv(measure, [measure, sys.executable, *sys.argv, "--timed"])
    if a.check:
        out = {k: {"micro": child(MICRO, t, "check"), "macro": child(MACRO, t, str(SCENES))} for k, t in trees.items()}
        both = sorted(set(out["A"]["macro"]["built"]) & set(out["B"]["macro"]["built"]))
        print(json.dumps({"check": out, "macro_scenes_on_both": both}, indent=1))
        if not both:
            print("guard_inactive: no scene of scenes/ compiles on both trees: the timed run has no macro "
                  "comparison and would refuse to start", file=sys.stderr)
            return 4
        return 0
    # the macro set: the scenes that compile on both trees, found once, untimed
    both = sorted(set(child(MACRO, trees["A"], str(SCENES))["built"])
                  & set(child(MACRO, trees["B"], str(SCENES))["built"]))
    if not both:
        raise SystemExit("guard_inactive: no scene of scenes/ compiles on both trees, so there is no macro "
                         "comparison to time; nothing timed (run with --check to see each tree's refusals)")
    waited = quiet(a.quiet_load, a.quiet_wait)
    load_before = os.getloadavg()
    runs = {k: {"micro": [], "macro": []} for k in trees}
    for _ in range(a.rounds):
        for k, t in trees.items():
            runs[k]["micro"].append(child(MICRO, t, "timed"))
            r = child(MACRO, t, str(SCENES), ",".join(both))
            if r["refused"] or sorted(r["built"]) != both:  # a scene left out would shrink one tree's cost
                raise SystemExit(f"guard_inactive: tree {k}'s timed macro built {sorted(r['built'])} with "
                                 f"refusals {r['refused']}, not the selected {both}; the sample is not taken")
            runs[k]["macro"].append(r)
    load_after = os.getloadavg()
    med = statistics.median
    rows = []
    for case in runs["A"]["micro"][0]:
        xa = [r[case] for r in runs["A"]["micro"]]
        xb = [r[case] for r in runs["B"]["micro"]]
        rows.append({"case": case, "unit": "ns", "A_median": med(xa), "B_median": med(xb),
                     "A_spread": [min(xa), max(xa)], "B_spread": [min(xb), max(xb)],
                     "B_minus_A": med(xb) - med(xa)})
    xa = [r["cpu_s"] for r in runs["A"]["macro"]]
    xb = [r["cpu_s"] for r in runs["B"]["macro"]]
    rows.append({"case": "compile (to_wire) of scenes/", "unit": "cpu s", "A_median": med(xa), "B_median": med(xb),
                 "A_spread": [min(xa), max(xa)], "B_spread": [min(xb), max(xb)], "B_minus_A": med(xb) - med(xa),
                 "scenes": both})
    print(json.dumps({"trees": {k: str(v) for k, v in trees.items()}, "rounds": a.rounds,
                      "quiet_load": a.quiet_load, "waited_s": waited, "loadavg_before": load_before,
                      "loadavg_after": load_after, "cpus": os.cpu_count(), "rows": rows}, indent=1))
    return 0


if __name__ == "__main__":
    sys.exit(main())
