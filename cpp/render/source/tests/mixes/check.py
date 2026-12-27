#!/usr/bin/env python3
"""The engine's things (things.py) in all mixes of one, two and three, recorded by the frame loop as for a video, on no GPU.

  python3 cpp/render/source/tests/mixes/check.py [--out DIR] [--only THING]... [--jobs N]

A line for each fault, the smallest mix first, and for those that have a faulty one within them a count: a frame that the
engine refuses otherwise than things.py says (a null pointer pushed, a pass that names no slot, a kind without an
implementation), and a frame in which nothing draws a thing it shows.
Every mix stands under the light a scene has of itself, and once more under none, where lamp and sky are things too; drawings
and layers in the world also in a flat scene whose camera moves (without the still drawings on Metal, which keeps no pictures). The
frames are 320x180, on Vulkan's trace device sharp, sharp with edges by areas, by the shutter's 8 steps, by 8 with two views,
and as a film's are; on Metal's sharp and as a film's. What is computed is not looked at: no kernel runs. Needs palladion,
palladiond, pld-shaderc, pld-ir and pld-mixes built in build/release.
"""

import argparse
import json
import os
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from itertools import combinations
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[4]
sys.path[:0] = [str(ROOT / "python"), str(HERE)]

from scene import HOLD  # noqa: E402
from things import FLAT, LIGHTS, OF_FLAT, THINGS  # noqa: E402

SHUTTERS = {"vulkan": ("1", "areas", "8", "8v", "film"), "metal": ("1", "film")}
SHARE = 40  # mixes that one recorder is asked at a time


def packages(names):
    """The mixes, a package for those with the same first thing: one that has them all would bring every thing's kernels to each."""
    return [[mix for n in range(3) for mix in ((a, *rest) for rest in combinations(names[i + 1:], n))] for i, a in enumerate(names)]


def build(work: Path, name: str, mixes) -> Path:
    panned = "1" if name.startswith("flat") else ""
    out = work / name
    r = subprocess.run([sys.executable, "-B", str(HERE / "scene.py"), "--build", "--out", str(out)], capture_output=True, text=True,
                       env={**os.environ, "MIXES": json.dumps(mixes), "PANNED": panned})
    package = out / "scene.pldn"
    if r.returncode or not package.is_file():
        raise SystemExit(f"mixes: {name} was not built:\n{r.stderr[-3000:]}")
    return package


def record(task):
    package, on, steps, first, mixes = task
    frames = " ".join(str(HOLD*(first + i) + HOLD//2) for i in range(len(mixes)))
    r = subprocess.run([str(ROOT / "build/release/bin/pld-mixes")], input=f"{package} {on} {steps} {frames}\n", capture_output=True, text=True)
    rows = [json.loads(line) for line in r.stdout.splitlines()]
    ended = f"pld-mixes ended with {r.returncode}: {r.stderr.strip()[-300:]}"
    if len(rows) != len(mixes):  # it ended in the middle, by the mix after the last that answered
        rows.append({"refused": ended})
    elif r.returncode:
        raise SystemExit(f"mixes: {package.parent.name}, {on} {steps}, after its last frame: {ended}")
    return [(mix, on, steps, row) for mix, row in zip(mixes, rows)]


def faults(mix, on, row):
    named = [words for n in mix for d, words in THINGS[n].refused.items() if d == on]
    if "refused" in row:
        return [] if any(words in row["refused"] for words in named) else [row["refused"]]
    shown = [n for n in mix if not THINGS[n].beside or set(THINGS[n].beside.split("|")) & set(mix)]
    words = {n: on == "metal" and THINGS[n].plain or THINGS[n].drawn for n in shown}
    return [f"nothing draws the {n}" for n in shown if not any(w in label for label in row["runs"] for w in words[n].split("|"))]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", type=Path)
    ap.add_argument("--only", action="append", default=[], choices=list(THINGS), help="the mixes that have it")
    ap.add_argument("--jobs", type=int, default=max(2, len(os.sched_getaffinity(0)) if hasattr(os, "sched_getaffinity") else os.cpu_count() or 2))
    a = ap.parse_args()
    began = time.monotonic()
    with tempfile.TemporaryDirectory(prefix="pld-mixes-", dir="/tmp") as folder, ThreadPoolExecutor(a.jobs) as pool:
        os.environ.setdefault("PALLADION_RUNTIME_DIR", folder)  # a daemon of its own, whose socket's path has to be short
        os.environ.setdefault("PALLADION_DAEMON_IDLE_EXIT", "60")
        os.environ["PALLADION_BLOB_ROOT"] = str(Path(folder) / "blobs")
        plans = {}
        solid = [n for n in THINGS if n not in OF_FLAT]
        for scene, names in (("own", [n for n in solid if n not in LIGHTS]), ("none", solid), ("flat", FLAT)):
            for i, mixes in enumerate(packages(names)):
                if mixes := [m for m in mixes if not a.only or set(a.only) & set(m)]:
                    # A scene that has a light anywhere has none of itself: of these the first, for a moment.
                    plans[f"{scene}-{i}"] = [LIGHTS[:1], *mixes] if scene == "none" else mixes
        built = dict(zip(plans, pool.map(lambda p: build(Path(folder), *p), plans.items())))
        tasks = [(built[name], on, steps, first, mixes[first:first + SHARE]) for name, mixes in plans.items() for on, all_ in SHUTTERS.items() for steps in all_
                 for first in range(0, len(mixes), SHARE) if on == "vulkan" or name != "flat-0"]  # the still drawings, which Vulkan alone keeps as a picture
        made = time.monotonic() - began
        rows = [row for part in pool.map(record, tasks) for row in part]
    bad: dict = {}
    for mix, on, steps, row in rows:
        for why in faults(mix, on, row):
            bad.setdefault((len(mix), mix, why), []).append(f"{on} {steps}")
    for name, thing in THINGS.items():
        for on in thing.refused:
            alone = [row for mix, at, _, row in rows if mix == (name,) and at == on]
            if alone and not any("refused" in row for row in alone):
                bad[1, (name,), "things.py says that it is refused here, and it is drawn: its words can go"] = [on]
    told: list = []
    for (_, mix, why), where in sorted(bad.items(), key=lambda x: x[0][:2]):
        if not any(set(less) < set(mix) for less in told):
            told.append(mix)
            print(f"{' + '.join(mix)} ({', '.join(dict.fromkeys(where))}): {why}")
    if more := len({mix for _, mix, _ in bad} - set(told)):
        print(f"and {more} mixes that have one of these within them")
    text = f"mixes: {len({r[0] for r in rows})} mixes of {len(THINGS)} things, {len(rows)} frames, {len(bad)} faults, {made:.0f} s to build and {time.monotonic() - began:.0f} s in all"
    print(text)
    if a.out:
        a.out.mkdir(parents=True, exist_ok=True)
        (a.out / "mixes.json").write_text(json.dumps([{"mix": m, "on": on, "steps": s, **{k: v for k, v in r.items() if k != "package"}} for m, on, s, r in rows]))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
