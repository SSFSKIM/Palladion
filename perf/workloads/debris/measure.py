"""What many 3D objects cost, from the Python script to finished frames (scene.py's fields of debris).

    tools/env python3 perf/workloads/debris/measure.py --out DIR [--fields SPEC... [--sizes 1080p 4k] [--steps 1 8 8v]] [--rows REGEX] [--takes 3] [--list]
    tools/env python3 perf/workloads/debris/measure.py --out DIR --table

Every row is one measurement of one field. The machine's lock is held (`tools/measure --quiet-gpu`) for one row at a
time (--minutes N: for as many as begin within N), so that other sessions' runs come between them, and the packages are
made before it is asked for. A row that met another program's work on
the CPU (over half a processor), or on the GPU, is taken again and never recorded. DIR/rows.jsonl keeps the rows; a
second start goes on where the first ended, and a file DIR/stop ends the first after its row. --table prints what is there as Markdown. Needs the release build of
palladion, palladiond, pld-ir, pld-scene, pld-frame-stages and the SDK's compiled parts.

    seen       of a field that is all round the camera: how many rocks are outside the picture, hidden and seen
    python     the script: its nodes and its wire (scene.py --wire), its memory
    build      pld-ir build: the package from the wire, its bytes and the build's memory
    describe   pld-scene describe over the whole shot, as the plan of a video does it, on 1, 2 and all threads
    cpu        pld-frame-stages cpu: opening, describing, hashing, preparing, on one thread
    rate       the frame loop with no encoder, every picture drawn; its threads, its GPU
    held       the same with every frame described and prepared before the clock starts, the GPU's clocks held at their most
    passes     the GPU time of each pass, the clocks held too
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
SHARP, BLUR, VIEWS = "1", "8", "8v"  # one step; eight plain steps; two views, as finished videos have it since the 48th
SHUTTER = {SHARP: ["--shutter-steps", "1"], BLUR: ["--shutter-steps", "8"], VIEWS: ["--shutter-angle", "180"]}  # of `palladion`
WARM = "copies:10,moving=1,seconds=1"
OTHERS = .5  # processors that other programs may use beside a row


def allowed(row: str) -> float:
    """The same for one row: the GPU's own time of each pass, at clocks that are held, doesn't hear of a build beside it."""
    return 1e3 if row == "passes" else OTHERS


def plan(fields: list[str] = [], sizes: tuple = ("1080p",), steps: tuple = (SHARP, BLUR)) -> list[tuple]:
    """(row, field, options), in the order they are taken: what the first conclusions need comes first. Of `fields`
    alone, at `sizes` and with `steps`, where there are any."""
    rows: list[tuple] = []

    def some(spec: str, names: str, sizes=("1080p",), steps=(SHARP, BLUR)):
        for name in names.split():
            if name in ("python", "build", "seen"):
                rows.append((name, spec, {}))
            elif name in ("cpu", "describe"):
                rows.extend((name, spec, {"steps": s}) for s in steps if name == "cpu" or s != VIEWS)
            elif name == "preview":
                rows.extend((name, spec, {"steps": SHARP, "size": z}) for z in sizes)
            else:
                rows.extend((name, spec, {"steps": s, "size": z}) for z in sizes for s in steps)

    def whole(spec: str):
        some(spec, "python build cpu describe rate held passes master preview")

    if fields:
        for spec in fields:
            some(spec, "python build cpu describe rate held passes master preview", sizes=sizes, steps=steps)
        return list(dict.fromkeys((r, s, tuple(sorted(o.items()))) for r, s, o in rows))
    drawn = "build rate passes"
    for count in (4000, 16000):
        whole(f"copies:{count},moving=1")
        whole(f"distinct:{count},moving=1")
        some(f"copies:{count},moving=1", "rate passes master", sizes=("4k",))
    # What moves.
    for moving in ("moving=0,camera=moves", "moving=one"):
        whole(f"copies:16000,{moving}")
    some("copies:16000,moving=0.1", "build describe rate master")
    # The most objects, and different meshes.
    whole("copies:64000,moving=1")
    whole("distinct:64000,moving=1")
    whole("copies:64000,moving=0,camera=moves")
    some("copies:64000,moving=1", "rate passes master", sizes=("4k",))
    # Most of the field unseen: whole, without what is outside the picture, and without what is hidden too; and none of it seen.
    for count in (16000, 64000):
        some(f"copies:{count},moving=1,view=inside", "seen")
        for drop in ("", ",drop=outside", ",drop=unseen"):
            whole(f"copies:{count},moving=1,view=inside{drop}")
    some("copies:16000,moving=1,camera=away", "build cpu " + drawn)
    # The floor, and the same objects with fewer and more triangles.
    some("copies:10,moving=1", "build describe rate passes master preview")
    some("copies:10,moving=1", "rate passes", sizes=("4k",))
    whole("copies:1000,moving=1")
    for spec in ("copies:16000,moving=1,triangles=320000", "copies:16000,moving=1,triangles=5120000", "copies:10,moving=1,triangles=5120000"):
        some(spec, drawn, sizes=("1080p", "4k"))
    some("copies:16000,moving=1,glass=0.3", "build cpu " + drawn)
    for count in (1000, 4000, 16000):  # around the one mesh of two million triangles
        some(f"mixed:{count},moving=1", drawn)
    some("copies:16000,moving=1,camera=moves", "build describe rate")
    some("copies:16000,moving=1,handles=1", "python")
    # From two views, as a finished video is drawn, on both sides of the most draws that takes (view3d/shutter.h, kCodedDraws = 30,720).
    for spec in ("copies:16000,moving=1", "copies:30000,moving=1,triangles=600000", "copies:31000,moving=1,triangles=620000"):
        some(spec, "build cpu rate held passes master", steps=(VIEWS,))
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


def file_name(spec: str) -> str:
    return re.sub(r"[^a-z0-9.]+", "-", spec)


def package(out: Path, spec: str) -> Path:
    at = out / "packages" / (file_name(spec) + ".pldn")
    if not at.exists():
        at.parent.mkdir(exist_ok=True)
        hidden(out, spec)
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


SEEN_AT = range(10, 211, 10)  # the frames that say which rocks are seen


def hidden(out: Path, spec: str) -> dict:
    """Which rocks of a field that is whole no picture shows, by the entity ids of its pictures at twice the size, which
    scene.py's drop=unseen reads from $DEBRIS_SEEN. For any other field nothing."""
    if "drop=unseen" not in spec:
        return {}
    whole = spec.replace(",drop=unseen", "")
    file = out / "seen" / (file_name(whole) + ".json")
    os.environ["DEBRIS_SEEN"] = str(file)
    if file.exists():
        return json.loads(file.read_text())
    import numpy as np

    count = int(spec.split(":")[1].split(",")[0])
    at = package(out, whole)
    with Daemon(out) as d, tempfile.TemporaryDirectory(dir=out) as tmp:
        run([BIN / "palladion", "render", at, "--entity", "--no-cache", "--frames", ",".join(map(str, SEEN_AT)), "--size", "3840x2160", "--out", tmp], env=d.env)
        shown: set[int] = set()
        pixels = []
        for f in sorted((Path(tmp) / "frames").glob("*.entity")):
            ids = np.fromfile(f, np.uint32)
            shown |= set(np.unique(ids).tolist())
            pixels.append(ids)
        shown.discard(0)
        some = [int(np.flatnonzero(pixels[0] == e)[0]) for e in np.unique(pixels[0])[1:][::97]]
        said = json.loads(run([BIN / "palladion", "pick", at, "--frame", SEEN_AT[0], "--size", "3840x2160",
                               *(x for i in some for x in ("--at", f"{i % 3840},{i // 3840}"))], env=d.env))
        first = {p["entity"] - int(p["key"].split("-")[1]) for p in said["picked"]}
        if len(first) != 1:
            raise SystemExit("debris: the rocks' entity ids are not in their order")
    seen = {e - first.copy().pop() for e in shown}
    file.parent.mkdir(exist_ok=True)
    file.write_text(json.dumps({"unseen": [i for i in range(count) if i not in seen], "covered": float(np.mean([np.mean(p != 0) for p in pixels]))}))
    return json.loads(file.read_text())


def seen(out: Path, spec: str) -> dict:
    """How many rocks are outside, hidden and seen, and how far the pictures without the first two are from the whole ones."""
    import numpy as np

    got = hidden(out, spec + ",drop=unseen")
    count = int(spec.split(":")[1].split(",")[0])
    kept = {}
    with Daemon(out) as d, tempfile.TemporaryDirectory(dir=out) as tmp:
        for drop in ("", ",drop=outside", ",drop=unseen"):
            at = Path(tmp) / f"{drop[6:]}-"
            run([BIN / "palladion", "render", package(out, spec + drop), "--no-cache", "--frames", "35,105,185", "--size", "1920x1080", "--out", at], env=d.env)
            frames = [np.fromfile(f, np.uint8).reshape(-1, 4) for f in sorted((at / "frames").glob("*.rgba"))]
            with tempfile.TemporaryDirectory(dir=out) as wire:
                kept[drop] = (frames, json.loads(run([sys.executable, HERE / "scene.py", spec + drop, "--wire", Path(wire) / "x"]))["objects"])
    differ = lambda drop: float(np.mean([np.mean((a != b).any(1)) for a, b in zip(kept[""][0], kept[drop][0], strict=True)]))  # noqa: E731
    inside, shown = kept[",drop=outside"][1], kept[",drop=unseen"][1]
    return {"outside": count - inside, "hidden": inside - shown, "seen": shown, "covered": got["covered"],
            "pixels_other_without_outside": differ(",drop=outside"), "pixels_other_without_unseen": differ(",drop=unseen")}


def one(row: str, spec: str, options: dict, out: Path) -> dict:
    steps = options.get("steps", SHARP)
    width, height = SIZES[options.get("size", "1080p")]
    preset = "master-" + options.get("size", "1080p")
    if row == "seen":
        return seen(out, spec)
    hidden(out, spec)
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
    if row == "describe":  # by one thread, by as many as a plan of 240 frames has today, and by all
        got, frames = {}, 240 if int(re.search(r":(\d+)", spec)[1]) <= 16000 else 48
        for threads, block in ((1, 1), (2, frames // 2), (os.cpu_count(), 8 if frames > 48 else 3)):
            d = json.loads(run([BIN / "pld-scene", "describe", at, "--steps", steps, "--frames", f"0:{frames}", "--threads", threads, "--block", block,
                                *(["--shutter-angle", "180"] if steps != SHARP else [])]))
            got |= {f"cpu_ms_{threads}": d["cpu_ms_per_frame"], f"wall_ms_{threads}": d["wall_ms"] / frames}
            if threads == 1:
                got |= {"advance_ms": d["advance_ms"], "varies_ms": d["varies_ms"]}
        return got
    if row in ("cpu", "rate", "held", "passes"):
        many = 12 if row == "cpu" else 24 if row == "passes" else 48 if row == "held" else 200
        clocks = [ROOT / "perf/tools/hold_clocks.sh"] if row in ("held", "passes") and LINUX else []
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
    blur = SHUTTER[steps]
    if row == "master":
        with Daemon(out) as d, tempfile.TemporaryDirectory(dir=out) as tmp:
            def make(package):
                t = time.perf_counter()
                e = json.loads(run([BIN / "palladion", "master", package, "--preset", preset, *blur, "--no-cache", "--json",
                                    "--out", Path(tmp) / "v.mp4"], env=d.env))["encode"]
                return {"wall": time.perf_counter() - t, "plan": e["plan_seconds"], "jobs": e["job_seconds"], "drawn": e["rendered"], "frames": e["frames"],
                        "renderer": e.get("renderer"), "refused": e.get("loop_refused")}
            make(package(out, WARM))  # the pipelines and the encoder are up, as in a day's work
            first, again = make(at), make(at)
            return {**{f"first_{k}": v for k, v in first.items()}, "again_wall": again["wall"], "again_plan": again["plan"], **d.held()}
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


def quiet(seconds: float, most: float) -> float | None:
    """What other programs use, once it is little; None if it is not within `seconds`."""
    waited = time.monotonic()
    while (o := others(2)) > most:
        if time.monotonic() - waited > seconds:
            return None
    return o


def inner(keys: list, out: Path, minutes: float) -> int:
    """Under the lock: rows, one after another, for so long. Each row's line is printed once no other program has been
    beside it, on the processors or the GPU (perf/tools/mark.sh --edge, between two of them)."""
    live = {"value": None}  # the daemon ends inside the row, so its time is read while it lives
    keep = Daemon.__exit__

    def last(self, *a):
        live["value"] = others(since=since)
        keep(self, *a)
    Daemon.__exit__ = last
    begun = time.monotonic()
    for n, (row, spec, options) in enumerate(keys):
        if n and time.monotonic() - begun > 60 * minutes or (out / "stop").exists():
            break
        if quiet(20, allowed(row)) is None:
            print("debris: other programs use the processors", file=sys.stderr)
            return 75
        since, live["value"] = (busy(), ours(), time.monotonic()), None
        said = {"row": row, "spec": spec, **dict(options), "load": os.getloadavg()[0], "at": time.strftime("%FT%TZ", time.gmtime()),
                "boot": Path("/proc/sys/kernel/random/boot_id").read_text()[:8] if LINUX else ""}
        try:
            got = one(row, spec, dict(options), out)
        except SystemExit as e:
            got = {"failed": str(e)[-2500:]}
        beside = live["value"] if live["value"] is not None else others(since=since)
        edge = subprocess.run([ROOT / "perf/tools/mark.sh", "--edge"], capture_output=True, text=True)
        if beside > allowed(row) or edge.returncode:
            print(f"debris: beside {label((row, spec, options))}: {beside:.1f} processors; {edge.stderr.strip()}", file=sys.stderr)
            continue
        print("ROW " + json.dumps({**said, "others": round(beside, 2), **got}), flush=True)
    return 0


# ---- all of them ------------------------------------------------------------------------------------------------------

def take(keys: list, out: Path, minutes: float) -> list[dict]:
    env = {**os.environ, "PALLADION_DEBRIS_ROW": f"{os.getpid()}-{time.monotonic_ns()}"}
    p = subprocess.run([str(ROOT / "tools/measure"), "--quiet-gpu", sys.executable, __file__, "--out", str(out), "--minutes", str(minutes),
                        "--hold", json.dumps(keys)], env=env, capture_output=True, text=True)
    for line in p.stderr.splitlines():
        if line.startswith("debris:") or "refused" in line:
            print("  " + line[:300], flush=True)
    return [json.loads(x[4:]) for x in p.stdout.splitlines() if x.startswith("ROW ")]


def main() -> int:
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--out", type=Path, required=True)
    a.add_argument("--rows", default="", help="only the rows whose name has this pattern")
    a.add_argument("--fields", nargs="+", default=[], metavar="SPEC", help="these fields and not the list below")
    a.add_argument("--sizes", nargs="+", default=["1080p"], choices=SIZES, help="of --fields")
    a.add_argument("--steps", nargs="+", default=[SHARP, BLUR], choices=SHUTTER, help="of --fields")
    a.add_argument("--takes", type=int, default=1, help="how often each row is wanted in all")
    a.add_argument("--list", action="store_true")
    a.add_argument("--table", action="store_true")
    a.add_argument("--minutes", type=float, default=0, help="rows go on beginning for so long under one hold; 0: one row a hold")
    a.add_argument("--hold", help=argparse.SUPPRESS)
    o = a.parse_args()
    o.out = o.out.resolve()
    if o.hold:
        return inner([(r, s, tuple(map(tuple, x))) for r, s, x in json.loads(o.hold)], o.out, o.minutes)
    rows = [k for k in plan(o.fields, tuple(o.sizes), tuple(o.steps)) if re.search(o.rows, label(k))]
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
    without = tried = 0  # holds that gave nothing
    while without < 200 and not (o.out / "stop").exists():
        left = [k for turn in range(o.takes) for k in rows if sum(keyed(r) == k for r in had) <= turn]
        if not left:
            break
        if o.minutes == 0:
            left = left[tried % len(left):][:1]  # one that met another program's work waits for the others
        for row, spec, _ in left:
            if row not in ("python", "build", "seen") and "drop=unseen" not in spec:  # which needs the GPU, so the lock
                package(o.out, spec)
                if row == "master":
                    package(o.out, WARM)
        quiet(1200, max(allowed(r) for r, *_ in left))  # so that nobody waits at the lock while this waits for a build to end
        got = take(left, o.out, o.minutes)
        tried = 0 if got else tried + 1
        without = 0 if got else without + 1
        with file.open("a") as f:
            for r in got:
                had.append(r)
                f.write(json.dumps(r) + "\n")
                print(label(keyed(r)), f"FAILED: {r['failed'][-300:]}" if "failed" in r else
                      " ".join(f"{k}={v:.4g}" for k, v in r.items() if isinstance(v, float) and k not in ("others", "load")), flush=True)
        if not got:
            time.sleep(20)
    return 0


if __name__ == "__main__":
    sys.exit(main())
