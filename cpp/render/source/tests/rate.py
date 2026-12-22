"""Paired, whole-frame throughput check for a booked native device. See rate.md."""
import argparse
from collections import Counter
from datetime import datetime
import json
import os
from pathlib import Path
import re
from statistics import median
import subprocess
import sys
import threading
import time

ROOT = Path(__file__).resolve().parents[4]
FIRST, COUNT = 102, 96
SIZES = {1080: (1920, 1080), 2160: (3840, 2160)}
LONG_COUNT, LONG_ENDS, LONG_LIMIT = 3000, 500, 1.25
VIEW_TRIALS = ("stock", "opaque", "light", "double", "indexed", "all")


def orders(arms, blocks=6):
    """Blocks in which every arm takes every place, and follows every other arm, equally often. An even number of
    arms needs that many blocks, an odd number twice as many, each order beside its reverse: `blocks` is rounded up."""
    n = len(arms)
    zigzag = [(i + 1) // 2 if i % 2 else (n - i // 2) % n for i in range(n)]
    square = [[arms[(k + shift) % n] for k in zigzag] for shift in range(n)]
    balanced = square if n % 2 == 0 else [order for row in square for order in (row, row[::-1])]
    return balanced * -(-max(blocks, 1) // len(balanced))


def setting(text):
    """POOLxWINDOW or POOLxWINDOWxQUEUE: the loop's pool threads, the most frames of a job it works on at once, and the
    ms of estimated GPU work a video may have on the queue. The loop keeps that to 4 so that an edit never waits long."""
    values = tuple(map(int, text.split("x")))
    if not 2 <= len(values) <= 3 or min(values) < 1:
        raise ValueError(text)
    return (*values, QUEUE_MS)[:3]


def loop_arms(kind, settings):
    return {f"{kind}-{pool}x{window}" + (f"x{queue}" if queue != QUEUE_MS else ""): (kind, pool, window, queue)
            for pool, window, queue in settings}


QUEUE_MS = 4
FIRST_RUN = (3, 3, QUEUE_MS)  # what the first comparison ran with


def default_settings(steps, height):
    """Every CPU, with more and more frames at once, and at last without a limit on the queue. At eight steps the first
    run's settings too. At 4K a 24 GB card holds seven frames at most: a wider window would only wait for memory."""
    cpus = os.cpu_count() or 3
    windows = (4, 7) if height > 1080 else (4, 16) if steps == 1 else (4, 8, 16)
    return [*([] if steps == 1 else [FIRST_RUN]), *((cpus, window, QUEUE_MS) for window in windows),
            (cpus, windows[-1], 10_000)]


def check_references(refs):
    if len({(r["package"], r["adapter"]) for r in refs.values()}) != 1:
        raise ValueError("package or device differs between arms")
    loop = {arm: row for arm, row in refs.items() if arm != "legacy"}
    first = next(iter(loop))
    for arm, row in loop.items():
        if row["hash"] != loop[first]["hash"]:
            raise ValueError(f"{arm} changed {first}'s pixels in validation")


def check_recycling(refs, views):
    """The regions arm is only that arm if every frame reuses one view's storage for all of them.
    With one view there is nothing to reuse."""
    for arm, row in refs.items():
        if not (arm.startswith("regions") or row.get("arm") == "regions") or views == 1 or row["recycled_views"] == [views, views]:
            continue
        raise ValueError(f"{arm} recycled {row['recycled_views']} of {views} views a frame (fewest, most): "
                         f"{row['recycling_declined'] or 'no view is made in the unit that holds the output'}")


def growth(row):
    a, b, c, d = row["engine_cpu_ns"]
    if not 0 < a < b <= c < d:  # 0: a thread was gone
        raise ValueError(f"the engine's CPU clocks did not advance: {row['engine_cpu_ns']}")
    first, last = (b-a)/LONG_ENDS/1e6, (d-c)/LONG_ENDS/1e6
    return dict(first_ms_per_frame=first, last_ms_per_frame=last, ratio=last/first)


def check_growth(report):
    slow = [f"{arm} {row['ratio']:.2f}" for arm, row in report.items() if row["ratio"] > LONG_LIMIT]
    if slow:
        raise ValueError(f"the engine's CPU per frame grew more than {LONG_LIMIT} times over the job: {', '.join(slow)}")


def cpu_by_thread(row):
    """CPU ms per delivered frame, by what the thread does; the copy into the program's memory apart, since it is
    neither renderer's work. `busiest` is the most any one thread spent on anything else: that thread alone caps the
    rate at its inverse. Threads the program did not name are today's renderer's, or the driver's."""
    if not row.get("threads"):
        return None  # not Linux
    n, copy = row["count"] * 1e6, row["copy_cpu_ns"]
    # The copy runs on the loop's stream thread, and in today's renderer on the job's own.
    own = [(t["name"], t["ran_ns"] - (copy if t["id"] == row["copy_thread"] else 0)) for t in row["threads"]]
    named = any(name == "scheduler" for name, _ in own)
    name, ran = max(own, key=lambda t: t[1])
    result = dict(busiest=dict(thread=name, ms_per_frame=ran / n), copy_ms_per_frame=copy / n,
                  all_ms_per_frame=sum(t for _, t in own) / n)
    if named:
        pool = [ran for name, ran in own if name.startswith("pool ")]
        result.update(scheduler=sum(r for name, r in own if name == "scheduler") / n, pool=sum(pool) / n,
                      pool_busiest=max(pool, default=0) / n, stream=sum(r for name, r in own if name == "stream") / n,
                      gpu_layer_busiest=max((r for name, r in own if name == "gpu layer"), default=0) / n)
    return result


def match(reference, sample):
    if reference["mode"] != "verify" or sample["mode"] not in ("rate", "profile"):
        raise ValueError("missing validation or measurement")
    # A timed run keeps its last frames and samples the others: compare those where there are any.
    pixels = ("kept", "tail", "sampled") if "tail" in reference else ("hash",)
    for key in ("arm", *pixels, "package", "adapter", "slots", "workers", "count", "width", "height"):
        if reference[key] != sample[key]:
            raise ValueError(f"{reference['arm']} changed {key}: {reference[key]} -> {sample[key]}")


def metrics(row, *, view_trial=False):
    n = row["count"]
    t = row["delivered_ns"]
    wall = row["elapsed_ns"]
    if (len(t) != n or n < 60 or not 0 < t[0] < t[-1] <= wall or
            any(x >= y for x, y in zip(t, t[1:])) or row["cpu_ns"] <= 0):
        raise ValueError("missing or unordered delivery times")
    # For the view trial exclude the first third and the final sixth (the 16 copied frames).
    start, stop = (n//3, n-n//6) if view_trial else (8, n-8)
    steady = t[stop-1] - t[start]
    result = dict(fps=1e9*n/wall, first_ms=t[0]/1e6, steady_fps=1e9*(stop-start-1)/steady,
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


def environment(verify, out, copy=True):
    env = {k: v for k, v in os.environ.items()
           if (not k.startswith(("VK_", "MTL_", "PALLADION_GPU_")) or
               k in {"VK_ADD_LAYER_PATH", "VK_LAYER_PATH"})}
    env.pop("PALLADION_VIEW_TRIAL", None)
    env.update(PALLADION_RUNTIME_DIR=str(out / "runtime"), PALLADION_SELF_CHECK="0",
               PLD_CONSUME="copy" if copy else "in-place")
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


def device_memory():
    # Every GPU, one line each: more than one is no number, since nothing here says which one renders.
    out = subprocess.run(["nvidia-smi", "--query-gpu=memory.used", "--format=csv,noheader,nounits"],
                         capture_output=True, text=True, check=True, timeout=30).stdout
    return int(out) * 2**20


class DeviceMemory:
    """The whole device's peak over what it held before: the same measure for every arm, meaningful on a machine
    nothing else uses. Only around the untimed references. A tool that is missing or fails gives no figure, never a
    failed run."""
    def __init__(self, read=device_memory):
        self.read, self.done = read, threading.Event()
        self.base = self.peak = self.sample()
        self.thread = threading.Thread(target=self.watch)

    def sample(self):
        try:
            return self.read()
        except (OSError, ValueError, subprocess.SubprocessError):
            return None

    def watch(self):
        while self.peak is not None and not self.done.wait(.1):
            now = self.sample()
            self.peak = None if now is None else max(self.peak, now)

    def __enter__(self):
        self.thread.start()
        return self

    def __exit__(self, *_):
        self.done.set()
        self.thread.join()

    def bytes(self):
        return None if self.peak is None else self.peak - self.base


class Clocks:
    """The GPU's clocks while a timed program runs, ten times a second. A card slows down whenever it is idle, so an
    arm that leaves gaps can be slower than its work; nothing here holds the clocks. Nothing without `nvidia-smi`, or
    with more than one GPU, since nothing says which one renders."""
    COMMAND = ["nvidia-smi", "--query-gpu=index,timestamp,pstate,clocks.sm,clocks.mem,clocks.max.sm,clocks.max.mem,"
               "power.draw,clocks_throttle_reasons.active",
               "--format=csv,noheader,nounits", "-lms", "100"]

    def __init__(self, command=None):
        self.command, self.lines, self.process = command or self.COMMAND, [], None
        self.epoch = time.time_ns() - time.monotonic_ns()  # its timestamps are the wall clock's

    def __enter__(self):
        try:
            self.process = subprocess.Popen(self.command, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
        except OSError:
            return self
        self.reader = threading.Thread(target=lambda: self.lines.extend(self.process.stdout))
        self.reader.start()
        return self

    def __exit__(self, *_):
        if self.process:
            self.process.terminate()
            self.process.wait(timeout=10)
            self.reader.join(timeout=10)
            self.process.stdout.close()

    def over(self, row):
        """The lowest and the median over the measured stream of `row`, a program's result."""
        inside, gpus, watts, why = [], set(), [], Counter()
        for line in self.lines:
            try:
                index, stamp, state, *clocks = (field.strip() for field in line.split(","))
                at = datetime.strptime(stamp, "%Y/%m/%d %H:%M:%S.%f").timestamp() * 1e9 - self.epoch
                core, memory, most_core, most_memory = map(int, clocks[:4])
                power, reasons = [*clocks[4:], "", ""][:2]
            except ValueError:
                continue  # a cut line, or a field this GPU does not report
            gpus.add(index)
            if row["began_ns"] <= at <= row["began_ns"] + row["elapsed_ns"]:
                inside.append((state, core, memory, most_core, most_memory))
                watts.append(power)
                why[reasons] += 1
        if len(gpus) != 1 or not inside:
            return None
        states, core, memory, most_core, most_memory = zip(*inside)
        watts = [float(w) for w in watts if w.replace(".", "", 1).isdigit()]
        return dict(samples=len(inside), states=dict(Counter(states)), watts=median(watts) if watts else None,
                    slowdown_reasons={k: n for k, n in why.items() if k},  # NVML's bits: 0x4 is the power cap
                    core_mhz=dict(low=min(core), median=median(core), most=max(most_core)),
                    memory_mhz=dict(low=min(memory), median=median(memory), most=max(most_memory)))


def node_ns(row):
    """Each frame's time in each kind of node: a node's number in the graph differs between frames."""
    result = {}
    for name, spent in row["node_ns"].items():
        name = re.sub(r"#\d+", "", name)
        result[name] = [a + b for a, b in zip(result.get(name, [0] * len(spent)), spent, strict=True)]
    return result


def nodes(row):
    """Median GPU ms of each node over the measured frames."""
    return {name: median(spent) / 1e6 for name, spent in node_ns(row).items()}


def table(rows):
    """Aligned text; a missing figure is a dash."""
    def show(v):
        if isinstance(v, float):
            return f"{v:.0f}" if abs(v) >= 100 else f"{v:.3g}"
        return "-" if v is None else str(v)
    names = list(dict.fromkeys(name for row in rows for name in row))
    cells = [names, *([show(row.get(name)) for name in names] for row in rows)]
    widths = [max(map(len, column)) for column in zip(*cells)]
    return "\n".join("  ".join(c.ljust(w) for c, w in zip(row, widths)).rstrip() for row in cells)


def overview(arm, reference, samples, profile):
    """One arm's line: first whether the loop did what it should, then its speed, then what may have held it back."""
    threads = [s["cpu_by_thread"] for s in samples if s["cpu_by_thread"]]
    clocks = [s["clocks"] for s in samples if s["clocks"]]
    live, gap = profile.get("live_frames") or {}, profile.get("gpu_gap_ns") or {}
    def mid(key):
        values = [t[key] for t in threads if key in t]
        return median(values) if values else None
    def mb(row, key):
        return row[key] / 1e6 if row.get(key) else None
    return {
        "arm": arm, "units": "-".join(map(str, sorted(set(reference["units"])))) if "units" in reference else None,
        "frame MB": mb(reference, "one_frame_bytes"), "MB in flight": mb(profile, "frame_bytes_at_submission"),
        "budget MB": mb(profile, "frame_budget_bytes"), "retries": max(s["retries"] for s in samples),
        "allocs/frame": max(s["driver_allocations_per_frame"] for s in samples),
        "frames in flight": f"{live['mean']:.1f}/{live['peak']}" if live else None,
        "fps": median(s["fps"] for s in samples), "profile fps": profile["fps"], "GPU ms": profile["gpu_ms_per_frame"],
        "estimated/one frame ms": f"{profile['estimated_unit_ns'] / 1e6:.3g}/{profile['frame_gpu_ns'] / 1e6:.3g}"
                                  if "frame_gpu_ns" in profile else None,
        "GPU busy %": 100 * profile["bracket_fraction"], "gap ms": gap["median"] / 1e6 if gap else None,
        "busiest thread ms": median(t["busiest"]["ms_per_frame"] for t in threads) if threads else None,
        "scheduler ms": mid("scheduler"), "pool ms": mid("pool"),
        "core MHz low/median/most": "/".join(str(round(v)) for v in (
            min(c["core_mhz"]["low"] for c in clocks), median(c["core_mhz"]["median"] for c in clocks),
            max(c["core_mhz"]["most"] for c in clocks))) if clocks else None,
        "memory MHz low/most": "/".join(str(v) for v in (
            min(c["memory_mhz"]["low"] for c in clocks), max(c["memory_mhz"]["most"] for c in clocks))) if clocks else None,
        "W": median(w) if (w := [c["watts"] for c in clocks if c["watts"]]) else None,
        "slowdown": ",".join(sorted({r[-6:] for c in clocks for r in c["slowdown_reasons"]})) if clocks else None,
        "states": ",".join(sorted({s for c in clocks for s in c["states"]})) if clocks else None}


def build_package(build, out, name, **variant):
    sys.path.insert(0, str(ROOT / "perf/c11/library/classroom"))
    from scene import classroom
    wire, package = out / f"{name}.wire", out / f"{name}.pldn"
    classroom(revised=False, **variant).write_wire(wire)
    subprocess.run([build / "cpp/ir/pld-ir", "build", wire, "-o", package], check=True, timeout=300)
    return package


def lavapipe():
    env = dict(VK_DRIVER_FILES=os.environ["PALLADION_LAVAPIPE_ICD"])
    if lib := os.getenv("PALLADION_LAVAPIPE_LIBRARY_PATH"):
        env["LD_LIBRARY_PATH"] = ":".join(filter(None, (lib, os.getenv("LD_LIBRARY_PATH"))))
    return env


def long_job(build, out):
    """The loop's own CPU per frame at the two ends of one long job. No GPU; see rate.md."""
    package = build_package(build, out, "long", move_seconds=(FIRST+LONG_COUNT)//30, smallest=3)
    env = dict(environment(False, out), **lavapipe())
    report = {}
    for arm in ("plain", "kept"):
        path = out / f"long-{arm}.json"
        with path.with_suffix(".log").open("x") as log:
            subprocess.run([build / "bin/pld-first-3d", package, path,
                            *map(str, (FIRST, LONG_COUNT, 64, 36, 8)), "long", arm],
                           env=env, stdout=log, stderr=subprocess.STDOUT, timeout=600, check=True)
        report[arm] = growth(json.loads(path.read_text()))
        print(arm, json.dumps(report[arm]), flush=True)
    (out / "long.json").write_text(json.dumps(report, indent=2) + "\n")
    check_growth(report)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="fresh directory for the complete result set")
    parser.add_argument("--build", type=Path, default=ROOT / "build/release")
    parser.add_argument("--regions", action="store_true", help="add #636 on builds that support it")
    parser.add_argument("--view-trial", action="store_true",
                        help="compare view variants to stock at one setting and one shutter count; "
                             "steady fps excludes the first third and last sixth")
    parser.add_argument("--view-parts", action="store_true", help="isolate the empty-list costs instead of raster switches")
    parser.add_argument("--with-legacy", action="store_true", help="include legacy and combined raster switches")
    parser.add_argument("--blocks", type=int, default=6, help="at least this many, rounded up to balance the arms")
    parser.add_argument("--verify-only", action="store_true", help="no rate or profile runs")
    parser.add_argument("--sizes", type=int, nargs="+", choices=list(SIZES), default=list(SIZES), help="frame heights")
    parser.add_argument("--steps", type=int, nargs="+", choices=(1, 8), default=[1, 8], help="shutter steps")
    parser.add_argument("--settings", type=setting, nargs="+", metavar="POOLxWINDOW[xQUEUE_MS]",
                        help="what the loop runs with, in place of default_settings()")
    parser.add_argument("--copy", action="store_true",
                        help="copy every frame into the program's memory; else read samples where the frame lies, and "
                             "copy only the last 16")
    parser.add_argument("--long", action="store_true", help="only the long job on the CPU executor: no GPU, no rates")
    args = parser.parse_args()
    if (args.view_parts or args.with_legacy) and not args.view_trial:
        parser.error("--view-parts and --with-legacy require --view-trial")
    if args.view_trial and (args.long or len(args.steps) != 1 or len(args.settings or []) != 1 or
                            (8 in args.steps and not args.regions)):
        parser.error("--view-trial requires one --steps count (8 needs --regions) and one --settings value, without --long")
    out = args.output.resolve()
    out.mkdir()
    if args.long:
        return long_job(args.build, out)
    package = build_package(args.build, out, "classroom")

    kind = "regions" if args.regions else "plain"
    variants = ("stock", "nocount", "noread", "notail", "opaque", "all") if args.view_parts else VIEW_TRIALS
    if args.with_legacy:
        variants += ("raster",)
    trials = dict.fromkeys(variants, (kind, *args.settings[0])) if args.view_trial else None
    cases = {(height, steps): trials or loop_arms(kind, args.settings or default_settings(steps, height))
             for steps in args.steps for height in args.sizes}

    def launch(arm, mode, width, height, steps, index=0, *, force_plain=False):
        label = f"plain-{arm}" if force_plain else arm
        path = out / f"{height}-{steps}step-{mode}-{index}-{label}.json"
        binary = "pld-source-legacy" if arm == "legacy" else "pld-first-3d"
        cmd = [args.build / "bin" / binary, package, path, *map(str, (FIRST, COUNT, width, height, steps)), mode]
        kind, *settings = {**cases[height, steps], "plain": ("plain", *FIRST_RUN)}.get(arm, ("legacy",))
        if force_plain:
            kind = "plain"
        if arm != "legacy":
            cmd += [kind, *map(str, settings)]
        env = environment(mode == "verify", out, args.copy)
        if args.view_trial and arm != "legacy":
            env["PALLADION_VIEW_TRIAL"] = arm
        print(path.name, flush=True)
        with path.with_suffix(".log").open("x") as log:
            subprocess.run(cmd, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=720, check=True)
        row = json.loads(path.read_text())
        if args.view_trial and arm != "legacy" and row.get("view_trial") != arm:
            raise ValueError(f"{path.name}: expected view_trial {arm}, got {row.get('view_trial')!r}")
        if args.view_trial and mode == "verify" and not row.get("hash"):
            raise ValueError(f"{path.name}: missing full validation hash")
        if arm != "legacy" and [row["workers"], row["slots"], row["queue_ms"]] != settings:
            raise ValueError(f"{path.name}: ran with other settings")
        if (row["arm"], "passes" if "node_ns" in row else row["mode"], row["width"], row["height"], row["count"]) != (kind, mode, width, height, COUNT):
            raise ValueError(f"{path.name}: wrong sample identity")
        return row

    def reference(arm, width, height, steps, *, force_plain=False):
        with DeviceMemory() as memory:
            row = launch(arm, "verify", width, height, steps, force_plain=force_plain)
        return dict(row, device_peak_bytes=memory.bytes())

    report = {"first": FIRST, "count": COUNT, "cpus": os.cpu_count(), "copied": args.copy, "cases": {}}

    def save():  # after every case: a later one that fails leaves the earlier ones readable
        (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n")

    for (height, steps), loops in cases.items():
        width = SIZES[height][0]
        arms = list(loops) if args.view_trial else ["legacy", *loops]
        if args.with_legacy:
            arms.append("legacy")
        schedule = orders(arms, args.blocks)
        # With --regions, plain is a pixel check, not a throughput arm. Skip it at 4K and eight steps:
        # its eight kept views want one allocation larger than a card may give.
        plain = args.regions and (height, steps) != (2160, 8)
        refs = {arm: reference(arm, width, height, steps) for arm in arms}
        if plain:
            if args.view_trial:
                # Each diagnostic pass has its own plain reference at the production pool, window and queue.
                refs.update({f"plain-{arm}": reference(arm, width, height, steps, force_plain=True) for arm in loops})
            else:
                refs["plain"] = reference("plain", width, height, steps)
        check_references(refs)
        check_recycling(refs, steps)
        info = {arm: {k: v for k, v in r.items() if k != "delivered_ns"} for arm, r in refs.items()}
        print(json.dumps(info), flush=True)
        report["cases"][f"{height}p-{steps}step"] = data = {"order": schedule, "references": info}
        if args.verify_only:
            save()
            continue

        def sample(arm, mode, index):
            with Clocks() as clocks:
                row = launch(arm, mode, width, height, steps, index)
            match(refs[arm], row)
            result = dict(metrics(row, view_trial=args.view_trial), workers=row["workers"], slots=row["slots"],
                          retries=row["retries"],
                          cpu_by_thread=cpu_by_thread(row), clocks=clocks.over(row),
                          driver_allocations_per_frame=row["driver_allocations"] / COUNT,
                          driver_frees_per_frame=row["driver_frees"] / COUNT, driver_bytes=row["driver_bytes"])
            result.update({k: row[k] for k in ("units", "live_frames", "frame_bytes_at_submission",
                                              "store_bytes_at_submission", "queue_ms", "gpu_gap_ns", "frame_gpu_ns",
                                              "estimated_unit_ns", "frame_budget_bytes") if k in row})
            print(json.dumps(result), flush=True)
            return result

        data["blocks"] = [{arm: sample(arm, "rate", i) for arm in order} for i, order in enumerate(schedule)]
        data["paired"] = paired(data["blocks"], arms[0])
        if not args.view_trial:
            between = paired(data["blocks"], arms[1])  # and the loop's own arms against the first of them
            data["paired"].update({k: v for k, v in between.items() if not k.startswith("legacy")})
        print(json.dumps(data["paired"]), flush=True)
        data["profiles"] = {arm: sample(arm, "profile", 0) for arm in arms}
        data["pressure"] = {arm: pressure([b[arm] for b in data["blocks"]], data["profiles"][arm]) for arm in arms}
        print(json.dumps(data["pressure"]), flush=True)
        data["overview"] = [overview(arm, refs[arm], [b[arm] for b in data["blocks"]], data["profiles"][arm])
                            for arm in arms]
        if args.view_trial:
            for line in data["overview"]:
                samples = [b[line["arm"]] for b in data["blocks"]]
                line["first ms"] = median(s["first_ms"] for s in samples)
                line["steady fps"] = median(s["steady_fps"] for s in samples)
        save()
        # Once more with the graph's timestamps around each node: in program order, which a recycled view refuses.
        # Today's renderer names its own passes; `step3d` there contains the ones after it.
        if args.view_trial:
            data["nodes"], data["node_clocks"] = {}, {}
            for arm in arms:
                if arm != "legacy" and args.regions and not plain:
                    continue  # stored 4K × 8 exceeds the device limit
                stored = plain and arm != "legacy"
                with Clocks() as clocks:
                    row = launch(arm, "passes", width, height, steps, force_plain=stored)
                match(refs[f"plain-{arm}" if stored else arm], row)
                data["nodes"][arm] = nodes(row)
                data["node_clocks"][arm] = clocks.over(row)
        else:
            data["nodes"] = {arm: nodes(launch(arm, "passes", width, height, steps))
                             for arm in ["legacy", *(["plain"] if plain or not args.regions else [])]}
        for arm, by_node in data["nodes"].items():
            print(f"{arm}, GPU ms by node (median frame): " +
                  ", ".join(f"{name} {ms:.3f}" for name, ms in by_node.items()), flush=True)
        print(f"{height}p, {steps} step{'s' * (steps > 1)}\n{table(data['overview'])}", flush=True)
        save()


if __name__ == "__main__":
    main()
