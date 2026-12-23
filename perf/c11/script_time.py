"""Where a scene script's seconds go, from its first line to the package: whole stages, then functions.

    tools/env python3 -B -m perf.c11.script_time SCRIPT [--out DIR] [--runs 2] [--top 12]

Runs `python3 SCRIPT --build` in this checkout's own daemon and prints the last run. The script runs as it always does, but for
a `sitecustomize` that looks at its main thread every 4 ms and weighs each look by the time since the last, so a long call
into NumPy counts whole; that adds 3 to 8%. What the looks are sorted into is `stage`. What the daemon says of its own
part of the build job follows."""

import argparse
import collections
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SDK = str(ROOT/"python/palladion") + "/"
SAMPLER = '''
import atexit, json, os, signal, sys, time
out, stacks, last, own = os.environ.pop("SCRIPT_TIME"), {}, [time.perf_counter()], os.getpid()
def look(_, frame):
    now, stack = time.perf_counter(), []
    while frame is not None:
        stack.append((frame.f_code, frame.f_lineno))
        frame = frame.f_back
    stacks[tuple(stack)] = stacks.get(tuple(stack), 0.0) + now - last[0]
    last[0] = now
def done():
    if os.getpid() != own: return  # a copy of the process, as --at makes one
    signal.setitimer(signal.ITIMER_REAL, 0)
    json.dump([[[(c.co_filename, c.co_qualname, line) for c, line in k], v] for k, v in stacks.items()], open(out, "w"))
atexit.register(done)
signal.signal(signal.SIGALRM, look)
signal.setitimer(signal.ITIMER_REAL, .004, .004)
'''


def stage(stack, script):
    """What the process was doing: `stack` from the innermost call out."""
    def on(file, name=""):
        return any(f == SDK + file and q.startswith(name) for f, q, _ in stack)
    if any(f.startswith("<frozen importlib") for f, *_ in stack):
        return "imports"
    if on("client/client.py"):
        return "build job, waited for" if on("runner/__init__.py", "Runner.build") else "measuring text"
    if on("core/scene.py", "_Emitter"):
        return "writing the wire"
    if on("timeline/compile.py") or any("to_wire" in q for _, q, _ in stack):
        return "compile"
    if on("runner/__init__.py", "run"):
        return "run, the rest"
    nearest = next((f for f, *_ in stack if f == script or f.startswith(SDK)), "")
    return "the script's own computing" if nearest == script else "making objects" if nearest else "the rest"


def run(script, out, env):
    with tempfile.TemporaryDirectory() as d:
        Path(d, "sitecustomize.py").write_text(SAMPLER)
        looks = Path(d, "looks.json")
        env = dict(env, SCRIPT_TIME=str(looks), PYTHONPATH=os.pathsep.join(filter(None, (d, env.get("PYTHONPATH")))))
        subprocess.run([sys.executable, script, "--build", "--out", out], env=env, check=True)
        return json.loads(looks.read_text())


def tell(looks, script, report, top):
    stages, inside = collections.Counter(), collections.defaultdict(collections.Counter)
    for stack, seconds in looks:
        s = stage(stack, script)
        stages[s] += seconds
        for name in {f"{f.removeprefix(SDK) if f != script else 'script'}: {q}" for f, q, _ in stack}:
            inside[s][name] += seconds
    print(f"{sum(stages.values()):8.2f} s in all")
    for s, seconds in stages.most_common():
        print(f"{seconds:8.2f}  {s}")
    for job in report["jobs"]:
        parts = sorted([*job.get("stages", ()), ["writing the file", job.get("write_seconds", 0)]], key=lambda p: -p[1])
        print(f"{job['job']} job: {job.get('job_seconds', 0):.3f} of {job['seconds']:.3f} s in the daemon:", ", ".join(f"{n} {s:.3f}" for n, s in parts[:5]))
    for s, seconds in stages.most_common(4):
        print(f"\n{s}, with what each calls:")
        for name, inner in inside[s].most_common(top):
            print(f"{inner:8.2f}  {name}")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("script", type=Path)
    p.add_argument("--out", type=Path)
    p.add_argument("--runs", type=int, default=2, help="the first starts the daemon")
    p.add_argument("--top", type=int, default=12)
    a = p.parse_args()
    script = a.script.resolve()
    with tempfile.TemporaryDirectory(prefix="script-time-", dir="/tmp") as private:
        out = (a.out or Path(private, "out")).resolve()
        cli = ROOT/"build/release/bin/palladion"
        env = dict(os.environ, PALLADION_RUNTIME_DIR=private, PALLADION_CACHE_DIR=f"{private}/cache", PALLADION_DAEMON=str(cli.with_name("palladiond")))
        try:
            for _ in range(a.runs):
                looks = run(script, out, env)
        finally:
            subprocess.run([cli, "daemon", "stop"], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        tell(looks, str(script), json.loads((out/"report.json").read_text()), a.top)
