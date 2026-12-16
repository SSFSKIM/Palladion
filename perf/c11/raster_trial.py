"""Same-display-list, one-thread CPU speed and error. Never a delivery or GPU rate."""
import argparse
import base64
import gzip
import hashlib
import json
import math
import os
from pathlib import Path
from statistics import median
import subprocess
import sys
import tempfile

if __package__:
    from . import evidence, suite
    from .render_quality import MODES, _sha
else:
    import evidence
    import suite
    from render_quality import MODES, _sha

BIN = suite.BIN
SHOTS = [("physics", 532), ("illustration", 138)]
HEIGHTS = [720, 1080, 2160]
require = evidence.require


def prepare(shots=SHOTS, heights=HEIGHTS):
    """Build once per shot; evaluate the actual overlay independently at each extent."""
    points = []
    for name, frame in shots:
        shot, = suite.catalog([name])["shots"]
        with suite.private_build(shot) as (root, script, env):
            first, _ = suite._build(shot, script, root/"first", env)
            require(not {"Surface", "Light"}.intersection(first["nodes"]), "need a 2D list")
            for h in heights:
                w = h*16//9
                pdl = root/f"{h}.pdl"
                subprocess.run([BIN/"pld-overlay-pdl", root/"first/scene.pldn", "--frame", str(frame),
                                "--size", f"{w}x{h}", "--out", pdl], check=True, stdout=subprocess.DEVNULL)
                points.append(dict(shot=name, frame=frame, size=[w, h], input_sha256=shot["input_sha256"],
                                   package_hash=first["package_hash"], pdl_sha256=_sha(pdl),
                                   data=base64.b64encode(gzip.compress(pdl.read_bytes(), mtime=0)).decode()))
    return dict(points=points, tools={p.name: _sha(p) for p in [*suite.TOOLS, BIN/"pld-overlay-pdl"]})


def rank(costs, quality):
    """Conservative dominance on this point only. No weighted quality scalar."""
    pairs, errors = {}, {}
    for mode in MODES:
        c = costs[mode]
        require(len(c) == 2*len(MODES) and all(math.isfinite(x) and x > 0 for x in c), "incomplete timing")
        pairs[mode] = [(x+y)/2 for x, y in zip(c[::2], c[1::2], strict=True)]
        q = quality[mode]
        errors[mode] = [q["max_abs_code"], q["pixels_over"]["8"], q["delta_e2000"]["mean"],
                        q["delta_e2000"]["max"], -q["psnr_db"] if q["psnr_db"] is not None else -math.inf]
    dominated = {m: [other for other in MODES
                     if all(a < b for a, b in zip(pairs[other], pairs[m], strict=True))
                     and all(a <= b for a, b in zip(errors[other], errors[m], strict=True))]
                 for m in MODES}
    return dict(frontier=[m for m in MODES if not dominated[m]], dominated_by=dominated,
                mirrored_ms=pairs, typical_ms={m: median(v) for m, v in pairs.items()})


def measure(point, work):
    """One strip build and its own resolve per process. No PNGs, decode or I/O in those clocks."""
    raw = gzip.decompress(base64.b64decode(point["data"], validate=True))
    require(hashlib.sha256(raw).hexdigest() == point["pdl_sha256"], "changed display-list digest")
    pdl = work/"input.pdl"
    pdl.write_bytes(raw)
    width, height = point["size"]
    timings = {m: [] for m in MODES}
    images, takes = {}, []
    for turn in range(len(MODES)):
        order = MODES[turn:] + MODES[:turn]
        for mode in (*order, *reversed(order)):
            cmd = [BIN/"pld-tier0", "render", pdl, "--mode", mode, "--out", work/mode,
                   "--frames", "0", "--threads", "1", "--repeat", "1"]
            row = json.loads(subprocess.check_output(cmd))
            del row["file"]
            require(row["mode"] == mode and row["size"] == point["size"] and row["frame"] == 0
                    and row["scale"] == 1 and row["wide_w"] == 64 and row["threads"] == row["repeat"] == 1
                    and not row["overflows"] and not row["gap_violations"], "unexpected raster result")
            candidate = work/f"{mode}_f0_s1.f32"
            row["sha256"] = _sha(candidate)
            require(images.setdefault(mode, row["sha256"]) == row["sha256"], "nondeterministic candidate")
            timings[mode].append(row["strip_ms"] + row["resolve_ms"])
            takes.append(row)

    subprocess.run([BIN/"pld-exact", pdl, "--frames", "0", "--threads", "1", "--out", work/"exact"],
                   check=True, stdout=subprocess.DEVNULL)
    reference = work/"exact_f0_s1.f32"
    quality = {}
    for mode in MODES:
        candidate = work/f"{mode}_f0_s1.f32"
        comparison = json.loads(subprocess.check_output(
            [BIN/"pld-compare", "image", reference, candidate, "--size", f"{width}x{height}"]))
        require(comparison["size"] == point["size"] and comparison["channels"] == 4, "wrong comparison")
        q = {k: comparison[k] for k in ("psnr_db", "max_abs_code", "worst_pixel", "pixels_over", "delta_e2000")}
        quality[mode] = dict(q, candidate_sha256=images[mode])
    return dict({k: v for k, v in point.items() if k != "data"}, takes=takes, quality=quality,
                reference_sha256=_sha(reference), **rank(timings, quality))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["prepare", "run"])
    args = parser.parse_args()
    if args.action == "prepare":
        require(not subprocess.check_output(["git", "status", "--porcelain"]), "need a clean checkout")
        pin = subprocess.check_output(["git", "rev-parse", "HEAD"], text=True).strip()
        print(json.dumps(dict(prepare(), commit=pin)))
        return

    require(os.environ.get("PALLADION_MEASURE_LOCK_FILE"), "run under tools/measure")
    bundle = json.load(sys.stdin)
    require(bundle["commit"] == (suite.ROOT/".pld-sync-commit").read_text().strip(), "different source pin")
    expected = [(s, i, [h*16//9, h]) for s, i in SHOTS for h in HEIGHTS]
    require([(p["shot"], p["frame"], p["size"]) for p in bundle["points"]] == expected, "changed selection")
    tools = {n: _sha(BIN/n) for n in ("pld-tier0", "pld-exact", "pld-compare")}

    def stamp():
        return subprocess.check_output([suite.ROOT/"perf/tools/mark.sh"], text=True).strip()

    print(json.dumps(dict(commit=bundle["commit"], source_tools=bundle["tools"], tools=tools,
                          nice=os.nice(0), bundle_sha256=evidence.digest(bundle))), flush=True)
    for point in bundle["points"]:
        before = stamp()
        with tempfile.TemporaryDirectory(prefix="c11-raster-") as tmp:
            row = measure(point, Path(tmp))
        print(json.dumps(dict(row, before=before, after=stamp()), allow_nan=False), flush=True)


if __name__ == "__main__":
    main()
