"""Up to how many things of one kind a frame stays cheap, and which clock climbs first (docs/doperpowers/specs/2026-12-11-below-package-design.md, B21).

    tools/env python3 perf/workloads/counts/ladder.py --out DIR            the standard ladder: every kind, sharp and with a film's blur
    tools/env python3 perf/workloads/counts/ladder.py --out DIR --quick    three counts a kind, sharp
    tools/env python3 perf/workloads/counts/ladder.py --out DIR --long     with the counts above the standard ones
    tools/env python3 perf/workloads/counts/ladder.py --out DIR --table    what is there, as Markdown: a summary, then a table a kind

`--kinds`, `--ways` and `--steps` take a part. For each kind of thing (scenes.py, and debris/scene.py's solid objects) the
count goes up in steps, all of them moving and all but one standing, and each step is timed by clocks that are apart:

    author   the script and the build, as `python3 scene.py --build` has them, and the package's size
    frame    pld-frame-stages (perf/workloads/debris/stages.cpp): opening the package; on one thread, describing a frame and
             making of that what the loop draws; the frame loop without an encoder, with the threads' time and the GPU's, and
             again with every frame described beforehand; the GPU's time by pass
    video    `palladion master` as a user runs it, by a daemon that is up: from the package to the finished file

A ladder ends at the first step whose frame takes over --stop milliseconds, or whose script takes over 20 s. The machine's
lock is held (`tools/measure --quiet-gpu`) for --minutes at a time. On a machine where others leave programs on the GPU
that ask nothing of it, `--shared` takes the lock alone. Each row says how many processors other programs used beside it.
DIR/rows.jsonl keeps the rows as they come; a second start goes on where the first ended. A step whose frames don't hold as
many things as its row says, or whose picture is empty or could not be drawn, is no measurement: it says nothing in the
summary, a second start takes it again, and the exit status is 1.

The loop's pace is taken with the GPU's times being read, which orders its queue; a video's is not.

Needs the release build of palladion, palladiond and pld-frame-stages, and the SDK's compiled parts.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import select
import statistics
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path[:0] = [str(HERE.parent / "debris"), str(HERE)]
BIN = ROOT / "build/release/bin"
FRAMES, FIRST = 120, 10  # of a shot, and the first that is timed
AUTHOR_STOP = 20.0       # seconds of a script, past which no longer one is tried

# Milliseconds a frame may take, from the owner's aims by subject (the design, 5): 18,000 frames of an illustrated film in
# 30 s, and of 3D with light and motion blur in 60 s.
BUDGET = {"1": 30 / 18, "film": 60 / 18}


@dataclass(frozen=True)
class Shot:
    kind: str
    count: int
    way: str  # moving | still

    @property
    def name(self) -> str:
        return f"{self.kind}-{self.count}-{self.way}"

    def script(self) -> list[str]:
        if self.kind == "objects":
            return [str(HERE.parent / "debris/scene.py"), f"copies:{self.count},moving={'1' if self.way == 'moving' else 'one'},seconds={FRAMES // 30}"]
        return [str(HERE / "scenes.py"), f"{self.kind}:{self.count}" + (":still" if self.way == "still" else "")]


def kinds() -> dict:
    from scenes import KINDS, Kind

    def objects():
        """Rocks of one mesh each (perf/workloads/debris): 1.28 million triangles in all, whatever their count."""
    return {**KINDS, "objects": Kind(objects, (1000, 4000, 16000), (64000,), True, "holds_3d", what="solid object")}


def plan(a) -> list[tuple[Shot, tuple[str, ...]]]:
    """The shots in the order they are taken, each with the shutters it is drawn under."""
    out = []
    for name, k in kinds().items():
        if a.kinds and name not in a.kinds:
            continue
        counts = tuple(a.counts) or k.counts + (k.more if a.long else ())
        if a.quick and not a.counts and len(counts) > 3:
            counts = (counts[0], counts[len(counts) // 2], counts[-1])
        for way in a.ways:
            for n in counts:
                out.append((Shot(name, n, way), tuple(s for s in a.steps if s == "1" or k.space)))
    return out


# ---- the clocks -------------------------------------------------------------------------------------------------------

class Stages:
    """pld-frame-stages serve: one device for all rows. One that does not answer in time is ended, and the next row has another."""

    def __init__(self, out: Path):
        self.env = {**os.environ, "PALLADION_STAGES_PIPELINES": str(out / "cache/stages")}
        (out / "cache/stages").mkdir(parents=True, exist_ok=True)
        self.log = open(out / "stages.log", "a")
        self.program: subprocess.Popen | None = None

    def ask(self, *line, seconds: float = 90) -> dict:
        if self.program is None or self.program.poll() is not None:
            self.program = subprocess.Popen([BIN / "pld-frame-stages", "serve"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self.log, env=self.env)
        self.program.stdin.write((" ".join(map(str, line)) + "\n").encode())
        self.program.stdin.flush()
        said, until = b"", time.monotonic() + seconds
        while not said.endswith(b"\n"):
            left = until - time.monotonic()
            if left <= 0 or not select.select([self.program.stdout], [], [], left)[0]:
                self.end()
                return {"failed": f"no answer in {seconds:.0f} s"}
            got = os.read(self.program.stdout.fileno(), 1 << 16)
            if not got:
                self.end()
                return {"failed": "pld-frame-stages ended: see stages.log"}
            said += got
        return json.loads(said)

    def end(self):
        if self.program:
            self.program.kill()
            self.program.wait()
            self.program = None

    def close(self):
        if self.program:
            self.program.stdin.close()
            try:
                self.program.wait(60)
            except subprocess.TimeoutExpired:
                self.end()


def author(shot: Shot, out: Path, env: dict) -> dict:
    """What an author waits for before there is a package, and the package."""
    at = out / "packages" / shot.name
    t = time.perf_counter()
    try:
        p = subprocess.run([sys.executable, *shot.script(), "--build", "--out", str(at)], env=env, capture_output=True, text=True, timeout=180)
    except subprocess.TimeoutExpired:
        return {"failed": "the script took over 180 s"}
    wall = time.perf_counter() - t
    made = list(at.glob("*.pldn"))
    if p.returncode or not made:
        why = [x for x in p.stderr.splitlines() if "error" in x.lower()] or p.stderr.splitlines() or [f"exit {p.returncode}"]
        return {"failed": re.sub(r"^\S+scenes?\.py:\d+: ", "", why[0])[:300]}
    report = json.loads((at / "report.json").read_text())
    made[0].rename(at.with_suffix(".pldn"))
    return {"wall_s": wall, "script_s": report["builder"]["script_seconds"], "build_s": sum(j["seconds"] for j in report["jobs"] if j["job"] == "build"),
            "package_mb": at.with_suffix(".pldn").stat().st_size / 1e6}


def covered(package: Path, env: dict) -> float:
    """The share of a picture that is not its commonest colour: 0 says that nothing is drawn."""
    import numpy as np

    with tempfile.TemporaryDirectory() as tmp:
        p = subprocess.run([BIN / "palladion", "render", package, "--frames", "60", "--size", "480x270", "--no-cache", "--out", tmp], env=env, capture_output=True, text=True)
        files = list((Path(tmp) / "frames").glob("*.rgba"))
        if p.returncode or not files:
            return -1.0
        pixels = np.fromfile(files[0], np.uint32)
    _, n = np.unique(pixels, return_counts=True)
    return float(1 - n.max() / n.sum())


def video(package: Path, steps: str, out: Path, env: dict) -> dict:
    file = out / "video.mp4"
    t = time.perf_counter()
    try:
        p = subprocess.run([BIN / "palladion", "master", package, "--preset", "master-1080p", *(["--shutter-steps", "1"] if steps == "1" else []), "--no-cache",
                            "--json", "--out", file], env=env, capture_output=True, text=True, timeout=120)
    except subprocess.TimeoutExpired:
        return {"failed": "no video in 120 s"}
    wall = time.perf_counter() - t
    if p.returncode:
        return {"failed": (p.stderr.strip().splitlines() or [f"exit {p.returncode}"])[-1][:300]}
    e = json.loads(p.stdout)["encode"]
    return {"wall_s": wall, "plan_s": e["plan_seconds"], "job_s": e["job_seconds"], "frames": e["frames"], "drawn": e["rendered"],
            "renderer": e.get("renderer"), "refused": e.get("loop_refused"), "file_mb": file.stat().st_size / 1e6}


def frame(stages: Stages, package: Path, steps: str) -> dict:
    got = stages.ask("ladder", package, FIRST, FRAMES - FIRST - 1, 1920, 1080, steps)
    threads = got.pop("threads", None)
    for k in ("driver_allocations", "driver_frees", "driver_bytes"):
        got.pop(k, None)
    got["processors"] = os.cpu_count()
    if threads:  # processor time by thread's name, ms a frame
        spent: dict[str, float] = {}
        for t in threads:
            name = re.sub(r"[ 0-9]+$", "", t["name"])
            spent[name] = spent.get(name, 0) + t["ran_ns"] / 1e6 / got["frames"]
        got["cpu_ms"] = {k: round(v, 4) for k, v in sorted(spent.items(), key=lambda i: -i[1])[:6]}
    return got


# ---- all of them, under the lock ---------------------------------------------------------------------------------------

def key(r: dict) -> tuple:
    return r["row"], r["kind"], r["count"], r["way"], r.get("steps", "")


def ended(rows: dict, shot: Shot, steps: str, below: list[int], stop: float) -> bool:
    """Whether a step below this one was already too slow, or was refused."""
    for n in below:
        made = rows.get(("author", shot.kind, n, shot.way, ""), {})
        drawn = rows.get(("frame", shot.kind, n, shot.way, steps), {}) if steps else {}
        if made.get("script_s", 0) > AUTHOR_STOP or "failed" in made or "failed" in drawn or drawn.get("frame_ms", 0) > stop:
            return True
    return False


def inner(a) -> int:
    from measure import Daemon, busy, others, ours

    out, until = a.out, time.monotonic() + 60 * a.minutes
    rows = read(out)
    shots = plan(a)
    below = lambda s: [t.count for t, _ in shots if (t.kind, t.way) == (s.kind, s.way) and t.count < s.count]  # noqa: E731
    file = (out / "rows.jsonl").open("a")

    def now() -> tuple:
        return busy(), ours(), time.monotonic()

    def keep(row: str, shot: Shot, got: dict, since: tuple, **more):
        said = {"row": row, "kind": shot.kind, "count": shot.count, "way": shot.way, **more, "others": round(others(since=since), 1),
                "at": time.strftime("%FT%TZ", time.gmtime()), **got}
        rows[key(said)] = said
        file.write(json.dumps(said) + "\n")
        file.flush()
        numbers = " ".join(f"{k}={v:.4g}" for k, v in got.items() if isinstance(v, float) and k in ("script_s", "package_mb", "covered", "describe_ms", "make_ms", "frame_ms", "gpu_ms", "wall_s"))
        print(f"{row} {shot.name} {more.get('steps', '')}: {got.get('failed') or numbers}", flush=True)

    with Daemon(out) as d:
        env = {**d.env, "PALLADION_DAEMON_IDLE_EXIT": "300"}
        warm = [Shot(k, n, "moving") for k, n in (("shapes", 64), ("cards", 4), ("films", 4), ("surfaces", 4))]
        for s in warm:  # the first script also reads the SDK into the machine's memory
            if not (out / f"packages/{s.name}.pldn").exists() and "failed" in (got := author(s, out, env)):
                raise SystemExit(f"{s.name}, for warming up: {got['failed']}")
        # The packages first, one at a time, the small ones first: a script that takes long has no larger one after it.
        for s in sorted((s for s, _ in shots), key=lambda s: s.count):
            if ("author", *key_of(s), "") not in rows and not ended(rows, s, "", below(s), a.stop):
                since = now()
                keep("author", s, author(s, out, env), since)
            if time.monotonic() > until:
                return 0
        stages = Stages(out)
        for s in warm:  # the pipelines and the encoder are up, as in a day's work
            for steps in a.steps:
                if steps == "1" or kinds()[s.kind].space:
                    if "failed" in (got := video(out / f"packages/{s.name}.pldn", steps, out, env)):
                        raise SystemExit(f"{s.name}, for warming up: {got['failed']}")
        for shot, all_steps in shots:
            package = out / "packages" / f"{shot.name}.pldn"
            for steps in all_steps:
                if not package.exists() or ended(rows, shot, steps, below(shot), a.stop):
                    continue
                if (before := rows.get(("frame", *key_of(shot), steps))) is None or wrong(before):
                    since = now()
                    got = frame(stages, package, steps)
                    if steps == all_steps[0]:
                        got["covered"] = covered(package, env)
                    keep("frame", shot, got, since, steps=steps)
                if ("video", *key_of(shot), steps) not in rows:
                    since = now()
                    keep("video", shot, video(package, steps, out, env), since, steps=steps)
                if time.monotonic() > until or (out / "stop").exists():
                    stages.close()
                    return 0
        stages.close()
    (out / "whole").touch()
    return 0


def key_of(s: Shot) -> tuple:
    return s.kind, s.count, s.way


def read(out: Path) -> dict:
    file = out / "rows.jsonl"
    return {key(r): r for r in map(json.loads, file.read_text().splitlines())} if file.exists() else {}


# ---- what the rows say ------------------------------------------------------------------------------------------------

CLOCKS = {"describe": "describing", "make": "preparing what the loop draws", "rest": "the threads' other work", "gpu": "the GPU"}


def plan_ms(f: dict) -> float:
    """What the plan of a long video adds to each of its frames: `palladion master` describes every frame once on all
    processors before the loop does. From the time of one thread and how much the loop's threads slow one another; a short
    video's own plan says little of it, since the first frame of each worker's block has everything in it."""
    alone = f["describe_ms"] + f["make_ms"]
    return f["describe_ms"] * max(1.0, f["loop_describe_ms"] / alone if alone else 1.0) / f.get("processors", 16)


def cost(f: dict) -> float:
    """What a frame adds to a long video, in milliseconds: the plan's description and then the loop."""
    return f["frame_ms"] + plan_ms(f)


def threads_ms(f: dict) -> dict[str, float]:
    """The processors' time in the loop for one frame, by what it goes to."""
    describe = f["loop_describe_ms"] * f["describe_ms"] / ((f["describe_ms"] + f["make_ms"]) or 1)
    return {"describe": describe, "make": f["loop_describe_ms"] - describe, "rest": max(0.0, f.get("cpu_ms", {}).get("pool", 0) - f["loop_describe_ms"])}


def clocks(f: dict) -> dict[str, float]:
    """The same if each clock were the only one: the processors' work is shared by the loop's threads."""
    each = {k: v / f["pool"] for k, v in threads_ms(f).items()}
    return {**each, "describe": each["describe"] + plan_ms(f), "gpu": f["gpu_ms"]}


def wrong(r: dict) -> str:
    """Why a frame row is no measurement of what it says."""
    k = kinds()[r["kind"]]
    if "failed" in r:
        return ""
    if r.get("covered", 1) <= 0:
        return "its picture is empty" if r["covered"] == 0 else "its picture could not be drawn"
    want = k.drawings(r["count"], r["way"] == "moving")
    return "" if r[k.holds] == want else f"a frame holds {r[k.holds]:g} of them, not {want}"


def text(v, digits: int = 2) -> str:
    if v is None:
        return "–"
    if isinstance(v, str):
        return v
    return "0" if abs(v) < .005 else f"{v:,.0f}" if abs(v) >= 100 else f"{v:.{digits}g}" if abs(v) < 10 else f"{v:.0f}"


def lines(head: list[str], body: list[list]) -> list[str]:
    return ["| " + " | ".join(head) + " |", "|" + "---|" * len(head), *("| " + " | ".join(map(text, b)) + " |" for b in body)]


def crossing(steps: list[tuple[int, float]], limit: float) -> str:
    """Up to which count a cost stays under a limit, between two steps by a straight line in the logarithms."""
    from math import exp, log

    if not steps:
        return "–"
    if steps[0][1] > limit:
        return f"over at {steps[0][0]:,}"
    for (a, u), (b, w) in zip(steps, steps[1:]):
        if w > limit:
            at = exp(log(a) + (log(limit) - log(max(u, 1e-6))) / (log(w) - log(max(u, 1e-6))) * (log(b) - log(a)))
            digits = 10 ** max(0, len(str(int(at))) - 2)
            return f"{int(at / digits) * digits:,}"
    return f"{steps[-1][0]:,} or more"


def table(out: Path) -> tuple[str, bool]:
    rows, all_kinds = read(out), kinds()
    summary, authors, tables, bad, beside = [], [], [], [], []
    for kind, k in all_kinds.items():
        counts = sorted({r["count"] for r in rows.values() if r["kind"] == kind})
        if not counts:
            continue
        tables += ["", f"### {kind}", "", f"{' '.join(k.make.__doc__.split())}", ""]
        body = []
        for way in ("moving", "still"):
            made = [(n, a) for n in counts if (a := rows.get(("author", kind, n, way, "")))]
            for n, a in made:
                drawn = [r for x in ("1", "film") if (r := rows.get(("frame", kind, n, way, x)))]
                if a["others"] > 3:
                    beside.append(f"{kind} {n} {way}'s script")
                body.append([f"{n:,}", way, *((f"not built: {a['failed'][:160]}", None, None) if "failed" in a else (a["script_s"], a["build_s"], a["package_mb"])),
                             next((r["open_ms"] for r in drawn if "open_ms" in r), None), next((f"{r['covered']:.0%}" for r in drawn if r.get("covered", -1) >= 0), None)])
            authors += waits(kind, way, [(n, a) for n, a in made if "failed" not in a])
        tables += lines(["count", "", "script, s", "build, s", "package, MB", "open, ms", "picture covered"], body)
        body = []
        for way in ("moving", "still"):
            for steps in ("1", "film"):
                rungs = []
                for n in counts:
                    f, v = rows.get(("frame", kind, n, way, steps)), rows.get(("video", kind, n, way, steps))
                    if not f:
                        continue
                    if max(f["others"], v["others"] if v else 0) > 3:
                        beside.append(f"{kind} {n} {way} {steps}")
                    if why := wrong(f):
                        bad.append(f"{kind} {n} {way} {steps}: {why}")
                        body.append([f"{n:,}", way, "sharp" if steps == "1" else "blur", f"not a measurement: {why}"] + [None] * 12)
                        continue
                    if "failed" in f:
                        body.append([f"{n:,}", way, "sharp" if steps == "1" else "blur", f"not drawn: {f['failed'][:160]}"] + [None] * 12)
                        rungs.append((n, None, v))
                        continue
                    top = sorted(f.get("pass_us", {}).items(), key=lambda i: -i[1][0])[:2]
                    all_us = sum(x[0] for x in f.get("pass_us", {}).values()) or 1
                    whole = None if not v or "failed" in v else v["wall_s"] * 1000 / v["frames"]
                    body.append([f"{n:,}", way, "sharp" if steps == "1" else "blur", f["describe_ms"], f["make_ms"], f["loop_describe_ms"], f["write_ms"], f["place_ms"] + f["encode_ms"],
                                 f.get("cpu_ms", {}).get("pool"), f["gpu_ms"], f["frame_ms"], f["held_frame_ms"], plan_ms(f), whole,
                                 None if whole is None else max(0.0, v["frames"] * (whole - cost(f))),
                                 ", ".join(f"`{name}` {us[0] / all_us:.0%}" for name, us in top)
                                 + ("" if not v or v.get("renderer") in (None, "loop") else f"; the video by the {v['renderer']} renderer")])
                    rungs.append((n, f, v))
                summary += judge(kind, k, way, steps, rungs)
        tables += ["", *lines(["count", "", "", "describe", "make", "both, in the loop", "write, by the wall", "record, by the wall", "threads in all", "GPU", "a frame", "described before", "a long plan", "the video", "beside its frames", "the largest passes"], body)]
    head = [f"Milliseconds a frame adds to a long video at 1080p: the plan's description and the loop. The budget is {BUDGET['1']:.2f} ms sharp and {BUDGET['film']:.2f} "
            "with a film's blur. The last four columns are microseconds of one processor in the loop, or of the GPU, for one thing more.", ""]
    head += lines(["kind", "", "", "within the budget up to", "twice its smallest at", "what limits it there", "describe", "prepare", "threads' other work", "GPU"], summary)
    head += ["", "What an author waits for before there is a package. The last three columns are for one thing more.", ""]
    head += lines(["kind", "", "the script takes 1 s at", "at the most", "script, ms", "build, ms", "package, kB"], authors)
    if beside:
        head += ["", f"Beside more than three processors' work of other programs: {', '.join(beside[:40])}."]
    if bad:
        head += ["", "**Not measurements:** " + "; ".join(bad)]
    return "\n".join(head + tables), bool(bad)


def waits(kind: str, way: str, made: list) -> list[list]:
    """The row of one ladder's scripts and builds."""
    if not made:
        return []
    n, last = made[-1]
    slope = [None] * 3
    if len(made) > 1:
        m, a = made[-2]
        slope = [1000 * (last[c] - a[c]) / (n - m) for c in ("script_s", "build_s", "package_mb")]
    return [[kind, way, crossing([(n, a["script_s"]) for n, a in made], 1.0), f"{text(last['script_s'])} s at {n:,}", *slope]]


def judge(kind: str, k, way: str, steps: str, rungs: list) -> list[list]:
    """The summary's row of one ladder."""
    if not rungs:
        return []
    good = [(n, f, v) for n, f, v in rungs if f]
    label = [kind, way, "sharp" if steps == "1" else "blur"]
    refused = next((n for n, f, _ in rungs if not f), None)
    if not good:
        return [label + [f"not drawn at {refused:,}"] + [None] * 6]
    costs = [(n, cost(f)) for n, f, _ in good]
    within = crossing(costs, BUDGET[steps])
    if refused and within.endswith("more"):
        within = f"{good[-1][0]:,}; not drawn at {refused:,}"
    double = crossing(costs, 2 * costs[0][1])
    # At the first step over the budget, or else the last one: the largest clock, and whether it explains the frame.
    at = next((g for g in good if cost(g[1]) > BUDGET[steps]), good[-1])
    each, whole = clocks(at[1]), cost(at[1])
    first = max(each, key=each.get)
    why = f"{CLOCKS[first]}, {text(each[first])} of {text(whole)} ms at {at[0]:,}"
    if each[first] < .5 * whole:
        why = f"no one clock: {why}"
    slope = [None] * 4
    if len(good) > 1:
        (a, f, _), (b, g, _) = good[-2:]
        low, high = ({**threads_ms(x), "gpu": x["gpu_ms"]} for x in (f, g))
        slope = [1000 * (high[c] - low[c]) / (b - a) for c in CLOCKS]
    return [label + [within, double, why, *slope]]


def main() -> int:
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--out", type=Path, required=True)
    a.add_argument("--kinds", nargs="+", default=[])
    a.add_argument("--counts", nargs="+", type=int, default=[], help="of --kinds, in place of the ladder's own")
    a.add_argument("--ways", nargs="+", default=["moving", "still"], choices=("moving", "still"))
    a.add_argument("--steps", nargs="+", default=["1", "film"], choices=("1", "film"), help="1: sharp; film: what a finished video has of itself")
    a.add_argument("--quick", action="store_true", help="three counts a kind, sharp")
    a.add_argument("--long", action="store_true", help="the larger counts too")
    a.add_argument("--stop", type=float, default=12, help="a ladder ends past a frame of so many milliseconds")
    a.add_argument("--minutes", type=float, default=12, help="how long the machine is held at once")
    a.add_argument("--shared", action="store_true", help="hold the lock without asking that nobody else have a program on the GPU")
    a.add_argument("--table", action="store_true")
    a.add_argument("--inner", action="store_true", help=argparse.SUPPRESS)
    o = a.parse_args()
    o.out = o.out.resolve()
    if o.quick:
        o.steps = ["1"]
    if o.inner:
        return inner(o)
    if not o.table:
        o.out.mkdir(parents=True, exist_ok=True)
        (o.out / "whole").unlink(missing_ok=True)
        begun = time.monotonic()
        while not (o.out / "whole").exists() and not (o.out / "stop").exists():
            rc = subprocess.run([str(ROOT / "tools/measure"), *([] if o.shared else ["--quiet-gpu"]), sys.executable, __file__, *sys.argv[1:], "--inner"],
                                env={**os.environ, "PALLADION_DEBRIS_ROW": f"{os.getpid()}"}).returncode
            if rc:
                return rc
        print(f"took {time.monotonic() - begun:.0f} s, with the waits for the machine", file=sys.stderr)
    said, bad = table(o.out)
    print(said)
    return int(bad)


if __name__ == "__main__":
    sys.exit(main())
