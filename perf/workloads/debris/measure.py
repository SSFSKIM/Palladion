"""What many 3D objects cost, from the Python script to finished frames (scene.py's fields of debris).

    tools/env python3 perf/workloads/debris/measure.py --out DIR [--rows REGEX] [--takes 3] [--list]
    tools/env python3 perf/workloads/debris/measure.py --out DIR --table

Every row is one measurement of one field and holds the machine's lock by itself (`tools/measure`, and with
`--quiet-gpu` where the GPU draws), so other sessions' runs come between them. A row that met another program's work on
the CPU (over half a processor), or on the GPU, is taken again and never recorded. DIR/rows.jsonl keeps the rows; a
second start goes on where the first ended. --table prints what is there as Markdown. Needs the release build of
palladion, palladiond, pld-ir, pld-frame-stages and the SDK's compiled parts.

    python     the script: its nodes and its wire (scene.py --wire), its memory
    build      pld-ir build: the package from the wire, its bytes and the build's memory
    cpu        pld-frame-stages cpu: opening, describing, hashing, preparing, on one thread
    rate       the frame loop with no encoder, every picture drawn; its threads, its GPU
    held       the same with every frame described and prepared before the clock starts
    passes     the GPU time of each pass, the clocks held at their most
    master     `palladion master` as a user runs it, by a daemon that is up: the first time it sees the package, and again
    preview    `palladion preview` by a daemon that is up: the scene's first picture, and after an edit to one rock
"""
from __future__ import annotations

import argparse
import json
import os
import re
import resource
import shutil
import statistics
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
BIN = ROOT / "build/release/bin"
PLD_IR = ROOT / "build/release/cpp/ir/pld-ir"
SIZES = {"1080p": (1920, 1080), "4k": (3840, 2160)}
SHARP, BLUR = "1", "8"
OTHERS = .5  # processors that other programs may use beside a row


def plan() -> list[tuple]:
    """(row, field, options), in the order they are taken: what the first conclusions need comes first."""
    rows: list[tuple] = []

    def whole(spec: str, sizes=("1080p", "4k"), steps=(SHARP, BLUR), user=True):
        rows.append(("python", spec, {}))
        rows.append(("build", spec, {}))
        for s in steps:
            rows.append(("cpu", spec, {"steps": s}))
        for size in sizes:
            for s in steps:
                for row in ("rate", "held", "passes", *(("master",) if user else ())):
                    rows.append((row, spec, {"steps": s, "size": size}))
            if user:
                rows.append(("preview", spec, {"steps": SHARP, "size": size}))

    for count in (4000, 16000):
        whole(f"copies:{count},moving=1")
        whole(f"distinct:{count},moving=1")
    whole("copies:10,moving=1")
    for count in (1000, 64000):
        whole(f"copies:{count},moving=1")
        whole(f"distinct:{count},moving=1", sizes=("1080p",))
    for moving in ("moving=0,camera=moves", "moving=one", "moving=0.1", "moving=1,camera=moves"):
        whole(f"copies:16000,{moving}", sizes=("1080p",))
    whole("copies:10,moving=1,triangles=5120000", user=False)
    whole("copies:16000,moving=1,triangles=5120000", sizes=("1080p",), user=False)
    whole("copies:16000,moving=1,triangles=320000", sizes=("1080p",), user=False)
    whole("copies:4000,moving=1,glass=0.3", sizes=("1080p",), user=False)
    whole("copies:16000,moving=1,glass=0.3", sizes=("1080p",))
    for count in (1000, 4000, 16000):  # around the one mesh of two million triangles
        whole(f"mixed:{count},moving=1", sizes=("1080p",), user=count == 16000)
    rows.append(("python", "copies:16000,moving=1,handles=1", {}))
    # From two views, on both sides of the most draws that takes (view3d/shutter.h, kCodedDraws = 30,720).
    for spec in ("copies:16000,moving=1", "copies:30000,moving=1,triangles=600000", "copies:31000,moving=1,triangles=620000"):
        rows.append(("build", spec, {}))
        rows.append(("cpu", spec, {"steps": "8v"}))
        for row in ("rate", "held", "passes"):
            rows.append((row, spec, {"steps": "8v", "size": "1080p"}))
    return list(dict.fromkeys((r, s, tuple(sorted(o.items()))) for r, s, o in rows))


def label(key) -> str:
    row, spec, options = key
    return " ".join([row, spec, *(v for _, v in options)])


# ---- one row, under the lock ------------------------------------------------------------------------------------------

LINUX = sys.platform == "linux"  # elsewhere the machine's queue keeps others off, and a row says the load average alone


def busy() -> float:
    """Seconds of processor time that this machine has spent since it started."""
    if not LINUX:
        return 0.
    with open("/proc/stat") as f:
        t = [int(x) for x in f.readline().split()[1:9]]
    return (sum(t) - t[3] - t[4]) / os.sysconf("SC_CLK_TCK")


def ours() -> float:
    """What this program, its children and every live program of this checkout have spent."""
    if not LINUX:
        return 0.
    tick, total = os.sysconf("SC_CLK_TCK"), 0.
    r = resource.getrusage(resource.RUSAGE_SELF)
    c = resource.getrusage(resource.RUSAGE_CHILDREN)
    total += r.ru_utime + r.ru_stime + c.ru_utime + c.ru_stime
    for p in Path("/proc").iterdir():
        if p.name.isdigit() and int(p.name) != os.getpid():
            try:
                if ALONE.encode() in (p / "environ").read_bytes():
                    t = (p / "stat").read_text().rsplit(")", 1)[1].split()
                    total += sum(map(int, t[11:15])) / tick  # with the children it has waited for, as the spare builder's keeper has
            except OSError:
                pass
    return total


ALONE = "PALLADION_DEBRIS_ROW=" + str(os.environ.get("PALLADION_DEBRIS_ROW", os.getpid()))


def others(seconds: float = 0, since=None) -> float:
    """Processors that other programs used over the next `seconds`, or since a former (busy, ours, clock)."""
    if since is None:
        since = (busy(), ours(), time.monotonic())
        time.sleep(seconds)
    return (busy() - since[0] - (ours() - since[1])) / (time.monotonic() - since[2])


def run(command, env=None, **kw) -> str:
    p = subprocess.run([str(c) for c in command], env=env, capture_output=True, text=True, **kw)
    if p.returncode:
        raise SystemExit(f"{' '.join(map(str, command))}: exit {p.returncode}\n{p.stdout[-1500:]}\n{p.stderr[-3000:]}")
    return p.stdout


def package(out: Path, spec: str) -> Path:
    at = out / "packages" / (re.sub(r"[^a-z0-9.]+", "-", spec) + ".pldn")
    if not at.exists():
        at.parent.mkdir(exist_ok=True)
        wire = at.with_suffix(".wire")
        run([sys.executable, HERE / "scene.py", spec, "--wire", wire])
        run([PLD_IR, "build", wire, "-o", at])
        wire.unlink()
    return at


class Daemon:
    """A palladiond of this row's own, with one set of kept pipelines for all rows, and what it held at its most."""

    def __init__(self, out: Path):
        self.runtime = Path(tempfile.mkdtemp(prefix="pld-debris-", dir="/tmp"))
        self.env = {**os.environ, "PALLADION_RUNTIME_DIR": str(self.runtime), "PALLADION_CACHE_DIR": str(out / "cache"),
                    "PALLADION_DAEMON": str(BIN / "palladiond")}
        self.gpu_mb, self.done = 0, threading.Event()
        self.watch = threading.Thread(target=self._watch, daemon=True)

    def _watch(self):
        while LINUX and not self.done.wait(.25):
            got = subprocess.run(["nvidia-smi", "--query-compute-apps=used_memory", "--format=csv,noheader,nounits"], capture_output=True, text=True)
            self.gpu_mb = max([self.gpu_mb, *(int(x) for x in got.stdout.split() if x.isdigit())])

    def __enter__(self):
        self.watch.start()
        return self

    def held(self) -> dict:
        most = 0
        for p in Path("/proc").iterdir() if LINUX else ():
            try:
                if p.name.isdigit() and str(self.runtime).encode() in (p / "cmdline").read_bytes() and os.readlink(p / "exe").endswith("palladiond"):
                    most = max(most, int(re.search(r"VmHWM:\s+(\d+)", (p / "status").read_text())[1]) / 1e3)
            except (OSError, TypeError):
                pass
        return {"daemon_mb": round(most), "gpu_mb": self.gpu_mb}

    def __exit__(self, *_):
        self.done.set()
        subprocess.run([str(BIN / "palladion"), "daemon", "stop"], env=self.env, capture_output=True)
        for _ in range(100):
            if not list(self.runtime.glob("spare-*.sock")):
                break
            time.sleep(.05)
        shutil.rmtree(self.runtime, ignore_errors=True)


class Clocks:
    """The GPU's clock while it had work. The driver lowers it for a GPU that waits, so a frame whose processors are late
    has a slower GPU besides, and a user has that too."""

    def __init__(self, on: bool):
        self.on = on and LINUX
        self.said = ""

    def __enter__(self):
        if self.on:
            self.program = subprocess.Popen(["nvidia-smi", "--query-gpu=clocks.sm,utilization.gpu", "--format=csv,noheader,nounits", "-lms", "100"],
                                            stdout=subprocess.PIPE, text=True)
        return self

    def __exit__(self, *_):
        if self.on:
            self.program.terminate()
            self.said = self.program.communicate()[0]

    def middle(self) -> int:
        seen = [int(a) for a, b in (x.split(", ") for x in self.said.splitlines() if x.count(", ") == 1) if int(b) > 5]
        return int(statistics.median(seen)) if seen else 0


def one(row: str, spec: str, options: dict, out: Path) -> dict:
    steps = options.get("steps", SHARP)
    width, height = SIZES[options.get("size", "1080p")]
    preset = "master-" + options.get("size", "1080p")
    if row == "python":
        with tempfile.TemporaryDirectory(dir=out) as tmp:
            got = [json.loads(run([sys.executable, HERE / "scene.py", spec, "--wire", Path(tmp) / "x.wire"])) for _ in range(3)]
        return {k: statistics.median(g[k] for g in got) for k in got[0]}
    if row == "build":
        with tempfile.TemporaryDirectory(dir=out) as tmp:
            wire, made, took = Path(tmp) / "x.wire", Path(tmp) / "x.pldn", []
            run([sys.executable, HERE / "scene.py", spec, "--wire", wire])
            for _ in range(3):
                t = time.perf_counter()
                run([PLD_IR, "build", wire, "-o", made])
                took.append(time.perf_counter() - t)
            most = resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss / (1e3 if LINUX else 1e6)  # the script's, where that is more
            return {"seconds": statistics.median(took), "bytes": made.stat().st_size, "mb": most}
    at = package(out, spec)
    count = int(spec.split(":")[1].split(",")[0])
    if row in ("cpu", "rate", "held", "passes"):
        many = 12 if row == "cpu" else 24 if row == "passes" else 48 if row == "held" else 200
        clocks = [ROOT / "perf/tools/hold_clocks.sh"] if row == "passes" and LINUX else []
        with Clocks(row != "cpu") as clock:
            got = json.loads(run([*clocks, BIN / "pld-frame-stages", row, at, 10, many, width, height, steps]))
        got["gpu_mhz"] = clock.middle()
        for name in ("node_ns", "node_estimate_ns"):
            if name in got:
                got[name] = {k: statistics.median(v) for k, v in got[name].items()}
        threads = got.pop("threads", None)
        if threads:  # processor time by thread's name, ms a frame
            spent: dict[str, float] = {}
            for t in threads:
                name = re.sub(r"[ 0-9]+$", "", t["name"])
                spent[name] = spent.get(name, 0) + t["ran_ns"] / 1e6 / many
            got.pop("driver_allocations"), got.pop("driver_frees"), got.pop("driver_bytes")
            got["cpu_ms"] = {k: round(v, 3) for k, v in sorted(spent.items(), key=lambda i: -i[1])[:6]}
        return got
    blur = [] if steps == SHARP else ["--shutter-angle", "180"]
    if row == "master":
        with Daemon(out) as d, tempfile.TemporaryDirectory(dir=out) as tmp:
            def make(package):
                t = time.perf_counter()
                e = json.loads(run([BIN / "palladion", "master", package, "--preset", preset, *blur, "--no-cache", "--json",
                                    "--out", Path(tmp) / "v.mp4"], env=d.env))["encode"]
                return {"wall": time.perf_counter() - t, "jobs": e["job_seconds"], "drawn": e["rendered"], "frames": e["frames"],
                        "renderer": e.get("renderer"), "refused": e.get("loop_refused")}
            make(package(out, "copies:10,moving=1,seconds=1"))  # the pipelines and the encoder are up, as in a day's work
            first, again = make(at), make(at)
            return {**{f"first_{k}": v for k, v in first.items()}, "again_wall": again["wall"], "again_jobs": again["jobs"], **d.held()}
    assert row == "preview"
    with Daemon(out) as d, tempfile.TemporaryDirectory(dir=out) as tmp:
        (Path(tmp) / ".git").mkdir()
        script = Path(tmp) / "scene_.py"

        def show(text: str) -> dict:
            script.write_text(f"import sys\nsys.path[:0] = [{str(HERE)!r}]\nfrom scene import debris, spec_of\nimport palladion\n"
                              f"if __name__ == '__main__':\n    palladion.run(debris(spec_of({text!r})))\n")
            t = time.perf_counter()
            p = subprocess.Popen([BIN / "palladion", "preview", script, "--at", "1.5", "--size", f"{width}x{height}", *blur, "--out", Path(tmp) / "o"],
                                 env=d.env, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
            picture, said = None, []
            for line in p.stderr:
                if line.startswith("palladion: frame "):
                    picture = time.perf_counter() - t
                said.append(line)
            if p.wait() or picture is None:
                raise SystemExit(f"preview {text}: exit {p.returncode}\n{''.join(said)}")
            whole, report = time.perf_counter() - t, json.loads((Path(tmp) / "o/report.json").read_text())
            time.sleep(1)  # an author looks; the next builder loads
            return {"picture": picture, "whole": whole, "script": report["builder"]["script_seconds"], "process": report["builder"]["process"],
                    "first_same": report.get("first_frame", {}).get("same"), **{j["job"]: j["seconds"] for j in report["jobs"]}}
        for k in range(2):
            show(f"copies:10,edit={k}")  # the daemon and the spare builder are up
        first = show(spec)
        edits = [show(f"{spec},edit={k}") for k in range(1, 6)]
        moves = [show(f"{spec},edit=move:{k}") for k in range(1, 4)]
        middle = lambda rows, k: statistics.median(r[k] for r in rows if r.get(k) is not None)  # noqa: E731
        return {"first": first["picture"], "first_whole": first["whole"], "edit": middle(edits, "picture"), "edit_whole": middle(edits, "whole"),
                "move": middle(moves, "picture"), "edits": edits, "count": count, **d.held()}


def inner(key: str, out: Path) -> int:
    row, spec, options = json.loads(key)
    waited = time.monotonic()
    while (o := others(2)) > OTHERS:
        if time.monotonic() - waited > 240:
            print(f"debris: other programs use {o:.1f} processors", file=sys.stderr)
            return 75
    since = (busy(), ours(), time.monotonic())
    live = {"value": 0.}  # the daemon ends inside the row, so its time is read while it lives
    if row in ("master", "preview"):
        keep = Daemon.__exit__

        def last(self, *a):
            live["value"] = others(since=since)
            keep(self, *a)
        Daemon.__exit__ = last
    got = one(row, spec, dict(options), out)
    beside = live["value"] if row in ("master", "preview") else others(since=since)
    if beside > OTHERS:
        print(f"debris: other programs used {beside:.1f} processors beside the row", file=sys.stderr)
        return 75
    print("ROW " + json.dumps({"row": row, "spec": spec, **dict(options), "others": round(beside, 2), "load": os.getloadavg()[0], "at": time.strftime("%FT%TZ", time.gmtime()),
                               "boot": Path("/proc/sys/kernel/random/boot_id").read_text()[:8] if LINUX else "", **got}))
    return 0


# ---- all of them ------------------------------------------------------------------------------------------------------

def take(key, out: Path, tries: int = 40) -> dict | None:
    row, spec, options = key
    lock = [ROOT / "tools/measure", *(["--quiet-gpu"] if row in ("rate", "held", "passes", "master", "preview") else [])]
    env = {**os.environ, "PALLADION_DEBRIS_ROW": f"{os.getpid()}-{time.monotonic_ns()}"}
    for k in range(tries):
        p = subprocess.run([*map(str, lock), sys.executable, __file__, "--out", str(out), "--one", json.dumps(key)], env=env, capture_output=True, text=True)
        said = [x[4:] for x in p.stdout.splitlines() if x.startswith("ROW ")]
        if not p.returncode and said:
            return json.loads(said[0])
        busy_ = p.returncode == 75 or "refused" in p.stderr
        print(f"  {label(key)}: {'busy' if busy_ else 'failed'}: {p.stderr.strip().splitlines()[-1][:300] if p.stderr.strip() else p.returncode}", flush=True)
        if not busy_:
            return {"row": row, "spec": spec, **dict(options), "failed": p.stderr[-2500:]}
        time.sleep(20)
    return None


def main() -> int:
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--out", type=Path, required=True)
    a.add_argument("--rows", default="", help="only the rows whose name has this pattern")
    a.add_argument("--takes", type=int, default=1, help="how often each row is wanted in all")
    a.add_argument("--list", action="store_true")
    a.add_argument("--table", action="store_true")
    a.add_argument("--one", help=argparse.SUPPRESS)
    o = a.parse_args()
    o.out = o.out.resolve()
    if o.one:
        return inner(o.one, o.out)
    rows = [k for k in plan() if re.search(o.rows, label(k))]
    if o.list:
        print("\n".join(map(label, rows)))
        return 0
    o.out.mkdir(parents=True, exist_ok=True)
    file = o.out / "rows.jsonl"
    had = [json.loads(x) for x in file.read_text().splitlines()] if file.exists() else []
    if o.table:
        from table import table
        print(table(had))
        return 0
    keyed = lambda r: (r["row"], r["spec"], tuple(sorted((k, r[k]) for k in ("size", "steps") if k in r and (k == "size" or r["row"] != "build"))))  # noqa: E731
    for turn in range(o.takes):
        for key in rows:
            if sum(keyed(r) == key for r in had) > turn:
                continue
            got = take(key, o.out)
            if got is None:
                print(f"  {label(key)}: never quiet", flush=True)
                continue
            had.append(got)
            with file.open("a") as f:
                f.write(json.dumps(got) + "\n")
            print(label(key), "FAILED" if "failed" in got else {k: v for k, v in got.items() if isinstance(v, float) and k not in ("others",)}, flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
