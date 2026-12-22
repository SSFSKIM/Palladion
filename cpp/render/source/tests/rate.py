"""Paired, whole-frame throughput check for a booked native device. See rate.md."""
import argparse
from itertools import permutations
import json
import os
from pathlib import Path
from statistics import median
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[4]
FIRST, COUNT, STEPS = 102, 96, 8


def orders(arms, blocks):
    # Reverse adjacent blocks. Three arms get the six permutations once.
    cycle = [list(row) for row in permutations(arms) if row[0] < row[-1]]
    balanced = [order for row in cycle for order in (row, row[::-1])]
    if blocks < len(balanced) or blocks % len(balanced):
        raise ValueError(f"need a positive multiple of {len(balanced)} blocks")
    return balanced * (blocks // len(balanced))


def check_references(refs):
    if len({(r["package"], r["adapter"]) for r in refs.values()}) != 1:
        raise ValueError("package or device differs between arms")
    if "regions" in refs and refs["regions"]["hash"] != refs["plain"]["hash"]:
        raise ValueError("regions changed plain pixels in validation")


def match(reference, sample):
    if reference["mode"] != "verify" or sample["mode"] not in ("rate", "profile"):
        raise ValueError("missing validation or measurement")
    for key in ("arm", "hash", "package", "adapter", "slots", "workers", "count", "width", "height"):
        if reference[key] != sample[key]:
            raise ValueError(f"{reference['arm']} changed {key}: {reference[key]} -> {sample[key]}")


def metrics(row):
    n = row["count"]
    t = row["delivered_ns"]
    wall = row["elapsed_ns"]
    if (len(t) != n or n < 60 or not 0 < t[0] < t[-1] <= wall or
            any(x >= y for x, y in zip(t, t[1:])) or row["cpu_ns"] <= 0):
        raise ValueError("missing or unordered delivery times")
    trim = 8
    steady = t[-trim-1] - t[trim]
    result = dict(fps=1e9*n/wall, first_ms=t[0]/1e6, steady_fps=1e9*(n-2*trim-1)/steady,
                  cpu_ms_per_frame=row["cpu_ns"]/n/1e6)
    gpu = row["gpu_ns"]
    if row["mode"] == "profile":
        if not 0 < gpu <= wall:
            raise ValueError(f"invalid GPU brackets {gpu} ns for {wall} ns elapsed")
        result.update(gpu_ms_per_frame=gpu/n/1e6, bracket_fraction=gpu/wall,
                      uncovered_ms_per_frame=(wall-gpu)/n/1e6)
    elif gpu:
        raise ValueError("GPU brackets in a throughput sample")
    return result


def environment(verify, out):
    env = {k: v for k, v in os.environ.items()
           if (not k.startswith(("VK_", "MTL_", "PALLADION_GPU_")) or
               k in {"VK_ADD_LAYER_PATH", "VK_LAYER_PATH"})}
    env.update(PALLADION_RUNTIME_DIR=str(out / "runtime"), PALLADION_SELF_CHECK="0")
    if verify and sys.platform == "darwin":
        env.update(MTL_DEBUG_LAYER="1", MTL_SHADER_VALIDATION="1", MTL_DEBUG_LAYER_ERROR_MODE="assert")
    elif not verify and sys.platform != "darwin":
        env.update(VK_LOADER_LAYERS_DISABLE="~implicit~")
    return env


def paired(rows, baseline):
    report = {}
    for arm in rows[0]:
        if arm == baseline:
            continue
        for name in ("fps", "steady_fps"):
            ratios = [block[arm][name]/block[baseline][name] for block in rows]
            mid = median(ratios)
            report[f"{arm}/{baseline} {name}"] = dict(ratios=ratios, median=mid,
                                                       relative_range=(max(ratios)-min(ratios))/mid)
    return report


def pressure(rows, profile):
    # Diagnostic only. A profiled interval spans GPU commands, not
    # necessarily occupied shader lanes. No subtraction of CPU from wall.
    speed = profile["fps"] / median(row["fps"] for row in rows)
    covered = profile["bracket_fraction"]
    if abs(speed - 1) > .05:
        why = "perturbed profile; do not infer bottleneck"
    elif covered >= .90:
        why = "mostly GPU-bracketed; likely waiting on the device"
    elif covered < .70:
        why = "substantial GPU gaps; inspect CPU work, waits and submission cadence"
    else:
        why = "mixed or inconclusive"
    return dict(profile_to_rate=speed, interpretation=why)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="fresh directory for the complete result set")
    parser.add_argument("--build", type=Path, default=ROOT / "build/release")
    parser.add_argument("--regions", action="store_true", help="add #636 on builds that support it")
    parser.add_argument("--blocks", type=int, help="multiple of two (or six with --regions)")
    parser.add_argument("--verify-only", action="store_true", help="no rate or profile runs")
    args = parser.parse_args()
    arms = ["legacy", "plain"] + (["regions"] if args.regions else [])
    schedule = orders(arms, args.blocks if args.blocks is not None else (6 if args.regions else 4))
    out = args.output.resolve()
    out.mkdir()
    sys.path.insert(0, str(ROOT / "perf/c11/library/classroom"))
    from scene import classroom
    wire, package = out / "classroom.wire", out / "classroom.pldn"
    classroom(revised=False).write_wire(wire)
    subprocess.run([args.build / "cpp/ir/pld-ir", "build", wire, "-o", package], check=True, timeout=300)

    def launch(arm, mode, width, height, index=0):
        path = out / f"{height}-{mode}-{index}-{arm}.json"
        binary = "pld-source-legacy" if arm == "legacy" else "pld-first-3d"
        cmd = [args.build / "bin" / binary, package, path, *map(str, (FIRST, COUNT, width, height, STEPS)), mode]
        if arm != "legacy":
            cmd.append(arm)
        print(path.name, flush=True)
        with path.with_suffix(".log").open("x") as log:
            subprocess.run(cmd, env=environment(mode == "verify", out), stdout=log, stderr=subprocess.STDOUT,
                           timeout=720, check=True)
        row = json.loads(path.read_text())
        if (row["arm"], row["mode"], row["width"], row["height"], row["count"]) != (arm, mode, width, height, COUNT):
            raise ValueError(f"{path.name}: wrong sample identity")
        return row

    report = {"first": FIRST, "count": COUNT, "steps": STEPS, "order": schedule, "sizes": {}}
    for width, height in [(1920, 1080), (3840, 2160)]:
        refs = {arm: launch(arm, "verify", width, height) for arm in arms}
        check_references(refs)
        info = {arm: {k: v for k, v in r.items() if k != "delivered_ns"} for arm, r in refs.items()}
        print(json.dumps(info), flush=True)
        report["sizes"][height] = data = {"references": info}
        if args.verify_only:
            continue

        def sample(arm, mode, index):
            row = launch(arm, mode, width, height, index)
            match(refs[arm], row)
            result = dict(metrics(row), retries=row["retries"])
            print(json.dumps(result), flush=True)
            return result

        data["blocks"] = [{arm: sample(arm, "rate", i) for arm in order} for i, order in enumerate(schedule)]
        data["paired"] = paired(data["blocks"], "legacy")
        if args.regions:
            against_plain = paired(data["blocks"], "plain")
            data["paired"].update({k: v for k, v in against_plain.items() if k.startswith("regions/")})
        print(json.dumps(data["paired"]), flush=True)
        data["profiles"] = {arm: sample(arm, "profile", 0) for arm in arms}
        data["pressure"] = {arm: pressure([b[arm] for b in data["blocks"]], data["profiles"][arm]) for arm in arms}
        print(json.dumps(data["pressure"]), flush=True)
    (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n")


if __name__ == "__main__":
    main()
