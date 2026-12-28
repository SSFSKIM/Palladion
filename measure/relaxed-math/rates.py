"""Whole-frame rate and GPU time by node, arms interleaved: rates.py PACKAGES OUT MSL ROUNDS CASES ARMS [NODE_ARMS]   (comma lists; from the checkout's root)
A case: scene@first-height-steps-count-preset (preview or master)[-arm of the tool], drawn with rays, lamps' shadows and light from all round, every step a view, as a Mac draws a
film. count below 60: GPU time by node alone. An arm: base, a directory below MSL, or own (MINE against BASE_BIN's base)."""
import json, os, re, subprocess, sys, time
from pathlib import Path
from statistics import median
sys.path.insert(0, "cpp/render/source/tests")
import rate
packages, out, msl, rounds = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve(), int(sys.argv[4])
cases, arms = sys.argv[5].split(","), sys.argv[6].split(",")
timed_nodes = sys.argv[7].split(",") if len(sys.argv) > 7 and sys.argv[7] else []
out.mkdir(parents=True, exist_ok=True)
until = time.time() + 60 * float(os.getenv("MINUTES", "45"))
MINE = rate.ROOT / "build/release/bin/pld-first-3d"
BASE = Path(os.getenv("BASE_BIN", MINE))
def run(case, arm, i, mode):
    m = re.fullmatch(r"(\w+)@(\d+)-(\d+)-(\d+)-(\d+)-(preview|master)(?:-(\w+))?", case)
    scene, first, height, steps, count, preset, form = m[1], int(m[2]), int(m[3]), int(m[4]), int(m[5]), m[6], m[7] or "lit"
    if mode == "passes": count = min(count, 12)
    path = out / f"{case}-{arm}-{mode}{i}.json"
    if path.exists(): return json.loads(path.read_text())
    env = rate.environment(False, out, False) | {"PLD_OVERLAY": "coverage2d", "PLD_PRESET": {"preview": "preview", "master": "master-1080p"}[preset]}
    if form != "plain": env["PLD_RAYS"] = "1"
    if os.getenv("PALLADION_GPU_ADAPTER"): env["PALLADION_GPU_ADAPTER"] = os.environ["PALLADION_GPU_ADAPTER"]
    if arm not in ("base", "own"): env["PALLADION_GPU_MSL_DIR"] = str(msl / arm)
    pool, window, *rest = (3, 3, 4, 1) if mode == "passes" else rate.default_settings(steps, height)[-2]
    size = {180: 320, 360: 640, 1080: 1920, 2160: 3840}[height]
    log = path.with_suffix(".log")
    with log.open("w") as f:
        try: code = subprocess.run(list(map(str, [BASE if arm == "base" else MINE, packages / f"{scene}.pldn", path, first, count, size, height, steps, mode, form, pool, window, *rest])),
                              stdout=f, stderr=f, env=env, timeout=600).returncode
        except subprocess.TimeoutExpired: code = "600 s"
    if code:
        print(path.stem, "FAILED", code, log.read_text()[-300:].replace("\n", " | "), flush=True); path.unlink(missing_ok=True)
        return None
    if arm not in ("base", "own") and mode == "passes": print(path.stem, "modules of the arm in use:", log.read_text().count("from a file"), flush=True)
    return json.loads(path.read_text())
bad = 0
def show(case):
    by = {a: rate.nodes(r) for a in timed_nodes if (r := run(case, a, 0, "passes"))}
    if "base" not in by: return False
    whole = {a: sum(v.values()) for a, v in by.items()}
    names = sorted({n for v in by.values() for n in v}, key=lambda n: -max(v.get(n, 0) for v in by.values()))
    print(f"\n{case}: GPU ms, the sum of the nodes' medians: " + ", ".join(f"{a} {v:.2f} ({whole['base'] / v:.3f}x)" for a, v in whole.items()))
    print(rate.table([{"node (GPU ms, median frame)": n, **{a: v.get(n) for a, v in by.items()}} for n in names if max(v.get(n, 0) for v in by.values()) > .004 * whole["base"]]), flush=True)
    return True
for case in cases:
    if time.time() > until: print("out of time before the nodes of", case); sys.exit(3)
    if not show(case): bad = 1
for case in cases:
    if int(re.search(r"-(\d+)-(preview|master)", case)[1]) < 60: continue
    if time.time() > until: print("out of time before the rates of", case); sys.exit(3)
    got = {a: [] for a in arms}
    for i in range(rounds):
        for a in arms if i % 2 == 0 else arms[::-1]:
            if r := run(case, a, i, "rate"): got[a].append(rate.metrics(r)["steady_fps"])
            else: bad = 1
    base = median(got["base"] or [0])
    print(f"\n{case}\n" + rate.table([{"arm": a, "fps": median(v), "least": min(v), "most": max(v), "to base": median(v) / base if base else None} for a, v in got.items() if v]), flush=True)
print("rates done"); sys.exit(bad)
