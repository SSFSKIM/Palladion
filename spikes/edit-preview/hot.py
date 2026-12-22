"""hot.py WORK SCENE: sampled (0.5 ms) inclusive and self time by function, preloaded and with the native writer; 8 forked runs."""
import collections, os, signal, sys, subprocess, json
sys.argv, args = [sys.argv[0], sys.argv[1], "--forks", "0", "--scenes", sys.argv[2]], sys.argv
import io, contextlib, runpy
from pathlib import Path
src = (Path(__file__).with_name("ready.py")).read_text()
head, tail = src.split('print(f"template:')
exec(compile(head, str(Path(__file__).with_name("ready.py")), "exec"))
name = args[2]; dest = stages[name][0]; s = dest/"scene.py"
hits = work/"hits"; hits.mkdir(exist_ok=True); H = collections.Counter()
def tick(_, f):
    st = []
    while f is not None: st.append(f"{os.path.relpath(f.f_code.co_filename, ROOT/'python/palladion') if 'palladion/' in f.f_code.co_filename else os.path.basename(f.f_code.co_filename)}:{f.f_code.co_qualname}"); f = f.f_back
    H[tuple(st)] += 1
j1 = R.Runner._job
def job(self, j, p, res=(), x=""):
    if j == "build":
        signal.setitimer(signal.ITIMER_REAL, 0); (hits/f"{os.getpid()}.json").write_text(json.dumps([[list(k), v] for k, v in H.items()]))
    return j1(self, j, p, res, x)
R.Runner._job = job
ce = compile
def compile(*a, **k):  # the child arms its sampler just before the script runs
    signal.signal(signal.SIGALRM, tick); signal.setitimer(signal.ITIMER_REAL, .0005, .0005); return ce(*a, **k)
for _ in range(9): forked(s)
fs = sorted(hits.glob("*.json"), key=lambda p: p.stat().st_mtime)[1:]
self_, inc, tot = collections.Counter(), collections.Counter(), 0
for f in fs:
    for st, v in json.loads(f.read_text()):
        tot += v; self_[st[0]] += v
        for x in set(st): inc[x] += v
ms = .5/len(fs)
print(f"## {name}: {tot*ms:.0f} ms of samples a run")
top = [(k, v) for k, v in inc.most_common(70) if v < tot*.93][:34]
print(" inclusive: " + "; ".join(f"{k} {v*ms:.0f}" for k, v in top))
print(" self: " + "; ".join(f"{k} {v*ms:.0f}" for k, v in self_.most_common(22)))
subprocess.run([str(ROOT/"build/release/bin/palladion"), "daemon", "stop", "--wait", "5"], capture_output=True)
