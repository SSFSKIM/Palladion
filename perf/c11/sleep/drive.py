"""drive.py [--frame] [--runs N] [--scenes a,b] [--film DIR]: sleeping copies against a clean process, by where the edit falls.

Each run saves an edit and asks sleeper.py for the scene. "picture": from before the save to the line that names the frame's
file (with --frame; else to the end of the build). Packages of the two arms are compared byte for byte."""
import argparse, ast, hashlib, json, os, re, shutil, signal, socket, statistics as S, subprocess, sys, tempfile, time
from pathlib import Path
ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "perf/c11"))
import edit_preview as E
a = argparse.ArgumentParser(); a.add_argument("--frame", action="store_true"); a.add_argument("--runs", type=int, default=3)
a.add_argument("--scenes", default="expr_surface,vertex_form,live_tangent,illustration,formula,recap"); a.add_argument("--film", action="store_true")
a.add_argument("--held", action="store_true"); o = a.parse_args()
tmp, rt = Path(tempfile.mkdtemp(prefix="pld-sleep-")), Path(tempfile.mkdtemp(prefix="pldsl-", dir="/tmp"))
env = {**os.environ, "PALLADION_RUNTIME_DIR": str(rt), "PALLADION_CACHE_DIR": str(tmp / "cache")}
signal.signal(signal.SIGTERM, lambda *_: sys.exit(1))
base = subprocess.Popen([sys.executable, str(ROOT / "perf/c11/sleep/sleeper.py"), str(rt / "s"), str(tmp / "log")], env=env)
while not (tmp / "log").exists() or "ready" not in (tmp / "log").read_text(): time.sleep(.05); assert base.poll() is None
def ask(q, fds=()):
    s = socket.socket(socket.AF_UNIX); s.connect(str(rt / "s")); raw = json.dumps(q).encode()
    socket.send_fds(s, [raw], list(fds) or [0, 1, 2]); got = s.recv(1 << 16); s.close(); return json.loads(got) if got else {}
def run(script, at, copies, writes=()):
    out = script.parent / "o"
    flags = (["--at", str(at)] if o.frame else ["--build"]) + ["--out", str(out)]
    r, w = os.pipe(); null = os.open(os.devnull, os.O_RDWR); t = time.perf_counter()
    for p, text in writes: p.write_text(text)
    said = ask({"script": str(script), "argv": flags, "env": env, "cwd": str(script.parent), "copies": copies}, [null, null, w]); os.close(w); os.close(null)
    pic, lines = None, []
    for l in os.fdopen(r):
        lines.append(l)
        if l.startswith("palladion: frame ") and pic is None: pic = time.perf_counter() - t
    whole = time.perf_counter() - t
    if not lines or not lines[-1].startswith("palladion: done"): sys.exit(f"{script}: {said}\n" + "".join(lines))
    rep = json.loads((out / "report.json").read_text()); first = rep.get("first_frame", {}); j = rep["jobs"] + (first.get("jobs", []) if first.get("same") else [])
    return {"picture": 1e3 * (pic or whole), "script": 1e3 * rep["builder"]["script_seconds"], "compile": 1e3 * (first["builder_seconds"] if first.get("same") else rep["builder_seconds"]),
            **{x["job"]: 1e3 * x["seconds"] for x in j}, "sha": hashlib.sha256((out / f"{script.stem}.pldn").read_bytes()).hexdigest()[:10], **said}
def body(text):
    """The statements of the scene's own body: the longest of the module's and each function's."""
    t = ast.parse(text); best = max([t.body, *(n.body for n in t.body if isinstance(n, ast.FunctionDef))], key=lambda b: sum(x.end_lineno - x.lineno + 1 for x in b if not isinstance(x, ast.FunctionDef) and not isinstance(getattr(x, "value", None), ast.Constant)))
    return [s for s in best if not isinstance(getattr(s, "value", None), ast.Constant) and not isinstance(s, (ast.FunctionDef, ast.Import, ast.ImportFrom)) and s.end_lineno]
def show(name, rows):
    m = lambda k: S.median(r.get(k, 0) for r in rows); r = rows[-1]
    print(f"  {name:34s} picture {m('picture'):6.0f}  script {m('script'):5.0f}  compile {m('compile'):5.0f}  build {m('build'):4.0f}  frame {m('frame'):4.0f}  {r['from']}" + (f" of {r['left']}, {r['progress']} ms in" if r["from"] == "copy" else "") + (f"  {r['notes']}" if r["notes"] and r["from"] == "base" else ""), flush=True)
def scene(name, script, text, at, edits):
    print(name, flush=True); k = 0
    for _ in range(2): run(script, at, False)
    for label, make in edits:
        for arm in ("clean", "copies"):
            rows = []
            if arm == "copies": run(script, at, True); run(script, at, True)
            for i in range(o.runs):
                k += 1; w = make(k); time.sleep(.3); got = run(script, at, arm == "copies", w); rows.append(got)
                if arm == "copies" and i == o.runs - 1:
                    time.sleep(.2); again = run(script, at, False); assert again["sha"] == got["sha"], (name, label, "another package")
            show(f"{label}, {arm}", rows)
        if o.held: run(script, at, True); run(script, at, True); time.sleep(.2); print("   held:", ask({"ask": "held"}), flush=True)
try:
    for name in filter(None, o.scenes.split(",")):
        script, text = E.stage(name, tmp); _, at, old, new = E.SCENES[name]; st = body(text); L = text.split("\n")
        def put(j):
            def make(k, s=st[j]):
                M = list(L); M.insert(s.lineno - 1, " " * s.col_offset + f"_edit = {k}"); return [(script, "\n".join(M))]
            return make
        first = [i for i, s in enumerate(st) if i][:1]
        scene(name, script, text, at, [("its colour edit", lambda k: [(script, text.replace(old, new.format(k + 16)))])] +
              [(f"a line before {w} ({st[int(q * (len(st) - 1))].lineno})", put(int(q * (len(st) - 1)))) for w, q in (("the first", 0), ("the middle", .5), ("the last", 1))])
        run(script, at, True); show("nothing changed", [run(script, at, True) for _ in range(o.runs)])
    if o.film:
        dst = tmp / "film"; subprocess.run([sys.executable, "-m", "perf.c11.film", "stage", str(dst)], cwd=ROOT, check=True); (dst / ".git").mkdir(exist_ok=True)
        plan = json.loads((dst / "film.json").read_text())["shots"]; start = 0; edits = []
        for i, p in enumerate(plan):
            s = dst / p["script"]; t = s.read_text(); lines = t.split("\n"); mid = start / 30 + p["frames"] / 60; start += p["frames"]
            if i in (0, len(plan) // 2, len(plan) - 1): edits.append((mid, f"shot {i + 1} of {len(plan)}", lambda k, s=s, t=t: [(s, t + f"\n_edit = {k}\n")]))
        for mid, label, make in edits: scene("film", dst / "scene.py", "", round(mid), [(label, make)])
finally:
    try: ask({"ask": "stop"})
    except OSError: pass
    subprocess.run([str(E.PALLADION), "daemon", "stop"], env=env, capture_output=True); base.wait(5)
    print((tmp / "log").read_text()[-1500:] if os.environ.get("LOG") else "", end="")
    shutil.rmtree(tmp, ignore_errors=True); shutil.rmtree(rt, ignore_errors=True)
