"""farm.py, on an L4: draws what ~/cin3d/queue lists, in background jobs of the machine's line, 10 minutes each, until every frame is there.
A line: <shot> <variant> <frames> <scale> <samples>. First line first. Finished lines are skipped. One farm a machine (lock)."""
import os, subprocess, time, fcntl, sys
R = os.path.expanduser("~/cin3d"); lk = open(R + "/farm.lock", "w"); fcntl.flock(lk, fcntl.LOCK_EX | fcntl.LOCK_NB)
def frames(s):
    if "-" in s: a, b = s.split("-"); b, *r = b.split(":"); return range(int(a), int(b) + 1, int(r[0]) if r else 1)
    return [int(x) for x in s.split(",")]
def raw(l): return l.split()[5:6] == ["raw"]           # a sixth word: no denoiser, every sample, into exr/<shot>-raw/
def left(l): s, v, f, sc, sm = l.split()[:5]; d = f"{R}/exr/{s}{'-raw' if raw(l) else ''}/{v}" + ("" if sc == "100" else f"-{sc}"); return [i for i in frames(f) if not os.path.exists(f"{d}/{i:04d}.exr")]
fails = {}
while True:
    q = [l.strip() for l in open(R + "/queue") if l.strip() and l[0] != "#"]; todo = [(l, left(l)) for l in q if fails.get(l, 0) < 3]; todo = [t for t in todo if t[1]]
    if not todo or os.path.exists(R + "/pause"): time.sleep(20); continue
    l, fs = todo[0]; s, v, f, sc, sm = l.split()[:5]
    env = dict(os.environ, LD_LIBRARY_PATH=R + "/xlib:" + os.environ.get("LD_LIBRARY_PATH", ""))
    line = [] if os.environ.get("DIRECT") else [os.path.expanduser("~/bin/l4-run"), "--background", "--name", f"C5-cinematic-3d: {s} {v}", "--limit", "10", "--cores", "4", "--gb", "12", "--gpu", "--"]
    r = subprocess.run(line + ["nice", "-n", "10", R + "/blender-5.2.6-linux-x64/blender", "-b", "--factory-startup", "--disable-autoexec", "-noaudio", "-t", "3", "-P", R + "/src/run.py", "--", s, "--v", v, "--f", ",".join(map(str, fs)), "--scale", sc, "--samples", sm, "--budget", "480"] + (["--raw", "--out", f"{R}/exr/{s}-raw/{v}"] if raw(l) else []), env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
    n = len(left(l)); open(R + "/farm.log", "a").write(r.stdout + f"\n== {time.strftime('%H:%M:%S')} {l}: {len(fs)} -> {n} left, exit {r.returncode}\n"); fails[l] = 0 if n < len(fs) else fails.get(l, 0) + 1
