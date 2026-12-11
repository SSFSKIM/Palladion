#!/usr/bin/env python3
"""K independent production pipelines at once: K palladiond daemons (each its own PALLADION_RUNTIME_DIR),
each given a disjoint contiguous share of the scene's frames, all started together. A lower bound on what
parallel frame production (render) or parallel chunk encoding (encode) through today's code reaches.

    kproc.py --cli build/release/bin/palladion --package scene.pldn --preset master-4k --mode encode \
             --k 1,2,4,8 [--frames 0-599] [--repeat-frame N] [--out DIR] [--pin] [--sink hardware]

--repeat-frame N: every job encodes frame N again and again (the frames list repeats one index), so the
renderer runs once and the encoder's rate through the real hand-off is what is timed.
--pin (Linux): each daemon is started under taskset on cores/K CPUs (its strip pool still sizes itself
from the machine's core count; this partitions the cores, it does not resize the pool).
One JSON line per K: frames, wall seconds, aggregate fps, per-job seconds. The script stops only the
daemons it started (by their own runtime directories) and removes only its own directories.
"""
import argparse, json, os, shutil, subprocess, sys, tempfile, time


def run(cmd, env, **kw):
    return subprocess.run(cmd, env=env, capture_output=True, text=True, **kw)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cli", required=True)
    ap.add_argument("--package", required=True)
    ap.add_argument("--preset", default="master-1080p")
    ap.add_argument("--mode", choices=["render", "encode"], default="encode")
    ap.add_argument("--sink", default="hardware")
    ap.add_argument("--k", default="1,2,4")
    ap.add_argument("--frames", help="first-last (inclusive); default all")
    ap.add_argument("--repeat-frame", type=int)
    ap.add_argument("--count", type=int, default=600, help="pictures per run with --repeat-frame")
    ap.add_argument("--times", type=int, default=1, help="repeat the frame range this many times (runs long enough to time)")
    ap.add_argument("--out", default=None)
    ap.add_argument("--pin", action="store_true")
    ap.add_argument("--discard", action="store_true", help="delete each K's outputs (and warm-up outputs) after it is timed")
    ap.add_argument("--tag", action="append", default=[])
    a = ap.parse_args()
    out = a.out or tempfile.mkdtemp(prefix="encceil-kproc-")
    os.makedirs(out, exist_ok=True)
    ncpu = os.cpu_count()
    if a.repeat_frame is not None:
        frames = [a.repeat_frame] * a.count
    else:
        f0, f1 = map(int, a.frames.split("-"))
        frames = list(range(f0, f1 + 1)) * a.times
    for k in map(int, a.k.split(",")):
        shares = [frames[i * len(frames) // k:(i + 1) * len(frames) // k] for i in range(k)]
        rts, envs = [], []
        for i in range(k):
            rt = tempfile.mkdtemp(prefix=f"pec{k}{i}-", dir="/tmp")  # short: socket paths are capped at 103 bytes
            os.chmod(rt, 0o700)
            env = dict(os.environ, PALLADION_RUNTIME_DIR=rt)
            rts.append(rt)
            envs.append(env)
        pre = []
        try:
            for i in range(k):  # warm each daemon: device, pipelines, package
                p = []
                if a.pin and sys.platform.startswith("linux"):
                    per = max(1, ncpu // k)
                    p = ["taskset", "-c", f"{i * per}-{i * per + per - 1}"]
                pre.append(p)
                w = run(p + [a.cli, a.mode, a.package, "--preset", a.preset, "--no-cache", "--frames", str(shares[i][0]),
                             "--out", os.path.join(out, f"warm{k}_{i}" + (".mp4" if a.mode == "encode" else ""))]
                        + (["--sink", a.sink] if a.mode == "encode" else []), envs[i])
                if w.returncode:
                    raise SystemExit(f"warm-up failed: {w.stderr}")
            procs, t0 = [], time.monotonic()
            for i in range(k):
                lst = ",".join(map(str, shares[i]))
                dst = os.path.join(out, f"k{k}_{i}" + (".mp4" if a.mode == "encode" else ""))
                cmd = pre[i] + [a.cli, a.mode, a.package, "--preset", a.preset, "--no-cache", "--frames", lst, "--out", dst]
                if a.mode == "encode":
                    cmd += ["--sink", a.sink]
                procs.append((subprocess.Popen(cmd, env=envs[i], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True), time.monotonic()))
            ends, errs = [], []
            for p, _ in procs:
                _, err = p.communicate()
                ends.append(time.monotonic() - t0)
                if p.returncode:
                    errs.append(err[-400:])
            wall = max(ends)
            row = {"mode": a.mode, "preset": a.preset, "k": k, "frames": len(frames), "wall_s": round(wall, 3),
                   "fps": round(len(frames) / wall, 1), "job_s": [round(e, 3) for e in ends], "pinned": bool(pre[0]),
                   "repeat_frame": a.repeat_frame, "errors": errs}
            for t in a.tag:
                kk, v = t.split("=", 1)
                row[kk] = v
            print(json.dumps(row), flush=True)
        finally:
            if a.discard:
                for i in range(k):
                    for nm in (f"k{k}_{i}", f"warm{k}_{i}"):
                        for ext in ("", ".mp4", ".mp4.json", ".json"):
                            pth = os.path.join(out, nm + ext)
                            if os.path.isdir(pth):
                                shutil.rmtree(pth, ignore_errors=True)
                            elif os.path.exists(pth):
                                os.remove(pth)
            for i in range(k):
                run([a.cli, "daemon", "stop"], envs[i])
                shutil.rmtree(rts[i], ignore_errors=True)


if __name__ == "__main__":
    main()
