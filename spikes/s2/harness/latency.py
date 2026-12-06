"""Per-equation typesetting latency through the library, unseen equations, cache hits excluded.

usage: latency.py IN.jsonl WORKDIR [--n 2000] [--repeat 3] [--lock CMD]
Runs the worker over N distinct strings (each new to the process; comemo keeps only what a
warm daemon would keep: the prelude and library), in three modes per repeat:
  warm  — library state warm, equation never seen before (the daemon's normal case)
  cold  — comemo fully evicted before each equation (upper bound)
and times a separate process per equation (spawn + init + typeset) on a subset.
"""
import json, os, random, statistics, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
BIN = os.path.join(HERE, "../typeset/target/release/s2")


def pct(v, p):
    v = sorted(v)
    return v[min(len(v) - 1, int(p / 100 * len(v)))]


def summarize(xs):
    return {"n": len(xs), "p50": pct(xs, 50), "p90": pct(xs, 90), "p99": pct(xs, 99), "max": max(xs),
            "mean": statistics.mean(xs)}


def main():
    a = sys.argv
    inp, wd = a[1], a[2]
    n = int(a[a.index("--n") + 1]) if "--n" in a else 2000
    rep = int(a[a.index("--repeat") + 1]) if "--repeat" in a else 3
    lock = a[a.index("--lock") + 1].split() if "--lock" in a else []
    os.makedirs(wd, exist_ok=True)
    rows = [json.loads(l) for l in open(inp)]
    rng = random.Random(1206)
    rows = rng.sample(rows, min(n, len(rows)))
    sample = os.path.join(wd, "sample.jsonl")
    with open(sample, "w") as f:
        for r in rows:
            f.write(json.dumps({"id": r["id"], "tex": r["tex"]}) + "\n")
    out = {"n": len(rows)}
    modes = a[a.index("--modes") + 1].split(",") if "--modes" in a else ["warm", "cold"]
    for mode in modes:
        runs = []
        for k in range(rep):
            o = os.path.join(wd, f"{mode}-{k}.jsonl")
            cmd = lock + [sys.executable, os.path.join(HERE, "supervise.py"), sample, o, "--native"] + (["--evict"] if mode == "cold" else [])
            subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
            lib, rt = [], []
            for line in open(o):
                r = json.loads(line)
                if r["status"] in ("ok", "compile_error", "convert_error"):
                    t = (r["r"]["t_convert_us"] + r["r"]["t_compile_us"]) / 1000
                    lib.append(t)
                    rt.append(r["rt_s"] * 1000 - t)
            runs.append({"lib_ms": summarize(lib), "ipc_overhead_ms": summarize(rt)})
        out[mode] = runs
    # separate process per equation: spawn + init + typeset
    sub = rows[:60]
    wall = []
    for r in sub:
        t = time.monotonic()
        subprocess.run(lock + [BIN, "one", r["tex"], "--native"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        wall.append((time.monotonic() - t) * 1000)
    out["spawn_per_equation_ms"] = summarize(wall)
    json.dump(out, open(os.path.join(wd, "latency.json"), "w"), indent=1)
    print(json.dumps(out, indent=1))


if __name__ == "__main__":
    main()
