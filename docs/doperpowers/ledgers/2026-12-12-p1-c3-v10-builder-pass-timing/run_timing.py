"""Runs pass_time.py, `python -I -c "import palladion"` and `pld-ir build` for each scene of examples/SUPPORTED, one
at a time, REPS each, and writes the per-run JSON lines (V10 for C3, 2026-12-12).

    python3 run_timing.py REPO PLD_IR OUT.jsonl REPS [EXTRA_SCENE ...]

Per scene and rep: pass_time.py's three parts; `pld-ir build` of that wire (the daemon-free build); and the scene's
script as the gate runs it with no artifact flag (`python3 scene.py --out DIR`: build through the warm daemon),
its wall time and the build job's seconds from its report."""
import json, os, subprocess, sys, tempfile, time
from pathlib import Path

repo, pld, outp = Path(sys.argv[1]), sys.argv[2], sys.argv[3]
reps = int(sys.argv[4]) if len(sys.argv) > 4 else 3
here = Path(__file__).resolve().parent
scenes = [l.split("#")[0].split()[0] for l in (repo / "examples/SUPPORTED").read_text().splitlines() if l.split("#")[0].strip()]
extra = sys.argv[5:]
supported = set(scenes)
scenes = scenes + extra
py = sys.executable
with open(outp, "w") as out, tempfile.TemporaryDirectory(dir=here) as tmp:
    out.write(json.dumps({"t": "start", "head": os.environ.get("HEAD_SHA", ""), "runtime_dir": os.environ.get("PALLADION_RUNTIME_DIR"),
                          "load": open("/proc/loadavg").read().split()[:3], "python": py, "scenes": scenes, "outside_supported": extra,
                          "utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())}) + "\n")
    for s in scenes:  # one untimed warm-up pass each: starts the checkout's palladiond and fills its caches
        p = subprocess.run([py, str(here / "pass_time.py"), str(repo / "examples" / s / "scene.py"), f"{tmp}/warm.wire", str(time.monotonic_ns())],
                           capture_output=True, text=True, cwd=repo / "examples" / s)
        out.write(json.dumps({"t": "warmup", "scene": s, "rc": p.returncode, "err": p.stderr[-600:] if p.returncode else ""}) + "\n"); out.flush()
    for r in range(reps):
        t0 = time.monotonic_ns()
        p = subprocess.run([py, "-c", "import palladion"], capture_output=True, text=True, cwd=repo)
        out.write(json.dumps({"t": "import_palladion", "rep": r, "s": (time.monotonic_ns() - t0) / 1e9, "rc": p.returncode}) + "\n")
    for s in scenes:
        script = str(repo / "examples" / s / "scene.py")
        for r in range(reps):
            wire, pkg = f"{tmp}/{s}.wire", f"{tmp}/{s}.pkg"
            t0 = time.monotonic_ns()
            p = subprocess.run([py, str(here / "pass_time.py"), script, wire, str(t0)], capture_output=True, text=True, cwd=repo / "examples" / s)
            wall = (time.monotonic_ns() - t0) / 1e9
            row = {"t": "pass", "scene": s, "rep": r, "wall_s": wall, "rc": p.returncode}
            row.update(json.loads(p.stdout.strip().splitlines()[-1]) if p.returncode == 0 else {"err": p.stderr[-800:]})
            out.write(json.dumps(row) + "\n"); out.flush()
            if p.returncode == 0:
                t0 = time.monotonic_ns()
                b = subprocess.run([pld, "build", wire, "-o", pkg], capture_output=True, text=True)
                out.write(json.dumps({"t": "build", "scene": s, "rep": r, "s": (time.monotonic_ns() - t0) / 1e9, "rc": b.returncode,
                                      "out": b.stdout.strip()[-200:], "err": b.stderr.strip()[-400:]}) + "\n"); out.flush()
            od = Path(tmp) / f"run-{s}"
            t0 = time.monotonic_ns()
            q = subprocess.run([py, script, "--out", str(od)], capture_output=True, text=True, cwd=repo / "examples" / s)
            wall = (time.monotonic_ns() - t0) / 1e9
            try:
                rep = json.load(open(od / "report.json"))
                job = next(j for j in rep["jobs"] if j["job"] == "build")
                got = {"build_s": job["seconds"], "job_s": job.get("job_seconds"), "builder_s": rep.get("builder_seconds"), "status": rep.get("status")}
            except Exception as e:  # noqa: BLE001
                got = {"err": f"{type(e).__name__}: {e}"[:300] + q.stderr[-300:]}
            out.write(json.dumps({"t": "runner", "scene": s, "rep": r, "wall_s": wall, "rc": q.returncode, **got}) + "\n"); out.flush()
    out.write(json.dumps({"t": "end", "load": open("/proc/loadavg").read().split()[:3], "utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())}) + "\n")
