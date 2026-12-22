"""same.py WORK: fresh `python3 scene.py --build` against a forked child of the ready process (native writer and nodes), over every
supported example, a scene with an updater and scripts that fail: package hash or none, exit status, stdout and stderr."""
import os, re, shutil, subprocess, sys, json
from pathlib import Path
sys.argv, args = [sys.argv[0], sys.argv[1], "--expr", "--scenes", "live_tangent"], sys.argv
src = Path(__file__).with_name("ready.py").read_text().split("def forked(")[0]
exec(compile(src, str(Path(__file__).with_name("ready.py")), "exec"))
BASE = 'import palladion\nfrom palladion import *\n'
RUN = '\nif __name__ == "__main__":\n    palladion.run(build())\n'
CASES = {
 "updater": BASE + "def build():\n    s = Scene(fps=30)\n    a = Dot(key='a'); b = Dot(key='b')\n    b.add_updater(lambda m: m.next_to(a, UP))\n    s.add(a, b)\n    s.timeline = Sequential(a.animate(run_time=1.).shift(RIGHT*2), Wait(.5))\n    return s\n" + RUN,
 "updater_dt": BASE + "def build():\n    s = Scene(fps=30)\n    a = Square(key='a')\n    a.add_updater(lambda m, dt: m.rotate(dt))\n    s.add(a)\n    s.timeline = Wait(1.)\n    return s\n" + RUN,
 "random": BASE + "import random, numpy as np\ndef build():\n    s = Scene(fps=30)\n    random.seed(3); rng = np.random.default_rng(4)\n    for i in range(9): s.add(Dot(key=f'd{i}').move_to((random.random(), float(rng.random()), 0)))\n    s.timeline = Wait(1.)\n    return s\n" + RUN,
 "name_error": BASE + "def build():\n    return Scen(fps=30)\n" + RUN,
 "syntax": BASE + "def build(:\n    pass\n",
 "diagnostic": BASE + "s = Scene(fps=30)\nx = ValueTracker(0.)\ns.add(x)\ns.timeline = x.animate(run_time=1.).set_value(2.)\nfloat(x.value + palladion.expr.time())\npalladion.run(s)\n",
 "bad_tex": BASE + "def build():\n    s = Scene(fps=30)\n    s.add(MathTex(r'\\frac{a', key='t'))\n    s.timeline = Wait(1.)\n    return s\n" + RUN,
 "exit_3": BASE + "import sys\nprint('hello'); sys.exit(3)\n",
 "argv": BASE + "import sys, os\nprint(sys.argv[1:], os.getcwd(), __file__, __name__, sys.path[0], __spec__)\n",
 "helper": BASE + "from helper import R\ndef build():\n    s = Scene(fps=30)\n    s.add(Dot(radius=R, key='a'))\n    s.timeline = Wait(1.)\n    return s\n" + RUN,
}
jobs = []
for line in (ROOT/"examples/SUPPORTED").read_text().splitlines():
    n = line.split("#")[0].split()
    if n:
        d = work/"ex"/n[0]; shutil.copytree(ROOT/"examples"/n[0], d, ignore=shutil.ignore_patterns("__pycache__")); jobs.append((n[0], d))
shutil.copyfile(ROOT/"examples/palladion.json", work/"ex/palladion.json") if (ROOT/"examples/palladion.json").exists() else None
for n, t in CASES.items():
    d = work/"ex"/n; d.mkdir(); (d/"scene.py").write_text(t); (d/"helper.py").write_text("R = .3\n"); jobs.append((n, d))
def child(d, argv):
    sys.stdout.flush(); sys.stderr.flush()
    pid = os.fork()
    if pid: return os.waitstatus_to_exitcode(os.waitpid(pid, 0)[1])
    code = 1
    try:
        for fd, f in ((1, "out.txt"), (2, "err.txt")): x = os.open(str(d/f), os.O_CREAT | os.O_TRUNC | os.O_WRONLY); os.dup2(x, fd)
        script = str(d/"scene.py"); m = types.ModuleType("__main__"); m.__file__ = script; m.__spec__ = None; m.__builtins__ = __builtins__
        sys.modules["__main__"] = m; sys.argv = [script, *argv]; sys.orig_argv = [sys.executable, *sys.argv]
        sys.path[:] = [str(d)] + [p for p in os.environ["PYTHONPATH"].split(":")] + [p for p in sys.path if p.startswith(sys.base_prefix) or "site-packages" in p]
        os.chdir(d); code = 0
        try: exec(compile(Path(script).read_bytes(), script, "exec"), m.__dict__)
        except SystemExit as e:
            code = e.code if isinstance(e.code, int) else 0 if e.code is None else 1
            if isinstance(e.code, str): print(e.code, file=sys.stderr)
        except BaseException as e:
            code = 1
            e = e.with_traceback(e.__traceback__.tb_next)
            try: sys.excepthook(type(e), e, e.__traceback__)  # this frame is not the author's
            except SystemExit as x: code = x.code
        sys.stdout.flush(); sys.stderr.flush()
    finally: os._exit(code)
def result(d, code, out, err):
    r = d/"o/report.json"; h = None
    if r.exists(): h = next((j.get("package_hash") for j in json.loads(r.read_text())["jobs"] if j["job"] == "build"), None)
    shutil.rmtree(d/"o", ignore_errors=True)
    clean = lambda t: re.sub(r"palladion: (measure provider: )?started palladiond.*\n", "", t)
    return dict(hash=h, code=code, out=clean(out), err=clean(err))
bad = 0; env = {**os.environ}
for n, d in jobs:
    argv = ["--build", "--out", str(d/"o")]
    p = subprocess.run([sys.executable, str(d/"scene.py"), *argv], cwd=d, env=env, capture_output=True, text=True); a = result(d, p.returncode, p.stdout, p.stderr)
    c = child(d, argv); b = result(d, c, (d/"out.txt").read_text(), (d/"err.txt").read_text())
    diff = [k for k in a if a[k] != b[k]]; bad += bool(diff)
    print(f"{n:16s} exit {a['code']} package {(a['hash'] or 'none')[:10]:10s} {'same' if not diff else 'DIFFERS: ' + ', '.join(diff)}", flush=True)
    for k in diff: print(f"   fresh {k}: {str(a[k])[-420:]!r}\n   ready {k}: {str(b[k])[-420:]!r}")
subprocess.run([str(ROOT/"build/release/bin/palladion"), "daemon", "stop", "--wait", "5"], capture_output=True)
print(f"{len(jobs)} scripts, {bad} differ")
