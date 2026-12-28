"""Classroom without lamps' shadows or rays (pld-first-3d's arm `plain`, as N2's M7 timed it) by three builds in turns: turns.py OUT ROUNDS. From a checkout's root, in tools/env."""
import json, os, subprocess, sys, time
from pathlib import Path
from statistics import median
sys.path.insert(0, "cpp/render/source/tests")
import rate
out, rounds = Path(sys.argv[1]).resolve(), int(sys.argv[2]); out.mkdir(parents=True)
C, D = Path.home() / "c1", Path.home() / "c1/n2-relaxed.d"
own = D / "packages-new/classroom.pldn"
ARMS = {  # checkout, package, the overlay's renderer
    "25 Dec": ("n2-relaxed-old", C / "n2-m7.d/packages/classroom.pldn", None),
    "c6a7743ce9": ("n2-relaxed", D / "packages54/classroom.pldn", "tier0"),
    "c6a7743ce9, coverage2d": ("n2-relaxed", D / "packages54/classroom.pldn", "coverage2d"),
    "54th's newest": ("n2-relaxed-new", own, "tier0")}
def state(): return " ".join(subprocess.run(["bash", "-c", "pmset -g therm | tr -s ' \\n' ' '; pmset -g | grep -E 'lowpowermode|displaysleep' | tr -s ' \\n' ' '; pmset -g systemstate | tr '\\n' ' '; uptime"], capture_output=True, text=True).stdout.split())
def run(name, h, steps, mode, i):
    where, package, overlay = ARMS[name]
    path = out / f"{name.replace(' ', '_').replace(chr(39), '')}-{h}-{steps}-{mode}{i}.json"
    env = {k: v for k, v in rate.environment(False, out, False).items() if not k.startswith("PLD_")}
    if overlay: env["PLD_OVERLAY"] = overlay
    pool, window, *rest = (3, 3, 4, 1) if mode == "passes" else rate.default_settings(steps, h)[-2]
    count = 12 if mode == "passes" else 96 if steps == 1 else 48
    with path.with_suffix(".log").open("w") as f:
        code = subprocess.run([str(x) for x in (C / where / "build/release/bin/pld-first-3d", package, path, 102, count, {1080: 1920, 2160: 3840}[h], h, steps, mode, "plain", pool, window, *rest)],
                              cwd=C / where, stdout=f, stderr=f, env=env, timeout=300).returncode
    if code: print(path.stem, "FAILED", code, path.with_suffix(".log").read_text()[-400:], flush=True); return None
    return json.loads(path.read_text())
print("state before:", state(), flush=True); bad = 0
for h, steps in ((1080, 1), (1080, 8), (2160, 1)):
    fps, nodes = {a: [] for a in ARMS}, {a: [] for a in ARMS}
    for i in range(rounds):
        for a in (list(ARMS) if i % 2 == 0 else list(ARMS)[::-1]):
            if r := run(a, h, steps, "rate", i): fps[a].append(rate.metrics(r)["steady_fps"])
            else: bad = 1
            if r := run(a, h, steps, "passes", i): nodes[a].append({n: v for n, v in r["node_ns"].items()})
            else: bad = 1
    print(f"\nClassroom without light, {h}p, {steps} step(s), {rounds} rounds in turns")
    print(rate.table([{"build": a, "fps": median(v), "least": min(v), "most": max(v)} for a, v in fps.items() if v]))
    rows = []
    for a, v in nodes.items():
        for n in sorted({n for r in v for n in r}):
            laps = [median(r[n]) / 1e6 for r in v if n in r]; every = [x / 1e6 for r in v for x in r.get(n, [])]
            if median(laps) > .1: rows.append({"build": a, "node": n, "GPU ms, median lap": median(laps), "slowest lap": max(laps), "fastest": min(laps), "slowest frame": max(every)})
    print(rate.table(rows), flush=True)
print("state after:", state()); sys.exit(bad)
