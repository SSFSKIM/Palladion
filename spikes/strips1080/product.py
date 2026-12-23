"""`palladion master` at 1080p (PRESET names another) with PLD_STRIPS strips (this branch alone; 0: whole pictures) over the shots: the second video
of a daemon, bytes and time. Times are rough unless the host is held. python3 spikes/strips1080/product.py OUT [STRIPS,... [SHOT ...]]"""
import json, os, re, shutil, statistics, subprocess, sys, tempfile
from pathlib import Path
import collect
from collect import BIN, MATHS, SCIENCE, suite, video  # noqa: F401

out = Path(sys.argv[1]).resolve()
counts = [int(x) for x in (sys.argv[2] if len(sys.argv) > 2 else "0,4,6,8").split(",")]
shots = sys.argv[3:] or MATHS + SCIENCE
out.mkdir(parents=True, exist_ok=True)
native = {name: variant for variant, name in suite.NATIVE_CUTS.items()}
made = {n: video.build_packages([native.get(n, n)], out)[native.get(n, n)]["path"] for n in shots}
rows = {}
for round, n in enumerate(counts + counts[::-1]):  # there and back, so that a load that grows is shared out
    runtime = Path(tempfile.mkdtemp(prefix="pld-try-", dir="/tmp"))
    env = {**os.environ, "PALLADION_RUNTIME_DIR": str(runtime), "PALLADION_DAEMON": str(BIN / "palladiond"),
           "PALLADION_CACHE_DIR": str(out / "cache"), "PLD_STRIPS": str(n)}
    try:
        for name in shots:
            of = []
            for turn in range(3):
                p = subprocess.run([BIN / "palladion", "master", made[name], "--preset", os.environ.get("PRESET", "master-1080p"), "--no-cache", "--out", out / f"{name}-{n}.mp4", "--json"],
                                   env=env, capture_output=True, text=True)
                if p.returncode:
                    sys.exit(f"{name} {n}: {p.stderr[-1500:]}")
                e = json.loads(p.stdout)["encode"]
                if turn:
                    of.append(e["job_seconds"] - e["plan_seconds"])
            of += rows.get((name, n), {}).get("all", [])
            log = "".join(f.read_text(errors="replace") for f in runtime.glob("*.log"))
            said = re.findall(r"in strips (\d+) of (\d+), coded (\d+)", log)[-(e["chunks"] > 1) - 1:]
            strips, coded, pieces = (sum(int(x[k]) for x in said) for k in range(3))
            rows[name, n] = dict(all=of, jobs=statistics.median(of), bytes=(out / f"{name}-{n}.mp4").stat().st_size, strips=strips, coded=coded, pieces=pieces, frames=e["frames"])
    finally:
        subprocess.run([BIN / "palladion", "daemon", "stop"], env=env, capture_output=True)
        shutil.rmtree(runtime, ignore_errors=True)
(out / "product.json").write_text(json.dumps([dict(name=k[0], n=k[1], **v) for k, v in rows.items()]))
print("shot | seconds of the jobs, by strips", counts, "| MB | % of pictures in strips | strips coded")
for name in shots:
    r = [rows[name, n] for n in counts]
    print(name, "|", " ".join(f"{x['jobs']:.2f}" for x in r), "|", " ".join(f"{x['bytes'] / 1e6:.2f}" for x in r), "|",
          " ".join(f"{100 * x['strips'] / max(x['coded'], 1):.0f}" for x in r), "|", " ".join(str(x["pieces"]) for x in r))
for subject, names in ("maths", MATHS), ("science", SCIENCE):
    names = [n for n in names if n in shots]
    if names:
        t = [sum(rows[s, n]["jobs"] for s in names) for n in counts]
        b = [sum(rows[s, n]["bytes"] for s in names) for n in counts]
        print(subject, "| seconds", " ".join(f"{x:.2f} ({t[0] / x:.2f}x)" for x in t), "| MB", " ".join(f"{x / 1e6:.1f} ({x / b[0]:.3f})" for x in b))
