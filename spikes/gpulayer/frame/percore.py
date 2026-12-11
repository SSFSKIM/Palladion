#!/usr/bin/env python3
"""percore.py: a worker per core against threading inside one frame, on heavy 2D frames (spike B; notes/harness.md,
"Per-core rows"). One definition of the rows, run two ways:

  percore.py identity --bin PGL_FRAMES --data DIR --out DIR [--inputs W-illus-flat:1,2,S-60k:1] [--builders prod,fast]
      untimed: per input and scale, production's frames (--path prod) and every row's frames (--delivery hash), which
      must be equal frame for frame. Exits 1 if any row differs or fails.
  percore.py list --bin PGL_FRAMES --data DIR --out DIR [same options]
      prints the rows (label, workers, strip threads, frames) and runs nothing.
  percore.py timed --bin PGL_FRAMES --data DIR --out DIR [--dry] [same options]
      every row twice, with the consumer on the GPU (--delivery none) and with the frame delivered to the CPU
      (--delivery copy), one JSON line per run into DIR/rows.jsonl. Run it only through percore_timed.sh (the lock,
      the load gate, the token). --dry: every row on two frames (proves the rows run; untimed).

The rows, per input, scale and strip builder (production's StripBuilder, `prod`; spike A's C0+ FastBuilder, `fast`,
when the binary has it), all with the fused output, the frame target in device memory (buffer on Linux; on the unified
mini, buffer-readback), direct uploads, root binding, completion by serial on one delivery thread, one frame per list
and two lists in flight per worker (frames in flight: 2 per worker; notes/harness.md says why):
  a       one worker, its strip pool at every core (today's threading inside one frame)
  b       a worker per core, each with a one-thread strip build
  cN      the sweep of b over N workers (powers of two below the core count; N = cores is b)
Frames per row: a 120; b and cN max(12, 8 N), the input's frames cycled (--count), so each worker builds about eight.
The steady rate (fps_steady) counts frames delivered between the 10th and 90th percentile of delivery times.
Inputs are named by their file stem; no path is printed.
"""
import argparse
import json
import os
import platform
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from identity import compare, run  # noqa: E402

DARWIN = platform.system() == "Darwin"
# Each worker's Stream ring holds three frames' uploads (two in flight, and the end of the ring a frame may skip):
# the largest frame's words and paints are 32.7 MB at 1080p and 65.4 MB at 4K on W-illus-flat (31.2 / 54.2 MB on
# S-60k), measured with pgl-frames --reuse-stats.
RING_MB = {1: 112, 2: 208}


def frame_count(data, name):
    with open(Path(data) / f"{name}.pdl", "rb") as f:
        head = f.read(24)
    if head[:4] != b"PDL1":
        raise SystemExit(f"percore.py: {name} is not PDL v1")
    return int.from_bytes(head[16:20], "little")


def mem_gb():
    if os.environ.get("PGL_MEM_GB"):
        return os.environ["PGL_MEM_GB"]
    if DARWIN:  # unified memory: a third of it (the mini failed a submission at ~12.7 GB of slots, notes/harness.md)
        return str(int(subprocess.run(["sysctl", "-n", "hw.memsize"], capture_output=True, text=True).stdout) // 3 // 2**30)
    return "14"  # the L4's 24 GB card


def sweep(cores):
    n, out = 1, []
    while n < cores:
        out.append(n)
        n *= 2
    return out + [cores]


def rows(args, builders):
    cores = args.cores or os.cpu_count()
    target = "buffer-readback" if DARWIN else "buffer"
    for name, scale in parse_inputs(args.inputs):
        pdl = str(Path(args.data) / f"{name}.pdl")
        frames = frame_count(args.data, name)
        for b in builders:
            base = ["--pdl", pdl, "--scale", str(scale), "--path", "layer", "--builder", b, "--fused", "--target", target,
                    "--upload", "direct", "--binding", "root", "--wait", "none", "--deliverers", "1", "--pack", "1",
                    "--depth", "2", "--ring-mb", str(RING_MB[scale]), "--mem-gb", mem_gb()]
            yield {"input": name, "scale": scale, "frames": frames, "builder": b, "row": "a", "threads": 1,
                   "pool": cores, "count": 120, "args": base + ["--threads", "1", "--pool", str(cores)]}
            for n in sweep(cores):
                yield {"input": name, "scale": scale, "frames": frames, "builder": b,
                       "row": "b" if n == cores else f"c{n}", "threads": n, "pool": 1, "count": max(12, 8 * n),
                       "args": base + ["--threads", str(n), "--pool", "1"]}


def parse_inputs(s):
    """'W-illus-flat:1,2,S-60k:1' -> [(W-illus-flat, 1), (W-illus-flat, 2), (S-60k, 1)]"""
    out, name = [], None
    for part in s.split(","):
        if ":" in part:
            name, part = part.split(":", 1)
        if name is None:
            raise SystemExit("percore.py: --inputs NAME:SCALE[,SCALE...][,NAME:SCALE...]")
        out.append((name, int(part)))
    return out


def has_fast(binary):
    p = subprocess.run([binary, "--pdl", "/nonexistent", "--builder", "fast", "--reuse-stats"], capture_output=True, text=True)
    return "no C0+ builder" not in p.stderr


def label(r, delivery=None):
    return f"{r['input']}@{r['scale']}.{r['builder']}.{r['row']}" + (f".{delivery}" if delivery else "")


def identity(args, builders):
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    cores = args.cores or os.cpu_count()
    results, refs, unfit = [], {}, []
    for r in rows(args, builders):
        key = (r["input"], r["scale"])
        if key not in refs:
            pdl = str(Path(args.data) / f"{r['input']}.pdl")
            j, h = run(args.bin, ["--pdl", pdl, "--scale", str(r["scale"]), "--path", "prod", "--pool", str(cores)],
                       out, f"ref-{r['input']}-{r['scale']}")
            refs[key] = h
            line = {"input": f"{r['input']}@{r['scale']}", "check": "reference", "frames": len(h),
                    "errors": j.get("errors"), "empty_overlay_frames": j.get("empty_overlay_frames"),
                    "backend": j.get("backend"), "error": j.get("error")}
            print(json.dumps(line), flush=True)
            if not h or j.get("error"):
                results.append(False)
        ref = refs[key]
        count = max(r["count"], r["frames"])  # every frame at least once, and the row's repeats
        j, h = run(args.bin, r["args"] + ["--count", str(count)], out, label(r))
        n, diff = compare(ref, h)
        ok = not j.get("error") and n == r["frames"] and not diff and j.get("errors") == 0 and j.get("repeat_mismatches") == 0
        results.append(ok)
        if "do not fit" in str(j.get("error")):
            unfit.append({"row": label(r), "error": j.get("error")})
        print(json.dumps({"input": f"{r['input']}@{r['scale']}", "check": "layer == reference", "row": label(r),
                          "threads": r["threads"], "pool": r["pool"], "builder": r["builder"], "frames_run": count,
                          "frames_compared": n, "differing": diff[:20], "errors": j.get("errors"),
                          "repeat_mismatches": j.get("repeat_mismatches"), "ring_waits": j.get("ring_waits"),
                          "frame_memory_gb": j.get("frame_memory_gb"), "stream_memory": j.get("stream_memory"),
                          "ok": ok, "error": j.get("error")}), flush=True)
    failed = results.count(False)
    print(json.dumps({"summary": "percore identity", "checks": len(results), "failed": failed,
                      "did_not_fit": [u["row"] for u in unfit]}), flush=True)
    # Said plainly: rows whose slots or Stream rings did not fit. Nothing falls back to another memory (that would
    # change what the timed row measures); the timed batch would fail the same rows.
    for u in unfit:
        print(f"DID NOT FIT: {u['row']}: {u['error']}", flush=True)
    return 1 if failed else 0


def failed_identity(path):
    """The row labels an identity log failed, and the inputs whose reference failed (every row of those is skipped)."""
    rows_bad, inputs_bad = set(), set()
    for l in open(path):
        if not l.startswith("{"):
            continue
        j = json.loads(l)
        if j.get("check") == "layer == reference" and not j.get("ok"):
            rows_bad.add(j["row"])
        if j.get("check") == "reference" and (not j.get("frames") or j.get("error")):
            inputs_bad.add(j["input"])
    return rows_bad, inputs_bad


def timed(args, builders):
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    log = out / "rows.jsonl"
    failed = 0
    rows_bad, inputs_bad = failed_identity(args.skip_failed) if args.skip_failed else (set(), set())
    with open(log, "a") as f:
        for r in rows(args, builders):
            if label(r) in rows_bad or f"{r['input']}@{r['scale']}" in inputs_bad:
                line = json.dumps({"label": label(r), "skipped": "failed identity (untimed pass)"})
                f.write(line + "\n")
                print(line, file=sys.stderr, flush=True)
                continue
            for delivery in ("none", "copy"):
                count = 2 if args.dry else r["count"]
                cmd = [args.bin, "--label", label(r, delivery)] + r["args"] + ["--count", str(count), "--delivery", delivery]
                p = subprocess.run(cmd, capture_output=True, text=True)
                line = next((l for l in p.stdout.splitlines() if l.startswith("{")), None)
                if line is None or p.returncode not in (0, 1):
                    failed += 1
                    err = p.stderr.strip().splitlines()[-1] if p.stderr.strip() else f"exit {p.returncode}"
                    line = json.dumps({"label": label(r, delivery), "failed": p.returncode, "error": err})
                else:
                    j = json.loads(line)
                    j.update({"section": "percore", "row": r["row"], "row_input": r["input"], "dry": args.dry})
                    if j.get("errors") or j.get("repeat_mismatches"):
                        failed += 1
                    line = json.dumps(j)
                f.write(line + "\n")
                f.flush()
                print(line[:200], file=sys.stderr, flush=True)
    print(f"percore.py: {failed} failed rows; {log}", file=sys.stderr)
    return 1 if failed else 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("mode", choices=["identity", "timed", "list"])
    ap.add_argument("--bin", required=True)
    ap.add_argument("--data", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--inputs", default="W-illus-flat:1,2,S-60k:1")
    ap.add_argument("--builders", default="prod,fast")
    ap.add_argument("--cores", type=int, default=0, help="the host's cores (default: os.cpu_count())")
    ap.add_argument("--dry", action="store_true")
    ap.add_argument("--skip-failed", default="", help="timed: an identity log; rows it failed are not run")
    args = ap.parse_args()
    if os.environ.get("PGL_VK_STREAM") and args.mode != "list":
        # The rows measure the backend's default Stream memory (device-local and host-visible on the L4).
        raise SystemExit("percore.py: PGL_VK_STREAM is set; the per-core rows run only with the default Stream memory")
    builders = args.builders.split(",")
    if "fast" in builders and not has_fast(args.bin):
        print(json.dumps({"note": "this pgl-frames has no C0+ builder: rows run with production's builder only"}), flush=True)
        builders = [b for b in builders if b != "fast"]
    if args.mode == "list":
        rs = list(rows(args, builders))
        for r in rs:
            print(f"{label(r)}\tworkers {r['threads']}\tstrip threads {r['pool']}\tframes {r['count']} (input has {r['frames']})")
        print(f"{len(rs)} rows, {2 * len(rs)} timed runs (deliveries none and copy)")
        sys.exit(0)
    sys.exit(identity(args, builders) if args.mode == "identity" else timed(args, builders))


if __name__ == "__main__":
    main()
