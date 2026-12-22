"""Whole 2D videos, from starting Python to a closed, encoded file. See video.md."""
import argparse
from contextlib import contextmanager
import json
import os
from pathlib import Path
import re
from statistics import mean, median
import subprocess
import sys
import tempfile
import threading
import time

import rate
import stacks
import video

ROOT = rate.ROOT
sys.path.insert(0, str(ROOT / "perf/c11"))
import delivery  # noqa: E402
import executor  # noqa: E402
import revision  # noqa: E402
import stages  # noqa: E402
import suite  # noqa: E402

# The master presets are what ships. `preview` is what the raw rows draw.
ROWS = {1080: ("master-1080p", "preview"), 2160: ("master-4k",)}
SAME = ("device", "preset", "preset_key", "extent", "rate", "package_hash", "render_epoch", "decoded_sha256",
        "timeline", "sink", "drawn", "delivered")


def identity(got, frames):
    """What a file is, once it is shown to be whole and drawn without the frame cache."""
    drawn = got["sources"].get("rendered", 0)
    if got["committed"] != frames or revision._policy(got) != "off" or drawn != got["key_runs"]:
        raise ValueError("incomplete file, or not one draw per run of equal frames")
    return {k: v for k, v in dict(got, drawn=drawn, delivered=frames).items() if k in SAME}


def match(reference, got):
    for key in SAME:
        if reference[key] != got[key]:
            raise ValueError(f"file changed {key}")


def engine_load(samples, start, end):
    """Mean of nvidia-smi's utilisation inside the encode job. Each reading looks back up to a second."""
    inside = [s for s in samples if start <= s[0] <= end]
    if len(inside) < 5:
        return None
    return dict(samples=len(inside), gpu_percent=mean(s[1] for s in inside), encoder_percent=mean(s[2] for s in inside))


@contextmanager
def engine_samples(enabled):
    samples = []
    if not enabled:
        yield samples
        return
    proc = subprocess.Popen(["nvidia-smi", "--query-gpu=utilization.gpu,utilization.encoder",
                             "--format=csv,noheader,nounits", "-lms", "100"], stdout=subprocess.PIPE, text=True)

    def read():
        for line in proc.stdout:
            gpu, encoder = line.split(",")
            samples.append((time.monotonic(), int(gpu), int(encoder)))

    reader = threading.Thread(target=read)
    reader.start()
    try:
        yield samples
    finally:
        proc.terminate()
        proc.wait(timeout=10)
        reader.join(timeout=10)


def daemon_cpu(runtime):
    """The private daemon's whole life so far: total CPU, and each live thread's time on and queued for one."""
    log, = runtime.glob("palladiond-*.sock.log")
    pid, = re.findall(r"palladiond\[(\d+)\]: serving build ", log.read_text(errors="replace"))
    proc = Path("/proc") / pid
    fields = (proc / "stat").read_text().rpartition(")")[2].split()
    total = (int(fields[11]) + int(fields[12])) * 1_000_000_000 // os.sysconf("SC_CLK_TCK")
    threads = {}
    for task in (proc / "task").iterdir():
        try:
            name = (task / "comm").read_text().strip()
            ran, queued, _ = map(int, (task / "schedstat").read_text().split())
        except (FileNotFoundError, ProcessLookupError):
            continue  # ended meanwhile; still in the total
        seen = threads.setdefault(name, dict(count=0, ran_ns=0, queued_ns=0))
        seen["count"] += 1
        seen["ran_ns"] += ran
        seen["queued_ns"] += queued
    return total, threads


def environment(validate):
    env = {k: v for k, v in os.environ.items() if not k.startswith(("VK_", "MTL_", "PALLADION_GPU_"))}
    if validate:
        env.update({k: os.environ[k] for k in ("VK_LAYER_PATH", "VK_ADD_LAYER_PATH") if k in os.environ},
                   PALLADION_GPU_VALIDATION="1")
    else:
        env["VK_LOADER_LAYERS_DISABLE"] = "~implicit~"
    return env


def take(shot, preset, size, folder, *, validate=False, profile=False, extra=None):
    """One file from a cold start: a new daemon, an empty cache directory, and the frame cache off."""
    folder.mkdir()
    with tempfile.TemporaryDirectory(prefix="movie-", dir="/tmp") as tmp:
        runtime = Path(tmp) / "rt"
        runtime.mkdir(mode=0o700)
        env = dict(environment(validate), PALLADION_RUNTIME_DIR=str(runtime), PALLADION_CACHE_DIR=str(Path(tmp) / "cache"),
                   PALLADION_DAEMON=str(suite.BIN / "palladiond"), PALLADION_DAEMON_IDLE_EXIT="0", **(extra or {}))
        script = suite.stage(shot, Path(tmp))
        cmd = [sys.executable, str(script), "--encode", "--preset", preset, "--sink", "hardware",
               "--size", f"{size[0]}x{size[1]}", "--no-cache", "--out", str(folder / "file")]
        try:
            with engine_samples(profile) as samples, (folder / "client.log").open("x") as log:
                before = os.times()
                start = time.monotonic_ns()
                proc = subprocess.run(cmd, cwd=ROOT, env=env, stdout=log, stderr=log, timeout=120 if extra else 1800)
                end = time.monotonic_ns()
                after = os.times()
                if proc.returncode:
                    raise RuntimeError(f"scene failed, see {folder / 'client.log'}")
            cpu, threads = daemon_cpu(runtime)
        finally:
            logs = list(runtime.glob("palladiond-*.sock.log"))
            executor.stop_private(suite.BIN / "palladion", env)
            if len(logs) == 1:
                (folder / "daemon.log").write_bytes(logs[0].read_bytes())
    device = delivery.device((folder / "daemon.log").read_text(), first_log=(folder / "client.log").read_text())
    if device["validation"] is not validate:
        raise ValueError("wrong validation state")
    if validate:
        return {}
    receipt = stages.capture(json.loads((folder / "file/report.json").read_text()))
    split = stages.summarize([(receipt, end - start)])
    # Client CPU: the scene process alone. The daemon is detached from it.
    client = after.children_user + after.children_system - before.children_user - before.children_system
    result = dict(elapsed_ns=end - start, encode_job_ns=receipt["jobs_ns"]["encode"], stages=split,
                  daemon_cpu_ns=cpu, client_cpu_ns=round(client * 1e9), threads=threads)
    if extra:
        result.update(start_ns=start, end_ns=end)
    if profile:
        encode = receipt["calls_ns"]["encode"]
        result["engines"] = engine_load(samples, (end - encode) / 1e9, end / 1e9)
    return result


def spread(values):
    return dict(median=median(values), low=min(values), high=max(values))


def summary(takes, ref):
    n, drawn = ref["delivered"], ref["drawn"]
    return dict(delivered=n, drawn=drawn,
                seconds=spread([t["elapsed_ns"] / 1e9 for t in takes]),
                fps=spread([n * 1e9 / t["elapsed_ns"] for t in takes]),
                encode_job_fps=spread([n * 1e9 / t["encode_job_ns"] for t in takes]),
                daemon_cpu_ms_per_drawn_frame=spread([t["daemon_cpu_ns"] / drawn / 1e6 for t in takes]),
                client_cpu_seconds=spread([t["client_cpu_ns"] / 1e9 for t in takes]))


def client_startup(repeats=5):
    """Python's share of the time before a scene's own code runs. Each line includes the ones above it,
    except the last: the same as the one before with numpy's thread pool off."""
    result = {}
    everything = "import palladion, palladion.runner"
    for name, code, extra in (("python", "pass", {}), ("numpy", "import numpy", {}), ("palladion", "import palladion", {}),
                              ("palladion.runner", everything, {}),
                              ("palladion.runner, one BLAS thread", everything, {"OPENBLAS_NUM_THREADS": "1"})):
        times = []
        for _ in range(repeats):
            began = time.monotonic_ns()
            subprocess.run([sys.executable, "-c", code], cwd=ROOT, env=dict(os.environ, **extra), check=True)
            times.append((time.monotonic_ns() - began) / 1e6)
        result[name] = median(times)
    return result


def sample_stacks(shots, out):
    """Untimed: where the daemon's and the scene process's threads are, on each video's shipped 1080p row."""
    library = out / "stacks.so"
    subprocess.run(["cc", "-O2", "-shared", "-fPIC", "-o", library, Path(__file__).with_name("stacks.c"), "-lpthread"],
                   check=True)
    report = dict(client_startup_ms=client_startup(), videos={})
    programs = ("palladiond", Path(sys.executable).resolve().name)
    # Every video is made and its numbers are saved before any is analysed: the samples are what cannot be repeated.
    for name, shot in shots.items():
        folder = out / f"1080-{name}-stacks"
        extra = dict(LD_PRELOAD=str(library), PLD_STACKS_OUT=str(out / name), PLD_STACKS_EXE=",".join(programs))
        result = take(shot, "master-1080p", (1920, 1080), folder, extra=extra)
        (folder / "take.json").write_text(json.dumps(result) + "\n")
        print(name, f"{result['elapsed_ns'] / 1e9:.2f} s", flush=True)
    for name, shot in shots.items():
        folder = out / f"1080-{name}-stacks"
        got = identity(delivery.verify(folder / "file"), shot["frames"])
        (folder / "file/scene.mp4").unlink()
        result = json.loads((folder / "take.json").read_text())
        report["videos"][name] = row = dict(drawn=got["drawn"], delivered=got["delivered"], take=result)
        try:
            row.update(stacks.analyse(out, name, got["drawn"], result, programs))
            print(name)
            print(stacks.table(row), flush=True)
        except Exception as error:  # the samples are kept: they can be read again elsewhere
            row["failed"] = repr(error)
            print(name, "not analysed:", row["failed"], flush=True)
        (out / "stacks.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report["client_startup_ms"]))
    if any("failed" in row for row in report["videos"].values()):
        sys.exit("some videos were not analysed; their samples are in the output folder")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="fresh directory for the complete result set")
    parser.add_argument("--shots", nargs="+", default=list(video.SHOTS))
    parser.add_argument("--height", type=int, choices=ROWS, action="append", help="default: both")
    parser.add_argument("--blocks", type=int, default=6)
    parser.add_argument("--verify-only", action="store_true", help="validated files only, no timing")
    parser.add_argument("--stacks", action="store_true", help="only sample where threads are; untimed")
    args = parser.parse_args()
    if args.blocks < 1:
        parser.error("need a block")
    out = args.output.resolve()
    out.mkdir()
    data = suite.catalog(args.shots)
    if data["gaps"]:
        raise ValueError(f"missing shots: {data['gaps']}")
    shots = {s["name"]: s for s in data["shots"]}
    if args.stacks:
        sample_stacks(shots, out)
        return
    report, decodes, began = {"sizes": {}}, {}, time.monotonic()

    def say(*what):
        print(*what, f"{time.monotonic() - began:.0f} s", flush=True)

    def check(folder, shot):
        """Decode outside every clock, then drop the video: only its digests are kept."""
        got = identity(delivery.verify(folder / "file", decodes=decodes), shots[shot]["frames"])
        for path in (folder / "file").glob("scene.mp4"):
            path.unlink()
        return got

    for height in args.height or ROWS:
        size, presets = (height * 16 // 9, height), ROWS[height]
        refs = {}
        for shot in shots:
            for preset in presets:
                folder = out / f"{height}-{shot}-{preset}-verify"
                take(shots[shot], preset, size, folder, validate=True)
                refs[shot, preset] = check(folder, shot)
                say(height, shot, preset, "verified")
        if args.verify_only:
            continue
        kept = {key: [] for key in refs}
        profiles = {}

        def measure(shot, preset, label, **mode):
            folder = out / f"{height}-{shot}-{preset}-{label}"
            result = take(shots[shot], preset, size, folder, **mode)
            (folder / "take.json").write_text(json.dumps(result) + "\n")
            return folder, result

        for shot, preset in refs:
            folder, profiles[shot, preset] = measure(shot, preset, "profile", profile=True)
            match(refs[shot, preset], check(folder, shot))
        say(height, "profiles done")
        for i, block in enumerate(video.schedule(list(shots), list(presets), args.blocks)):
            for shot, preset in block:
                kept[shot, preset].append(measure(shot, preset, str(i)))
            say(height, "block", i, "done")
        rows = report["sizes"][height] = {}
        for (shot, preset), takes in kept.items():
            for folder, _ in takes:
                match(refs[shot, preset], check(folder, shot))
            result = dict(summary([t for _, t in takes], refs[shot, preset]), samples=[t for _, t in takes],
                          profile=profiles[shot, preset])
            result["profile_to_timed"] = profiles[shot, preset]["elapsed_ns"] / 1e9 / result["seconds"]["median"]
            rows.setdefault(shot, {})[preset] = result
            print(height, shot, preset, json.dumps({k: v for k, v in result.items() if k not in ("samples", "profile")}))
        (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n")
        say(height, "files checked")


if __name__ == "__main__":
    main()
