#!/usr/bin/env python3
"""The list of the cuts (a throwaway branch): every configuration of every package, one process a package and part.
  tools/env python3 cuts_matrix.py PACKAGES OUT [-j N] [--parts main,outputs,others,learned,caps] [--only name,...]
  tools/env python3 cuts_matrix.py PACKAGES OUT --lavapipe -j 5      what each frame needs of its capacities, on the CPU driver
The part `learned` reads the needs that --lavapipe wrote in OUT."""
import argparse, collections, concurrent.futures as cf, gzip, itertools, json, os, pathlib, shutil, subprocess, sys

a = argparse.ArgumentParser()
a.add_argument("packages", type=pathlib.Path), a.add_argument("out", type=pathlib.Path)
a.add_argument("-j", type=int, default=30), a.add_argument("--parts", default="main,outputs,others")
a.add_argument("--only", default=""), a.add_argument("--lavapipe", action="store_true")
a = a.parse_args()
TOOL = "build/release/bin/pld-source-cuts"
SIZES = [("w=1920", "h=1080"), ("w=3840", "h=2160")]
names = sorted(p.name[:-5] for p in a.packages.glob("*.pldn"))
if a.only: names = [n for n in names if n in a.only.split(",")]
a.out.mkdir(parents=True, exist_ok=True)


def main(_):
    for size, overlay in itertools.product(SIZES, ("coverage2d", "tier0")):
        yield [*size, "steps=1", "overlay=" + overlay, "most=200", "refine=1"]
        yield [*size, "steps=8", "overlay=" + overlay, "most=40", "refine=1", "every=3"]


def outputs(_):
    kinds = [("out=nv12", "transform=sRGB"), ("out=nv12", "transform=Rec.709"), ("out=surface", "transform=sRGB"), ("out=surface", "transform=Display P3"),
             ("out=rgba8", "transform=Display P3")] + [("out=surface10", "transform=" + t) for t in ("sRGB", "Rec.709", "Display P3", "PQ")]
    for size, kind, store in itertools.product(SIZES, kinds, ("keep", "publish")):
        yield [*size, *kind, "store=" + store, "most=5"]
    for size, overlay in itertools.product(SIZES, ("coverage2d", "tier0")):
        yield [*size, "out=rgba8", "store=publish", "overlay=" + overlay, "most=8"]
        yield [*size, "out=surface10", "transform=Rec.709", "store=keep", "overlay=" + overlay, "steps=8", "most=4"]


def others(_):
    for size, more in itertools.product(SIZES, (["ids=1"], ["ids=alone"], ["measured=1"], ["measured=1", "out=surface10", "transform=Rec.709"], ["tiles=1"], ["tiles=1", "steps=8"],
                                                ["film=1"], ["film=1", "overlay=tier0"], ["film=1", "store=publish"], ["film=1", "out=surface10", "transform=Rec.709"],
                                                ["unfused=1"], ["unfused=1", "overlay=tier0"], ["unfused=1", "steps=8"])):
        yield [*size, *more, "most=6"]
    yield [*SIZES[0], "preset=master-1080p", "most=20"]
    yield [*SIZES[1], "preset=master-4k", "most=20"]


def runs(_):
    for size, steps in itertools.product(SIZES, (1, 8)):
        yield [*size, f"steps={steps}", "overlay=coverage2d", "most=200" if steps == 1 else "most=40", "refine=1", *(["every=3"] if steps == 8 else [])]
    for size, more in itertools.product(SIZES, (["overlay=tier0"], ["store=publish"], ["out=surface10", "transform=Rec.709"], ["ids=1"], ["film=1"])):
        yield [*size, *more, "most=8"]


def caps(_):
    for size, steps in itertools.product(SIZES, (1, 8)):
        yield [*size, f"steps={steps}", "caps=full", "most=6"]


def learned(name):
    f = a.out / f"{name}.needs.jsonl"
    if not f.exists(): return
    needs = {1080: collections.Counter(), 2160: collections.Counter()}
    for r in map(json.loads, f.open()):
        for role, n in [*r["needs"].items(), *r["over"].items()]:
            needs[r["h"]][role] = max(needs[r["h"]][role], n)
    for size, h in zip(SIZES, (1080, 2160)):
        if needs[h]:
            for steps in (1, 8):
                yield [*size, f"steps={steps}", "caps=" + "/".join(f"{r}:{n}" for r, n in sorted(needs[h].items())), "most=16"]


def run(job):
    name, part = job
    raw, log = a.out / f"{name}.{part}.jsonl", a.out / f"{name}.{part}.log"
    raw.unlink(missing_ok=True)
    env = dict(os.environ)
    if part == "needs":
        configs = [["lavapipe=1", *size, "most=4"] for size in SIZES]
        env |= {"PLD_CAPS_OUT": str(raw), "VK_DRIVER_FILES": env["PALLADION_LAVAPIPE_ICD"], "LP_NUM_THREADS": "8",
                "LD_LIBRARY_PATH": env.get("PALLADION_LAVAPIPE_LIBRARY_PATH", "") + ":" + env.get("LD_LIBRARY_PATH", "")}
    else:
        configs = list(globals()[part](name))
        env["PLD_CUTS_OUT"] = str(raw)
    if not configs: return job, 0
    argv = [TOOL, str(a.packages / f"{name}.pldn"), name, *configs[0]]
    for c in configs[1:]: argv += ["--", *c]
    with log.open("w") as f:
        code = subprocess.run(argv, env=env, stdout=f, stderr=subprocess.STDOUT).returncode
    if part != "needs" and raw.exists():
        with raw.open("rb") as i, gzip.open(f"{raw}.gz", "wb", 5) as o: shutil.copyfileobj(i, o)
        raw.unlink()
    return job, code


jobs = [(n, p) for p in (["needs"] if a.lavapipe else a.parts.split(",")) for n in names]
with cf.ThreadPoolExecutor(a.j) as pool:
    for (name, part), code in pool.map(run, jobs):
        if code not in (0, 1): print(name, part, "exit", code, flush=True)
print("done", len(jobs))
