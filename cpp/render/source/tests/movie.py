"""Whole 2D videos, from starting Python to a closed, encoded file. See video.md."""
import argparse
from contextlib import contextmanager
from datetime import datetime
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
    """Mean of nvidia-smi's utilisation inside the encode job. Each reading looks back up to a second. Nothing
    with more than one GPU, since nothing says which one renders."""
    inside = [s for s in samples if start <= s[0] <= end]
    if len(inside) < 5 or len({s[3] for s in samples}) != 1:
        return None
    return dict(samples=len(inside), gpu_percent=mean(s[1] for s in inside), encoder_percent=mean(s[2] for s in inside))


@contextmanager
def engine_samples(enabled):
    samples = []
    if not enabled:
        yield samples
        return
    proc = subprocess.Popen(["nvidia-smi", "--query-gpu=timestamp,utilization.gpu,utilization.encoder,index",
                             "--format=csv,noheader,nounits", "-lms", "100"], stdout=subprocess.PIPE, text=True)

    epoch = time.time() - time.monotonic()  # its timestamps are the wall clock's, and its lines may arrive late

    def read():
        for line in proc.stdout:
            try:
                stamp, gpu, encoder, index = (field.strip() for field in line.split(","))
                at = datetime.strptime(stamp, "%Y/%m/%d %H:%M:%S.%f").timestamp() - epoch
                samples.append((at, int(gpu), int(encoder), index))
            except ValueError:
                continue  # a cut line

    reader = threading.Thread(target=read)
    reader.start()
    try:
        yield samples
    finally:
        proc.terminate()
        proc.wait(timeout=10)
        reader.join(timeout=10)


def daemon_cpu(runtime):
    """The private daemon's whole life so far: total CPU, and its live threads' time on and queued for one, by name.
    `busiest_ran_ns` is one thread's: many share a name."""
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
        seen = threads.setdefault(name, dict(count=0, ran_ns=0, queued_ns=0, busiest_ran_ns=0))
        seen["count"] += 1
        seen["ran_ns"] += ran
        seen["busiest_ran_ns"] = max(seen["busiest_ran_ns"], ran)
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


def take(shot, preset, size, folder, *, validate=False, profile=False):
    """One file from a cold start: a new daemon, an empty cache directory, and the frame cache off."""
    folder.mkdir()
    with tempfile.TemporaryDirectory(prefix="movie-", dir="/tmp") as tmp:
        runtime = Path(tmp) / "rt"
        runtime.mkdir(mode=0o700)
        env = dict(environment(validate), PALLADION_RUNTIME_DIR=str(runtime), PALLADION_CACHE_DIR=str(Path(tmp) / "cache"),
                   PALLADION_DAEMON=str(suite.BIN / "palladiond"), PALLADION_DAEMON_IDLE_EXIT="0")
        script = suite.stage(shot, Path(tmp))
        cmd = [sys.executable, str(script), "--encode", "--preset", preset, "--sink", "hardware",
               "--size", f"{size[0]}x{size[1]}", "--no-cache", "--out", str(folder / "file")]
        try:
            with engine_samples(profile) as samples, (folder / "client.log").open("x") as log:
                before = os.times()
                start = time.monotonic_ns()
                proc = subprocess.run(cmd, cwd=ROOT, env=env, stdout=log, stderr=log, timeout=1800)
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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="fresh directory for the complete result set")
    parser.add_argument("--shots", nargs="+", default=list(video.SHOTS))
    parser.add_argument("--height", type=int, choices=ROWS, action="append", help="default: both")
    parser.add_argument("--blocks", type=int, default=6)
    parser.add_argument("--verify-only", action="store_true", help="validated files only, no timing")
    args = parser.parse_args()
    if args.blocks < 1:
        parser.error("need a block")
    out = args.output.resolve()
    out.mkdir()
    data = suite.catalog(args.shots)
    if data["gaps"]:
        raise ValueError(f"missing shots: {data['gaps']}")
    shots = {s["name"]: s for s in data["shots"]}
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
