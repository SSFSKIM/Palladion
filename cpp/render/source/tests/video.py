"""Whole 2D videos into CPU memory, on today's renderer and the new core. See video.md."""
import argparse
from collections import Counter
import json
import os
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
TODAY = ("draw", "reuse")
KINDS = ("new", "held", "repeat")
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
    for name in KINDS:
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


def check_core(refs, package, distinct_runs):
    """The new core against today's renderer: the same video and device. Its pixels are its own, reported in
    `difference` and never required to match; but its own rows must agree with each other. A `runs` row draws a held
    frame once, or a little more often: the loop draws one position in 64 whatever it equals, and a camera that moves
    by less than the keys can tell still changes the frame's description."""
    core = [row for row in refs.values() if row["arm"] == "core"]
    today, first = refs.get("draw", core[0]), core[0]
    for row in core:
        if row["package"] != package or any(row[k] != today[k] for k in ("adapter", "count", "width", "height")):
            raise ValueError("device or video differs between renderers")
        if row["hash"] != first["hash"]:
            raise ValueError("the new core's settings changed its pixels")
        if row["drawn"] + row["reused"] != row["count"]:
            raise ValueError("drawn and reused frames do not add up")
    every = [row for name, row in refs.items() if row["arm"] == "core" and not name.startswith("runs")]
    if any(row["drawn"] != row["count"] for row in every):
        raise ValueError("the new core left out frames")
    held = [row["drawn"] for name, row in refs.items() if name.startswith("runs")]
    if any(drawn != held[0] or drawn < distinct_runs for drawn in held):
        raise ValueError(f"the new core drew {held} runs of equal frames; the package has {distinct_runs}")


def default_settings():
    """The first run's, a window of 16, the loop's default (twice a pool that leaves three CPUs) and beyond."""
    cpus = os.cpu_count() or 4
    return [rate.FIRST_RUN, *((cpus, window, rate.QUEUE_MS, rate.AHEAD) for window in sorted({16, *default_window(), 32}))]


def default_window():
    return [2 * max(3, (os.cpu_count() or 4) - 3)]


def nodes(row, kind):
    """GPU ms of each node, for a new and for a held frame, and over all delivered frames; and what the rules estimate
    for it in a new frame, which only the new core's have."""
    result = {}
    rules = rate.node_ns(row, "node_estimate_ns") if "node_estimate_ns" in row else {}
    for name, spent in rate.node_ns(row).items():
        result[name] = {"every frame": sum(spent) / len(spent) / 1e6}
        for which in KINDS:
            ours = [ns for ns, k in zip(spent, kind, strict=True) if k == which]
            result[name][which] = median(ours) / 1e6 if ours else None
        if name in rules:
            ours = [ns for ns, k in zip(rules[name], kind, strict=True) if k == "new"]
            result[name]["rules, new"] = median(ours) / 1e6 if ours else None
    return result


def quarters(at):
    """CPU ms per delivered frame over each quarter of the video: a cost that grows with the job's length shows here."""
    ends = [round(i * (len(at) - 1) / 4) for i in range(5)]
    return [(at[b] - at[a]) / (b - a) / 1e6 for a, b in zip(ends, ends[1:])]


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
    if at := row.get("cpu_at_delivery_ns"):
        result["loop_cpu_by_kind"] = {thread: {k: v["ms_per_frame"] for k, v in by_kind(ns, kind).items()}
                                      for thread, ns in at.items() if ns}
        result["loop_cpu_by_quarter"] = {thread: quarters(ns) for thread, ns in at.items() if ns}
    result.update({k: row[k] for k in ("live_frames", "frame_bytes_at_submission", "store_bytes_at_submission", "queue_ms", "ahead",
                                      "gpu_gap_ns", "frame_gpu_ns", "estimated_unit_ns", "frame_budget_bytes")
                   if k in row})
    if row["mode"] == "profile" and row["arm"] == "legacy":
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
    parser.add_argument("--settings", type=rate.setting, nargs="*", metavar="POOLxWINDOW[xQUEUE_MS[xAHEAD]]",
                        default=default_settings(),
                        help="the new core's rows, as in rate.py (none: today's renderer alone)")
    parser.add_argument("--runs", type=rate.setting, nargs="*", metavar="POOLxWINDOW[xQUEUE_MS[xAHEAD]]",
                        help="the new core's rows that draw a run of equal frames once, as it does by default (one, "
                             "with the loop's default window)")
    parser.add_argument("--copy", action="store_true",
                        help="copy every frame into the program's memory; else read samples where the frame lies, and "
                             "copy only the last 16")
    parser.add_argument("--cpu", action="store_true",
                        help="only the new core, on lavapipe: a check of the program and its stability, never a rate")
    args = parser.parse_args()
    core = rate.loop_arms("core", args.settings)
    if args.runs and not core:
        parser.error("a --runs row is checked against a --settings row")
    if core:
        default = [(os.cpu_count() or 4, window, rate.QUEUE_MS, rate.AHEAD) for window in default_window()]
        core.update(rate.loop_arms("runs", default if args.runs is None else args.runs))
    rows = [*([] if args.cpu else TODAY), *core]
    if len(rows) < 2:
        parser.error("need two rows")
    sizes = [tuple(map(int, s.split("x"))) for s in args.size] if args.size else SIZES
    if args.blocks < 1 or (args.frames is not None and args.frames < 60):
        parser.error("need a block and at least 60 frames")
    out = args.output.resolve()
    out.mkdir()
    packages = build_packages(args.shots, out)
    for p in packages.values():
        p["keys"] = p["keys"][:args.frames]

    def start(shot, row, mode, width, height, index=0, pipe=None):
        """`pipe`: today's frames, written by one program and compared by the other."""
        package, count = packages[shot], len(packages[shot]["keys"])
        path = out / f"{height}-{shot}-{row}-{mode}-{index}.json"
        if row in core:
            cmd = [BUILD / "bin/pld-source-2d", package["path"], path, *map(str, (count, width, height)), mode,
                   "cpu" if args.cpu else "hardware", *map(str, core[row][1:]),
                   "runs" if core[row][0] == "runs" else "frames"]
        else:
            cmd = [BUILD / "bin/pld-source-legacy", package["path"], path,
                   *map(str, (0, count, width, height, 1)), mode, row]
        if pipe is not None:
            cmd.append(f"{'compare' if row in core else 'write'}:{pipe}")
        env = rate.environment(mode == "verify", out, args.copy)
        if args.cpu:
            env.update(rate.lavapipe())
        with path.with_suffix(".log").open("x") as log:
            return path, subprocess.Popen(cmd, env=env, stdout=log, stderr=subprocess.STDOUT,
                                          pass_fds=() if pipe is None else (pipe,))

    def finish(shot, row, mode, width, height, path, process):
        if process.wait(timeout=1800):
            raise RuntimeError(f"{path.stem} failed: {path.with_suffix('.log').read_text()[-2000:]}")
        got = json.loads(path.read_text())
        if (got["row"], got["mode"], got["count"], got["width"], got["height"]) != (
                "core" if row in core else row, "profile" if mode == "passes" else mode, len(packages[shot]["keys"]), width, height):
            raise ValueError(f"{path.name}: wrong sample identity")
        if row in core:
            kind, *settings = core[row]
            ran = [got[k] for k in ("arm", "workers", "slots", "queue_ms", "ahead", "positions")]
            if ran != ["core", *settings, "runs" if kind == "runs" else "frames"]:
                raise ValueError(f"{path.name}: ran with other settings: {ran}")
        return dict(got, row=row)

    def launch(shot, row, mode, width, height, index=0):
        path, process = start(shot, row, mode, width, height, index)
        try:
            return finish(shot, row, mode, width, height, path, process)
        finally:
            process.kill()  # its own process, and only if it is still there

    def verify(shot, width, height):
        """Every row once, validated. Today's `draw` and the first core row run together, joined by a pipe."""
        if args.cpu:
            return {row: launch(shot, row, "verify", width, height) for row in rows}
        joined = [("draw", 1), (next(iter(core)), 0)] if core else [("draw", None)]
        ends, running, refs = os.pipe(), [], {}
        try:
            for row, end in joined:
                running.append((row, *start(shot, row, "verify", width, height,
                                            pipe=None if end is None else ends[end])))
            for end in ends:
                os.close(end)  # so that either program sees the other end early
            ends = ()
            for row, path, process in running:
                refs[row] = finish(shot, row, "verify", width, height, path, process)
        finally:
            for end in ends:
                os.close(end)
            for _, _, process in running:
                process.kill()
                process.wait()
        for row in rows:
            if row not in refs:
                refs[row] = launch(shot, row, "verify", width, height)
        return refs

    report = dict(shots={k: dict(fps=p["fps"], package=p["hash"], frames=len(p["keys"]), runs=runs(p["keys"]),
                                 distinct=len(set(p["keys"]))) for k, p in packages.items()},
                  whole=args.frames is None, shutter_steps=1, copied=args.copy, cpus=os.cpu_count(),
                  executor="cpu" if args.cpu else "hardware", sizes={})

    def save():  # after every size
        (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n")

    began = time.monotonic()
    for width, height in sizes:
        refs = {}
        for shot, package in packages.items():
            refs[shot] = verify(shot, width, height)
            if not args.cpu:
                check_references({row: refs[shot][row] for row in TODAY}, package["hash"], runs(package["keys"]))
            if core:
                check_core(refs[shot], package["hash"], runs(package["keys"]))
                print(f"{height} {shot} core against today:",
                      json.dumps(refs[shot][next(iter(core))].get("difference")), flush=True)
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
        profiles = {shot: {row: sample(shot, row, "profile", 0) for row in rows} for shot in packages}
        data["nodes"] = {shot: {} for shot in packages}
        for shot in packages:
            for row in dict.fromkeys((rows[0], *list(core)[:1])):  # where the time goes does not depend on the settings
                got = launch(shot, row, "passes", width, height)
                match(refs[shot][row], got)
                data["nodes"][shot][row] = by_node = nodes(got, kinds(packages[shot]["keys"]))
                print(f"{height} {shot} {row}, GPU ms by node\n"
                      + rate.table([{"node": name, **ms} for name, ms in by_node.items()]), flush=True)
        samples = {shot: {row: [] for row in rows} for shot in packages}
        for i, block in enumerate(schedule(list(packages), rows, args.blocks)):
            for shot, row in block:
                samples[shot][row].append(sample(shot, row, "rate", i))
            print(f"{height} block {i} done, {time.monotonic() - began:.0f} s", flush=True)
        data["rows"] = {}
        for shot in packages:
            data["rows"][shot] = {}
            for row in rows:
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
