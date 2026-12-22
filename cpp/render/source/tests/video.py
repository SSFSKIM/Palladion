"""Whole 2D videos into CPU memory, on today's renderer. See video.md."""
import argparse
from collections import Counter
import json
from pathlib import Path
import re
import shutil
from statistics import median
import subprocess
import sys
import time

import rate

ROOT = rate.ROOT
BUILD = ROOT / "build/release"  # where perf/c11/suite.py finds the package tools
SHOTS = ("linearity_native", "recap_native", "projectile_native", "illustration")
ROWS = ("draw", "reuse")
SIZES = ((1920, 1080), (3840, 2160))
SAME_VIDEO = ("package", "adapter", "slots", "workers", "count", "width", "height")
SAME_PIXELS = ("kept", "tail", "sampled")
SAME_ROW = ("arm", "row", *SAME_VIDEO, "drawn", "reused", *SAME_PIXELS)


def runs(keys):
    return sum(i == 0 or key != keys[i - 1] for i, key in enumerate(keys))


def kinds(keys):
    """`held` equals the frame before it. `repeat` equals an older one: today's renderer draws it again."""
    seen, result = set(), []
    for i, key in enumerate(keys):
        result.append("held" if i and key == keys[i - 1] else "repeat" if key in seen else "new")
        seen.add(key)
    return result


def by_kind(times, kind):
    """Split the time between deliveries by the frame that ended each interval. Frames overlap in the
    pipeline, so this is where the stream advanced slowly, not what one frame would cost alone."""
    if len(times) != len(kind):
        raise ValueError("frame kinds do not cover the video")
    result = {}
    for name in ("new", "held", "repeat"):
        gaps = [times[i] - times[i - 1] for i in range(1, len(times)) if kind[i] == name]
        result[name] = dict(frames=kind.count(name), seconds=sum(gaps) / 1e9,
                            ms_per_frame=sum(gaps) / len(gaps) / 1e6 if gaps else None)
    return result


def schedule(shots, rows, blocks):
    """Each block runs every (shot, row) once. The leading shot rotates and the rows' order is balanced."""
    result = []
    for i, order in enumerate(rate.orders(rows, blocks)):
        turn = i % len(shots)
        result.append([(shot, row) for shot in [*shots[turn:], *shots[:turn]] for row in order])
    return result


def check_references(refs, package, distinct_runs):
    draw, reuse = refs["draw"], refs["reuse"]
    for row in refs.values():
        if row["package"] != package:
            raise ValueError("wrong package")
        want = row["count"] if row["row"] == "draw" else distinct_runs
        if row["drawn"] != want or row["drawn"] + row["reused"] != row["count"]:
            raise ValueError(f"{row['row']} drew {row['drawn']} frames, not {want}")
    if any(draw[k] != reuse[k] for k in SAME_VIDEO):
        raise ValueError("device or video differs between rows")
    if not draw["hash"] or any(draw[k] != reuse[k] for k in ("hash", *(k for k in SAME_PIXELS if k in draw))):
        raise ValueError("reuse changed the video's pixels")


def match(reference, sample):
    if reference["mode"] != "verify" or sample["mode"] not in ("rate", "profile"):
        raise ValueError("missing validation or measurement")
    for key in SAME_ROW:
        if reference[key] != sample[key]:
            raise ValueError(f"{reference['row']} changed {key}: {reference[key]} -> {sample[key]}")


def metrics(row, kind):
    n, drawn = row["count"], row["drawn"]
    result = dict(rate.metrics(row), delivered=n, drawn=drawn, seconds=row["elapsed_ns"] / 1e9,
                  ms_per_drawn_frame=row["elapsed_ns"] / drawn / 1e6, retries=row["retries"],
                  driver_allocations_per_frame=row["driver_allocations"] / n,
                  driver_frees_per_frame=row["driver_frees"] / n, driver_bytes=row["driver_bytes"],
                  by_kind=by_kind(row["delivered_ns"], kind), cpu_by_thread=rate.cpu_by_thread(row))
    if row["mode"] == "profile":
        threads = {}
        for t in row["threads"]:
            seen = threads.setdefault(t["name"], dict(count=0, ran_ms_per_frame=0, queued_ms_per_frame=0))
            seen["count"] += 1
            seen["ran_ms_per_frame"] += t["ran_ns"] / n / 1e6
            seen["queued_ms_per_frame"] += t["queued_ns"] / n / 1e6
        listed = sum(t["ran_ns"] for t in row["threads"])
        result.update(draw_gpu_ms_per_drawn_frame=(row["gpu_ns"] - row["copy_gpu_ns"]) / drawn / 1e6,
                      copy_gpu_ms_per_frame=row["copy_gpu_ns"] / n / 1e6,
                      copies_timed=row["copies_timed"], threads=threads,
                      unlisted_cpu_ms_per_frame=(row["cpu_ns"] - listed) / n / 1e6)
    return result


def summary(samples):
    first = samples[0]
    result = {k: first[k] for k in ("delivered", "drawn")}
    for name in ("fps", "seconds", "first_ms", "cpu_ms_per_frame", "ms_per_drawn_frame"):
        values = [s[name] for s in samples]
        result[name] = dict(median=median(values), low=min(values), high=max(values))
    for name in ("driver_allocations_per_frame", "driver_frees_per_frame", "driver_bytes", "retries"):
        result[name] = max(s[name] for s in samples)
    threads = [s["cpu_by_thread"] for s in samples if s["cpu_by_thread"]]
    if threads:
        busiest = [t["busiest"]["ms_per_frame"] for t in threads]
        winners = Counter(re.sub(r"\d+$", "", t["busiest"]["thread"]).strip() for t in threads)
        result["cpu_by_thread"] = {k: median(t[k] for t in threads) for k in threads[0] if k != "busiest"}
        result["cpu_by_thread"]["busiest"] = dict(threads=dict(winners), median=median(busiest),
                                                  low=min(busiest), high=max(busiest))
    result["by_kind"] = {}
    for name, kind in first["by_kind"].items():
        costs = [s["by_kind"][name]["ms_per_frame"] for s in samples]
        result["by_kind"][name] = dict(frames=kind["frames"], ms_per_frame=None if None in costs else median(costs))
    return result


def build_packages(names, out):
    sys.path.insert(0, str(ROOT / "perf/c11"))
    import suite
    data = suite.catalog(names)
    if data["gaps"]:
        raise ValueError(f"missing shots: {data['gaps']}")
    packages = {}
    for shot in data["shots"]:
        with suite.private_build(shot) as (root, dest, env):
            info, keys = suite._build(shot, dest, root / "package", env)
            path = out / f"{shot['name']}.pldn"
            shutil.copyfile(root / "package/scene.pldn", path)
        packages[shot["name"]] = dict(path=path, keys=keys, hash=info["package_hash"], fps=shot["fps"])
        print(shot["name"], len(keys), "frames,", runs(keys), "runs", flush=True)
    return packages


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="fresh directory for the complete result set")
    parser.add_argument("--shots", nargs="+", default=list(SHOTS))
    parser.add_argument("--size", action="append", help="WIDTHxHEIGHT (default: 1080p and 4K)")
    parser.add_argument("--frames", type=int, help="only the first frames of each shot: a check, not a video")
    parser.add_argument("--blocks", type=int, default=6, help="at least this many, rounded up to balance the rows")
    parser.add_argument("--verify-only", action="store_true", help="no rate or profile runs")
    args = parser.parse_args()
    sizes = [tuple(map(int, s.split("x"))) for s in args.size] if args.size else SIZES
    if args.blocks < 1 or (args.frames is not None and args.frames < 60):
        parser.error("need a block and at least 60 frames")
    out = args.output.resolve()
    out.mkdir()
    packages = build_packages(args.shots, out)
    for p in packages.values():
        p["keys"] = p["keys"][:args.frames]

    def launch(shot, row, mode, width, height, index=0):
        package = packages[shot]
        path = out / f"{height}-{shot}-{row}-{mode}-{index}.json"
        cmd = [BUILD / "bin/pld-source-legacy", package["path"], path,
               *map(str, (0, len(package["keys"]), width, height, 1)), mode, row]
        with path.with_suffix(".log").open("x") as log:
            subprocess.run(cmd, env=rate.environment(mode == "verify", out), stdout=log,
                           stderr=subprocess.STDOUT, timeout=1800, check=True)
        got = json.loads(path.read_text())
        if (got["row"], got["mode"], got["count"], got["width"], got["height"]) != (
                row, mode, len(package["keys"]), width, height):
            raise ValueError(f"{path.name}: wrong sample identity")
        return got

    report = dict(shots={k: dict(fps=p["fps"], package=p["hash"], frames=len(p["keys"]), runs=runs(p["keys"]),
                                 distinct=len(set(p["keys"]))) for k, p in packages.items()},
                  whole=args.frames is None, shutter_steps=1, sizes={})

    def save():  # after every size
        (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n")

    began = time.monotonic()
    for width, height in sizes:
        refs = {}
        for shot, package in packages.items():
            refs[shot] = {row: launch(shot, row, "verify", width, height) for row in ROWS}
            check_references(refs[shot], package["hash"], runs(package["keys"]))
            print(f"{height} {shot} verified, {time.monotonic() - began:.0f} s", flush=True)
        report["sizes"][height] = data = {"references": {
            shot: {row: {k: v for k, v in r.items() if k != "delivered_ns"} for row, r in rows.items()}
            for shot, rows in refs.items()}}
        if args.verify_only:
            save()
            continue

        def sample(shot, row, mode, index):
            with rate.Clocks() as clocks:
                got = launch(shot, row, mode, width, height, index)
            match(refs[shot][row], got)
            return dict(metrics(got, kinds(packages[shot]["keys"])), clocks=clocks.over(got))

        # Profiles first: one that cannot be read should fail before the timed blocks are spent.
        profiles = {shot: {row: sample(shot, row, "profile", 0) for row in ROWS} for shot in packages}
        samples = {shot: {row: [] for row in ROWS} for shot in packages}
        for i, block in enumerate(schedule(list(packages), list(ROWS), args.blocks)):
            for shot, row in block:
                samples[shot][row].append(sample(shot, row, "rate", i))
            print(f"{height} block {i} done, {time.monotonic() - began:.0f} s", flush=True)
        data["rows"] = {}
        for shot in packages:
            data["rows"][shot] = {}
            for row in ROWS:
                profile = profiles[shot][row]
                result = dict(summary(samples[shot][row]), samples=samples[shot][row], profile=profile,
                              pressure=rate.pressure(samples[shot][row], profile))
                data["rows"][shot][row] = result
                print(height, shot, row, json.dumps({k: v for k, v in result.items() if k != "samples"}), flush=True)
            lines = [rate.overview(row, refs[shot][row], d["samples"], d["profile"]) for row, d in data["rows"][shot].items()]
            print(f"{height} {shot}\n{rate.table(lines)}", flush=True)
        save()
    print(f"complete, {time.monotonic() - began:.0f} s", flush=True)


if __name__ == "__main__":
    main()
