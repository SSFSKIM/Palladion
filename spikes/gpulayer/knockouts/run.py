#!/usr/bin/env python3
"""Spike B's knock-out runs of the encode job (spikes/gpulayer/notes/knockouts.md).

    python3 spikes/gpulayer/knockouts/run.py SCENE [--preset NAME] [--size WxH]
        [--rows baseline,null,nodispatch,replay] [--runs N] [--warm-frames K] [--frames LIST]
        [--replay-frame F|first|mid] [--stages ROWS] [--rebuild] [--out DIR]

Run on a GPU host (the mini, the L4) inside tools/env, from a checkout of branch
spike/gpu-layer-ko whose build/release holds `palladion` and `palladiond`
(`cmake --build --preset release --target palladion palladiond`). SCENE is a directory of
examples/. Its package is built once per host into OUT/pkg/SCENE/ by its own script, through a
daemon of its own that is stopped by pid afterwards.

Each row runs in a daemon of its own, started for it with its own PALLADION_RUNTIME_DIR (under
.ko/ in the checkout: the socket's path must stay short) and the row's PALLADION_SPIKE_KO, which
the daemon reads once as it starts; the daemon is stopped by its pid when the row ends. A row is
one warm-up encode of K frames spread over the scene (pipelines, pools and surfaces made), then N
measured encodes of the whole scene (or --frames) through the hardware sink, with the frame cache
on and pointed at an empty directory (every lookup misses, nothing is written):

    baseline    today's code, the real encoder
    null        the render ceiling: the encoder gets nothing (PALLADION_SPIKE_KO=null)
    nodispatch  the CPU ceiling: no dispatch or draw reaches the GPU, the encoder gets nothing
    replay      the GPU ceiling: the job's first frame rendered, then re-recorded for every later
                frame with no CPU frame work; the encoder gets nothing
    nodispatch1 (optional) nodispatch with the strip build on the job's thread alone
                (PALLADION_SPIKE_WORKERS=1): one frame's CPU on one core

The replay row's job lists the replayed frame first and every other frame after it, so it has
the scene's frame count; --replay-frame picks it (default: the scene's middle frame; `first` is
frame 0). Stage clocks (PALLADION_SPIKE_STAGES=1) run in the rows --stages names (default:
nodispatch); they cost a few microseconds a frame.

Prints one JSON line per row (and appends it to OUT/rows.jsonl): frames per second (median of
the measured runs, with each run's), the process's CPU per frame (getrusage over the frame loop,
every thread of the daemon), and with stage clocks each stage's CPU and wall milliseconds per
frame (`pool`: the strip builder's worker threads). Exit 0 when every row ran.
"""

from __future__ import annotations

import argparse
import json
import os
import platform
import re
import signal
import statistics
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
BIN = ROOT / "build" / "release" / "bin"
# Row: (PALLADION_SPIKE_KO, PALLADION_SPIKE_WORKERS or None for the preset's strip threads).
ROWS = {"baseline": ("none", None), "null": ("null", None), "nodispatch": ("nodispatch", None),
        "replay": ("replay", None), "nodispatch1": ("nodispatch", "1")}
SOCKET_LIMIT = 104 if sys.platform == "darwin" else 107


def log(msg: str) -> None:
    print(f"[ko] {msg}", file=sys.stderr, flush=True)


def runtime_dir(name: str) -> Path:
    d = ROOT / ".ko" / name
    if len(str(d)) + len("/palladiond-") + 32 + len(".sock") > SOCKET_LIMIT:
        raise SystemExit(f"{d}: too long for a socket path under it")
    d.mkdir(parents=True, exist_ok=True)
    os.chmod(d, 0o700)
    os.chmod(d.parent, 0o700)
    return d


def cli(env: dict[str, str], *args: str, timeout: float = 3600) -> subprocess.CompletedProcess:
    return subprocess.run([str(BIN / "palladion"), *args], cwd="/", env=env, capture_output=True, text=True,
                          timeout=timeout)


def daemon_pid(env: dict[str, str]) -> int | None:
    m = re.search(r"^running: palladiond pid (\d+)", cli(env, "daemon", "status", timeout=60).stdout, re.M)
    return int(m.group(1)) if m else None


def alive(pid: int) -> bool:
    try:
        os.kill(pid, 0)
        return True
    except ProcessLookupError:
        return False


def stop(pid: int) -> None:
    """Ends the daemon this script started, by its pid only."""
    if not alive(pid):
        return
    os.kill(pid, signal.SIGTERM)
    for _ in range(100):
        if not alive(pid):
            return
        time.sleep(0.1)
    os.kill(pid, signal.SIGKILL)


def base_env(rt: Path) -> dict[str, str]:
    env = dict(os.environ)
    for k in ("PALLADION_SPIKE_KO", "PALLADION_SPIKE_STAGES", "PALLADION_SPIKE_STATS", "PALLADION_SPIKE_WORKERS",
              "MTL_DEBUG_LAYER",
              "MTL_SHADER_VALIDATION", "PALLADION_GPU_VALIDATION"):
        env.pop(k, None)
    env["PALLADION_RUNTIME_DIR"] = str(rt)
    env["PALLADION_DAEMON"] = str(BIN / "palladiond")
    env["PALLADION_DAEMON_IDLE_EXIT"] = "900"  # a daemon this script failed to stop ends itself
    return env


def build_package(scene: str, out: Path, rebuild: bool) -> tuple[Path, int]:
    """The scene's package and frame count, built by its script into out/pkg/<scene>/."""
    d = out / "pkg" / scene
    pkg, report = d / "scene.pldn", d / "report.json"
    if rebuild or not pkg.is_file() or not report.is_file():
        rt = runtime_dir("build")
        env = base_env(rt)
        env["PALLADION_CACHE_DIR"] = str(out / "cache" / "build")
        before = daemon_pid(env)
        if before:
            stop(before)  # this checkout's own runtime directory: a leftover of an earlier run
        log(f"building {scene}'s package")
        r = subprocess.run([sys.executable, str(ROOT / "examples" / scene / "scene.py"), "--build", "--out", str(d)],
                           cwd=str(ROOT), env=env, capture_output=True, text=True, timeout=1800)
        pid = daemon_pid(env)
        if pid:
            stop(pid)
        if r.returncode != 0 or not pkg.is_file():
            raise SystemExit(f"building {scene} failed ({r.returncode}):\n{r.stdout[-2000:]}\n{r.stderr[-2000:]}")
    frames = next(j["frames"] for j in json.loads(report.read_text())["jobs"] if j["job"] == "build")
    return pkg, int(frames)


def ranges(frames: list[int]) -> str:
    """A --frames LIST for these frames, in this order."""
    parts, i = [], 0
    while i < len(frames):
        j = i
        while j + 1 < len(frames) and frames[j + 1] == frames[j] + 1:
            j += 1
        parts.append(str(frames[i]) if i == j else f"{frames[i]}-{frames[j]}")
        i = j + 1
    return ",".join(parts)


def spread(n: int, k: int) -> list[int]:
    if k >= n:
        return list(range(n))
    return sorted({round(i * (n - 1) / (k - 1)) for i in range(k)}) if k > 1 else [0]


def last_stats(path: Path, count: int) -> list[dict]:
    lines = [json.loads(x) for x in path.read_text().splitlines() if x.strip()] if path.is_file() else []
    return lines[-count:]


def row_line(stats: list[dict], meta: dict) -> dict:
    fps = [s["frames"] / s["loop_s"] for s in stats]
    med = sorted(range(len(stats)), key=lambda i: fps[i])[len(stats) // 2]
    s = stats[med]
    n = s["frames"]
    cpu = s["cpu_user_s"] + s["cpu_sys_s"]
    out = {**meta, "ko": s["ko"], "device": s["device"], "size": [s["width"], s["height"]], "frames": n,
           "rendered": s["rendered"], "reused": s["reused"], "cached": s["cached"], "first_frame": s["first_frame"],
           "fps": round(statistics.median(fps), 2), "runs_fps": [round(x, 2) for x in fps],
           "ms_per_frame": round(1000 * s["loop_s"] / n, 4),
           "proc_cpu_ms_per_frame": round(1000 * cpu / n, 4), "proc_user_ms_per_frame": round(1000 * s["cpu_user_s"] / n, 4),
           "proc_sys_ms_per_frame": round(1000 * s["cpu_sys_s"] / n, 4),
           "cores_busy": round(cpu / s["loop_s"], 3), "children_cpu_ms_per_frame": round(1000 * s["children_cpu_s"] / n, 4),
           "loop_s": s["loop_s"], "job_s": s["job_s"], "sink_frames": s["sink_frames"],
           "bitstream_bytes": s["bitstream_bytes"], "backend_errors": s["backend_errors"], "stages_on": s["stages_on"]}
    if s["stages_on"]:
        st = s["stage"]
        out["stage_ms_per_frame"] = {k: {"cpu": round(v["cpu_ms"] / n, 4), "wall": round(v["wall_ms"] / n, 4), "n": v["n"]}
                                     for k, v in st.items() if v["n"]}
        timed = sum(v["cpu_ms"] for v in st.values())
        out["stage_cpu_ms_per_frame"] = round(timed / n, 4)
        # Everything the stages do not hold: the device's and the encoder's own threads, the socket
        # loop, and the job thread's untimed work between stages.
        out["unstaged_cpu_ms_per_frame"] = round((1000 * cpu - timed) / n, 4)
    return out


def host_meta() -> dict:
    meta = {"host_os": platform.system(), "load_before": [round(x, 2) for x in os.getloadavg()]}
    boot = Path("/proc/sys/kernel/random/boot_id")
    if boot.is_file():
        meta["uptime_token"] = boot.read_text().strip()
    commit = ROOT / ".pld-sync-commit"
    if commit.is_file():
        meta["commit"] = commit.read_text().strip()
    else:
        r = subprocess.run(["git", "rev-parse", "--short=12", "HEAD"], cwd=str(ROOT), capture_output=True, text=True)
        meta["commit"] = r.stdout.strip() or "unknown"
    return meta


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("scene")
    p.add_argument("--preset", default="master-1080p")
    p.add_argument("--size", default="", help="WxH, replacing the preset's")
    p.add_argument("--rows", default="baseline,null,nodispatch,replay")
    p.add_argument("--runs", type=int, default=1, help="measured encodes per row (the median's figures are printed)")
    p.add_argument("--warm-frames", type=int, default=48, help="frames of the warm-up encode, spread over the scene")
    p.add_argument("--frames", default="", help="the measured jobs' frames (default: every frame)")
    p.add_argument("--replay-frame", default="mid", help="the replay row's frame: an index, first or mid")
    p.add_argument("--stages", default="nodispatch", help="rows run with stage clocks (comma list, or all, or none)")
    p.add_argument("--rebuild", action="store_true", help="build the package again")
    p.add_argument("--check-replay", action="store_true",
                   help="instead of the rows: the replay row's frames through the nv12 sink, each bit-identical to "
                        "the replayed frame rendered by today's code")
    p.add_argument("--out", default=str(ROOT / "spikes" / "gpulayer" / "knockouts" / "out"))
    a = p.parse_args()
    rows = [r for r in a.rows.split(",") if r]
    for r in rows:
        if r not in ROWS:
            raise SystemExit(f"--rows: {r} is not one of {', '.join(ROWS)}")
    staged = set(ROWS) if a.stages == "all" else set() if a.stages == "none" else set(a.stages.split(","))
    for exe in ("palladion", "palladiond"):
        if not (BIN / exe).is_file():
            raise SystemExit(f"{BIN / exe} is missing: cmake --build --preset release --target palladion palladiond")
    out = Path(a.out).resolve()
    (out / "stats").mkdir(parents=True, exist_ok=True)
    pkg, n = build_package(a.scene, out, a.rebuild)
    measured = [int(x) for x in ranges_expand(a.frames)] if a.frames else list(range(n))
    f = 0 if a.replay_frame == "first" else measured[len(measured) // 2] if a.replay_frame == "mid" else int(a.replay_frame)
    if not 0 <= f < n:
        raise SystemExit(f"--replay-frame {f} is outside the scene's {n} frames")
    if a.check_replay:
        return check_replay(pkg, f, ["--preset", a.preset] + (["--size", a.size] if a.size else []), out)
    tag = f"{a.scene}.{a.preset}{'.' + a.size if a.size else ''}.{time.strftime('%Y%m%dT%H%M%S')}"
    common = ["--preset", a.preset] + (["--size", a.size] if a.size else [])
    failed = False
    for row in rows:
        rt = runtime_dir(row)
        env = base_env(rt)
        env["PALLADION_SPIKE_KO"] = ROWS[row][0]
        if ROWS[row][1]:
            env["PALLADION_SPIKE_WORKERS"] = ROWS[row][1]
        env["PALLADION_SPIKE_STAGES"] = "1" if row in staged else "0"
        stats_file = out / "stats" / f"{tag}.{row}.jsonl"
        env["PALLADION_SPIKE_STATS"] = str(stats_file)
        cache = out / "cache" / row  # empty: every lookup misses, and an encode writes none
        cache.mkdir(parents=True, exist_ok=True)
        env["PALLADION_CACHE_DIR"] = str(cache)
        leftover = daemon_pid(env)
        if leftover:
            stop(leftover)  # this checkout's own runtime directory: a leftover of an earlier run
        started = cli(env, "daemon", "start", timeout=120)
        m = re.search(r"palladiond pid (\d+)", started.stdout)
        if started.returncode != 0 or not m:
            log(f"{row}: the daemon did not start: {started.stdout}{started.stderr}")
            failed = True
            continue
        pid = int(m.group(1))
        stream = out / f"{tag}.{row}.mp4"
        row_start = time.monotonic()
        try:
            order = [f] + [x for x in measured if x != f] if row == "replay" else measured
            warm = spread(n, a.warm_frames)
            if row == "replay":
                warm = [f] + [x for x in warm if x != f]
            meta = {"scene": a.scene, "preset": a.preset, "row": row, **host_meta(), "daemon_pid": pid}
            jobs = [("warm", warm)] + [("run", order)] * a.runs
            for i, (kind, frames) in enumerate(jobs):
                r = cli(env, "encode", str(pkg), *common, "--out", str(stream), "--frames", ranges(frames))
                if r.returncode != 0:
                    raise RuntimeError(f"{kind} encode failed ({r.returncode}): {r.stdout[-1500:]} {r.stderr[-1500:]}")
                log(f"{row} {kind} {i}: {r.stdout.strip()[:160]}")
            stats = last_stats(stats_file, a.runs)
            if len(stats) != a.runs:
                raise RuntimeError(f"{stats_file} holds {len(stats)} of the {a.runs} measured runs' lines")
            meta["load_after"] = [round(x, 2) for x in os.getloadavg()]
            meta["daemon_says"] = next((ln.split(": ", 1)[-1] for lg in rt.glob("*.log")
                                        for ln in lg.read_text(errors="replace").splitlines()
                                        if f"[{pid}]: spike knock-out" in ln), "")
            line = row_line(stats, meta)
            line["row_wall_s"] = round(time.monotonic() - row_start, 1)  # daemon start to the last run
            print(json.dumps(line), flush=True)
            with open(out / "rows.jsonl", "a") as fh:
                fh.write(json.dumps(line) + "\n")
        except (RuntimeError, subprocess.TimeoutExpired) as e:
            log(f"{row}: {e}")
            failed = True
        finally:
            stop(pid)
            for x in (stream, Path(str(stream) + ".json")):
                x.unlink(missing_ok=True)
    return 1 if failed else 0


def check_replay(pkg: Path, f: int, common: list[str], out: Path) -> int:
    """The replay row's pixels: frame f through today's code, and f followed by ten replays of it,
    each read back as the conversion's NV12 (the nv12 sink): every replay must equal f."""
    streams = {}
    for row, frames in (("baseline", str(f)), ("replay", f"{f},0-9")):
        rt = runtime_dir(f"check-{row}")
        env = base_env(rt)
        env["PALLADION_SPIKE_KO"] = ROWS[row][0]
        env["PALLADION_CACHE_DIR"] = str(out / "cache" / f"check-{row}")
        leftover = daemon_pid(env)
        if leftover:
            stop(leftover)
        started = cli(env, "daemon", "start", timeout=120)
        m = re.search(r"palladiond pid (\d+)", started.stdout)
        if not m:
            raise SystemExit(f"check {row}: the daemon did not start: {started.stdout}{started.stderr}")
        stream = out / f"check-{row}.nv12"
        try:
            r = cli(env, "encode", str(pkg), *common, "--sink", "nv12", "--no-cache", "--out", str(stream), "--frames", frames)
            if r.returncode != 0:
                raise SystemExit(f"check {row}: {r.stdout[-1500:]} {r.stderr[-1500:]}")
            streams[row] = stream.read_bytes()
        finally:
            stop(int(m.group(1)))
            for x in (stream, Path(str(stream) + ".json")):
                x.unlink(missing_ok=True)
    base, rep = streams["baseline"], streams["replay"]
    size = len(base)
    frames = [rep[i:i + size] for i in range(0, len(rep), size)]
    line = {"check": "replay", "frame": f, "frame_bytes": size, "replays": len(frames),
            "replays_equal_source": all(x == base for x in frames), "unequal": [i for i, x in enumerate(frames) if x != base]}
    print(json.dumps(line), flush=True)
    return 0 if line["replays_equal_source"] and len(rep) == 11 * size else 1


def ranges_expand(text: str) -> list[int]:
    out = []
    for part in text.split(","):
        a, _, b = part.partition("-")
        out.extend(range(int(a), int(b or a) + 1))
    return out


if __name__ == "__main__":
    sys.exit(main())
