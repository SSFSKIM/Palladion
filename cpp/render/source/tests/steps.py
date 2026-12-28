"""Which executor should draw a Mac's whole frames, the front passes on the GPU or the CPU's records? See video.md.

    tools/measure python3 -u cpp/render/source/tests/steps.py DIRECTORY [--minutes 38]    # on the Mac, with nothing beside it
    python3 -u cpp/render/source/tests/steps.py DIRECTORY --films recap_native painted --frames 60    # a check, anywhere

It writes steps.json and steps.txt there, again after every film, so that what a time limit cuts off costs no more than the
film that it falls in."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import shutil
import signal
from statistics import median
import subprocess
import sys
import tempfile
import time

import rate
import video

ROOT = rate.ROOT
sys.path.insert(0, str(ROOT))
from perf.c11 import renderer_quality, suite  # noqa: E402

ARMS = {"front": "coverage2d.front", "records": "coverage2d.records"}
HERE = Path(__file__).resolve().parent


def unseen(shot, of=""):
    return f"perf/c11/unseen/{shot}/scene.py" + (f"#{of}" if of else "")


# Drawn in flight, as a video, and each a kind of frame that the choice may turn on: its script (none: the library's; #SHOT: that
# one of a film), what it is told, the first frame of its stretch and how many frames that has at most (0: to its end).
FILMS = {
    "linearity_native": (None, {}, 0, 0),  # a plot and few strokes, held for long: the lightest frames
    "recap_native": (None, {}, 0, 0),  # a page of text
    "projectile_native": (None, {}, 0, 0),  # a diagram that moves in every frame
    "illustration": (None, {}, 0, 0),  # ten thousand solid paths: many edges, little depth
    "raindrop": (None, {}, 900, 600),  # up to 2,400 small draws, the most of the library's flat shots
    "orbits": (unseen("1/orbits"), {}, 1200, 600),  # an unseen shot: a few large layers that move under solids
    "painted": (HERE / "painted.py", dict(LAYERS="12"), 120, 300),  # soft edges and grain, twelve layers deep
    "painted_24": (HERE / "painted.py", dict(LAYERS="24", PUSH="1"), 120, 300),  # twice as deep, and every layer grows
    "volume": (None, {}, 300, 600),  # a few words over a 3D view, which keeps the GPU busy itself
}
# And these as pictures alone, for the figures of many kinds of frame: the library's other flat shots, those that nobody tuned
# either executor on, and an illustrated film over a costly 3D view.
UNSEEN = [f"1/{n}" for n in ("accumulation", "fourier", "vector_spaces", "ivt", "kirchhoff", "forces", "rotation")] + [
    f"2/{n}" for n in ("riemann_sums", "graphs", "computing_limits", "asymptotes", "1d_motion", "atom_spectra", "molarity_representations",
                       "properties_k")] + ["1/cats#trick"]
SIZES = {1080: (1920, 1080), 2160: (3840, 2160)}
SECONDS = 5  # that a run in flight should last
FILE_SECONDS = 3.5  # and a finished file
PICTURES = 12, 4  # frames of a film, laps
STILLS = 4, 3  # the same of a shot whose pictures alone are drawn
ENCODER_NS = {1080: 2.9e6, 2160: 10e6}  # a picture of the M2 Pro's (docs/doperpowers/plans/2026-12-11-p1-c12-n2-gpu-layer.md)


def pictures_only():
    library = {n: (None, {}, 0, 0) for n in renderer_quality.shots() if n not in FILMS and f"{n}_native" not in FILMS}
    for shot, _, of in (n.partition("#") for n in UNSEEN):
        library[shot[2:]] = (unseen(shot, of), {}, 0, 0)
    return library


def build(name, film, out):
    """This checkout's package of a scene: a stored one would stop opening at the next change of the schema."""
    script, told, *_ = film
    of = ""  # a film's shot has a directory of its own
    if script is None:
        found = suite.catalog([name])
        if found["gaps"]:
            raise ValueError(f"{name}: {found['gaps']}")
        shot, = found["shots"]
    else:
        path, _, of = str(script).partition("#")
        script = ROOT / path
        files = [script] if script.parent == HERE else [f for f in sorted(script.parent.rglob("*")) if f.is_file()]
        shot = dict(script=str(script.relative_to(ROOT)), inputs={str(f.relative_to(ROOT)): hashlib.sha256(f.read_bytes()).hexdigest() for f in files})
    began = time.monotonic()
    with suite.private_build(shot) as (root, dest, env):
        # Speech that nobody recorded is silence of an estimated length.
        done = subprocess.run([sys.executable, str(dest), "--build", "--no-cache", "--rehearse", "--out", str(root / "out")],
                              env=dict(env, **told), cwd=ROOT, capture_output=True, text=True, timeout=900)
        if done.returncode:
            raise ValueError(f"{name}: no package: {done.stderr[-1500:]}")
        made = root / "out" / of
        job, = json.loads((made / "report.json").read_text())["jobs"]
        shutil.copyfile(made / ".".join(filter(None, (dest.stem, of, "pldn"))), out / f"{name}.pldn")
    return dict(path=out / f"{name}.pldn", hash=job["package_hash"], frames=job["frames"], fps=job["rate"][0] / job["rate"][1],
                bytes=(out / f"{name}.pldn").stat().st_size, seconds=round(time.monotonic() - began, 1))


def spread(first, count, n):
    """Up to n frames over a stretch, so ordered that wherever they are cut off those before lie evenly."""
    places = sorted(range(n), key=lambda i: int(f"{i:010b}"[::-1], 2))
    return list(dict.fromkeys(first + min(count - 1, count * (2 * i + 1) // (2 * n)) for i in places))


def pool():
    """As the daemon has them (loop::defaultPoolThreads, defaultWindow)."""
    threads = max(3, (os.cpu_count() or 4) - 3)
    return threads, 2 * threads if sys.platform == "darwin" else max(4, threads + 3)


def heat():
    """macOS's own word on it, which needs no rights: 0 nominal, 1 moderate, 2 heavy, 3 trapping. No temperature, no clocks."""
    if sys.platform != "darwin":
        return None
    said = subprocess.run(["notifyutil", "-g", "com.apple.system.thermalpressurelevel"], capture_output=True, text=True).stdout.split()
    return int(said[-1]) if said and said[-1].isdigit() else None


def commit():
    synced = ROOT / ".pld-sync-commit"  # a checkout that tools/on made
    if synced.exists():
        return synced.read_text().strip()
    git = lambda *a: subprocess.run(["git", *a], cwd=ROOT, capture_output=True, text=True).stdout.strip()
    return git("rev-parse", "HEAD") + (" and changes" if git("status", "--porcelain", "--untracked-files=no") else "")


def keep_awake():
    """The machine, not its GPU, for as long as this process lives; and what of both a reader of the times should know."""
    gpu = "The GPU is kept busy by nothing between two pictures alone: each begins after 50 ms of rest, as an author's preview does."
    if sys.platform != "darwin":
        return "The machine as it was. " + gpu
    subprocess.Popen(["caffeinate", "-dimsu", "-w", str(os.getpid())])  # -u also wakes a display that sleeps
    return "caffeinate -dimsu from before the first program to the end: no sleep of the machine, its disks or its display. " + gpu


class Late(Exception):
    """No time is left for what comes next."""


class Runs:
    def __init__(self, out, args):
        self.out, self.args, self.began, self.n = out, args, time.monotonic(), 0
        self.end = self.began + 60 * args.minutes
        self.start = 6.0  # seconds that a program takes beside its measured stretch, as the last ones did
        self.pipelines = (args.pipelines or out / "pipelines").resolve()
        self.pipelines.mkdir(parents=True, exist_ok=True)

    def left(self):
        return self.end - time.monotonic()

    def program(self, name, argv, likely, hashes=False, first=0, seconds=None):
        """Runs one of this build's programs, if the time that it is likely to take beside its start is there, and gives its result."""
        if self.left() < 1.25 * likely + 1.5 * self.start + 5:
            raise Late
        began = time.monotonic()
        self.n += 1
        path = self.out / f"{self.n:03}-{name}.json"
        env = dict(rate.environment(False, self.out, copy=False), PLD_FIRST=str(first), PLD_PIPELINE_CACHE=str(self.pipelines),
                   **({"PLD_HASHES": "1"} if hashes else {}), **({"PLD_SECONDS": str(seconds)} if seconds else {}),
                   **(rate.lavapipe() if self.args.cpu else {}))
        argv = [str(path) if a is Ellipsis else str(a) for a in argv]
        with path.with_suffix(".log").open("w") as log:
            try:
                code = subprocess.run(argv, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=max(1, self.left())).returncode
            except subprocess.TimeoutExpired:  # it took longer than was likely, and the time is over
                raise Late from None
        if code:
            raise RuntimeError(f"{path.stem}: exit {code}: {path.with_suffix('.log').read_text()[-1200:]}")
        got = json.loads(path.read_text())
        path.unlink(), path.with_suffix(".log").unlink()
        if "elapsed_ns" in got:
            self.start = .5 * self.start + .5 * (time.monotonic() - began - got["elapsed_ns"] / 1e9)
        return got


def likely_ns(seen):
    """Of a frame in flight, by the slower executor: what limits it is the GPU or the pool's processors."""
    threads = pool()[0]
    return max(max(median(f[a]["gpu_ns"]), median(f[a]["cpu_ns"]) / threads) for a in ARMS for f in seen) + 3e5


def differences(frames):
    """What the two executors' pictures of these frames have to do with each other: the same bytes where every paint is a colour,
    one code of 255 elsewhere (FD15, variants of one pass on one device)."""
    apart = [f for f in frames if f["apart"]["pixels"]]
    solid = lambda f: bool(f["figures"] and f["figures"].get("solid"))
    return dict(compared=len(frames), solid=sum(map(solid, frames)), different=len(apart), solid_different=[f["frame"] for f in apart if solid(f)],
                worst=max((f["apart"]["worst"] for f in apart), default=0), most_pixels=max((f["apart"]["pixels"] for f in apart), default=0),
                past_one=[dict(frame=f["frame"], **f["apart"]) for f in apart if f["apart"]["worst"] > 1],
                unsteady=[f["frame"] for f in frames if not all(f[a]["steady"] for a in ARMS)],
                # An empty frame is the records' in any case.
                front_not_drawn=[f["frame"] for f in frames if not f["front"]["front"] and f["figures"] and f["figures"].get("draws")])


def pictures(runs, name, package, height, frames, laps, seconds):
    width, _ = SIZES[height]
    got = runs.program(f"{height}-{name}-pictures", [video.BUILD / "bin/pld-source-steps", package["path"], ..., width, height, laps,
                                                     "cpu" if runs.args.cpu else "hardware", *frames], seconds, seconds=seconds)
    if got["package"] != package["hash"]:
        raise ValueError(f"{name}: another package")
    return got


def film(runs, row, name, package, height, block):
    """Everything about one film at one size, into `row`, which holds what there is when the time runs out."""
    width, _ = SIZES[height]
    first, most = FILMS[name][2:]
    most = min(most or package["frames"], package["frames"] - first, runs.args.frames or 10 ** 9)
    n, laps = PICTURES
    seen = pictures(runs, name, package, height, spread(first, most, n), laps, 25)["frames"]
    row.update(first=first, frames=seen, pictures=differences(seen))
    ns = likely_ns(seen)
    count = min(most, max(60, int(SECONDS * 1e9 / ns)))
    row.update(count=count, likely_ms=round(ns / 1e6, 2))
    executor = "cpu" if runs.args.cpu else "hardware"
    threads, window = pool()
    settings = [threads, window, rate.QUEUE_MS, rate.AHEAD]
    order = list(ARMS) if block % 2 else list(ARMS)[::-1]

    def command(arm, mode, frames, how):
        return [video.BUILD / "bin/pld-source-2d", package["path"], ..., frames, width, height, mode, executor, *settings, ARMS[arm], how]

    row["flight"] = {a: [] for a in ARMS}
    for arm in order + order[::-1]:
        got = runs.program(f"{height}-{name}-{arm}-rate", command(arm, "rate", count, "runs"), count * ns / 1e9, first=first)
        n, at = got["count"], got["delivered_ns"]
        gaps = [b - a for a, b in zip(at, at[1:])]
        cpu = got["cpu_ns"] - got["copy_cpu_ns"]
        row["flight"][arm].append(dict(fps=1e9 * n / got["elapsed_ns"], steady_fps=1e9 * (n - n // 3 - n // 6 - 1) / (at[-n // 6 - 1] - at[n // 3]),
                                       drawn=got["drawn"], ms_per_drawn=got["elapsed_ns"] / got["drawn"] / 1e6, first_ms=at[0] / 1e6, longest_gap_ms=max(gaps) / 1e6,
                                       cpu_ms_per_frame=cpu / n / 1e6, cpu_ms_per_drawn=cpu / got["drawn"] / 1e6, retries=got["retries"], sampled=got["sampled"], heat=heat()))
    row["nodes"], row["rules"], hashes, few = {}, {}, {}, min(count, 240)
    for arm in order:
        got = runs.program(f"{height}-{name}-{arm}-nodes", command(arm, "passes", few, "frames"), 1.5 * few * ns / 1e9, hashes=True, first=first)
        hashes[arm] = got.get("hashes", [])
        row["nodes"][arm] = {k: [round(v / 1e3) for v in spent] for k, spent in rate.node_ns(got).items()}  # microseconds, by frame
        row["rules"][arm] = {k: round(median(v for v in spent if v) / 1e6, 3) for k, spent in rate.node_ns(got, "node_estimate_ns").items() if any(spent)}
    if hashes["front"]:
        off = [first + i for i, (a, b) in enumerate(zip(*hashes.values(), strict=True)) if a != b]
        row["pictures"].update(whole_compared=few, whole_different=len(off))
        unseen = [f for f in off if f not in {s["frame"] for s in seen}]
        if unseen:  # by how much, where the sample did not meet them
            more = pictures(runs, name, package, height, [unseen[i * len(unseen) // min(6, len(unseen))] for i in range(min(6, len(unseen)))], 2, 15)["frames"]
            row["pictures"].update(more=differences(more))
    if executor == "hardware" and not runs.args.no_encode:
        row["file"], frames = {a: [] for a in ARMS}, min(count, max(60, int(FILE_SECONDS * 1e9 / max(ns, ENCODER_NS[height]))))
        for arm in order[::-1] + order:
            got = runs.program(f"{height}-{name}-{arm}-file", command(arm, "encode", frames, "runs"), frames * max(ns, ENCODER_NS[height]) / 1e9, first=first)
            for left in runs.out.glob("*.mp4"):
                left.unlink()
            row["file"][arm].append(dict(frames=frames, drawn=got["drawn"], fps=1e9 * frames / got["elapsed_ns"], cpu_ms_per_frame=got["cpu_ns"] / frames / 1e6,
                                         bytes=got["file_bytes"], most_queued=got["encoder"]["most_queued"], open_ms=got["open_ns"] / 1e6))


def middle(values):
    values = [v for v in values if v is not None]
    return median(values) if values else None


def beside(value, slowest):
    """A middle and, in brackets, the slowest lap, which it hides."""
    show = lambda v: f"{v:.0f}" if abs(v) >= 100 else f"{v:.3g}"
    return None if value is None else show(value) if slowest is None else f"{show(value)} ({show(slowest)})"


def lone(frames, arm, later=True):
    """Milliseconds from a description to the picture: the middle of the frames' own middles, or of their first pictures. And the slowest."""
    laps = [f[arm]["ns"][1:] if later else f[arm]["ns"][:1] for f in frames]
    return beside(middle([median(ns) / 1e6 for ns in laps]), max((max(ns) / 1e6 for ns in laps), default=None))


def overlay_ns(nodes):
    """Of each frame, the 2D node's GPU time, by whichever name it goes: its first pass's, or that of a product which is published."""
    ours = [spent for name, spent in nodes.items() if name.startswith("engine.overlay2d") or name == "published product"]
    return [sum(frame) for frame in zip(*ours)]


def overlay_ms(row, arm):
    """The middle of those frames that draw it, and the slowest of them: each is drawn once."""
    spent = [v / 1e3 for v in overlay_ns(row.get("nodes", {}).get(arm, {})) if v]
    return beside(middle(spent), max(spent, default=None))


def laps(row, what, arm, key, slowest):
    seen = [x[key] for x in row.get(what, {}).get(arm, [])]
    return beside(middle(seen), slowest(seen)) if seen else None


def tables(report):
    lines = [f"commit {report['commit']}", report["awake"], ""]
    for height, rows in report["sizes"].items():
        out = []
        for name, r in rows.items():
            if "frames" not in r:
                continue
            line = dict(film=name)
            for arm in ARMS:
                line[f"fps {arm}"] = laps(r, "flight", arm, "fps", min)
            for arm in ARMS:
                line[f"longest gap {arm}"] = laps(r, "flight", arm, "longest_gap_ms", max)
            for arm in ARMS:
                line[f"cpu ms {arm}"] = laps(r, "flight", arm, "cpu_ms_per_drawn", max)
            for arm in ARMS:
                line[f"2D gpu ms {arm}"] = overlay_ms(r, arm)
            for arm in ARMS:
                line[f"alone ms {arm}"] = lone(r["frames"], arm)
            for arm in ARMS:
                line[f"first {arm}"] = lone(r["frames"], arm, False)
            for arm in ARMS:
                line[f"file fps {arm}"] = laps(r, "file", arm, "fps", min)
            p, more = r["pictures"], r["pictures"].get("more", {})
            line.update({"frames": r.get("count"), "compared": max(p["compared"], p.get("whole_compared", 0)), "differ": max(p["different"], p.get("whole_different", 0)),
                         "worst code": max(p["worst"], more.get("worst", 0)), "left to the CPU": len(p["front_not_drawn"]), "load": r.get("load"),
                         "heat": max((x["heat"] for a in r.get("flight", {}).values() for x in a if x["heat"] is not None), default=r.get("heat"))})
            out.append(line)
        lines += [f"{height}p, by film: the middle and, in brackets, the slowest lap. longest gap: ms between two frames of a film in flight. cpu ms: of all",
                  "threads, for a frame that is drawn. 2D gpu ms: each frame once, so the slowest frame. alone: ms for one picture from its description, stores",
                  "warm; first: stores new to it. heat: macOS's thermal pressure, 0 nominal to 3.", rate.table(out), ""]
    for height, rows in report["sizes"].items():
        out = []
        for name, r in rows.items():
            for f in sorted(r.get("frames", []), key=lambda f: f["frame"]):
                g = f["figures"] or {}
                line = dict(film=name, frame=f["frame"], **{k: g.get(k) for k in ("draws", "points", "stored", "entries", "deepest", "solid", "front_too_long")})
                for k, of in {"front priced": "front_priced_ns", "composite priced": "composite_priced_ns", "records cpu": "records_cpu_ns", "in a film": "records_cpu_film_ns",
                              "front cpu": "front_cpu_ns"}.items():
                    line[k] = g[of] / 1e6 if g.get(of) is not None else None
                for arm in ARMS:
                    line[f"alone {arm}"] = beside(median(f[arm]["ns"][1:]) / 1e6, max(f[arm]["ns"][1:]) / 1e6)
                for arm in ARMS:
                    line[f"gpu {arm}"] = beside(median(f[arm]["gpu_ns"][1:]) / 1e6, max(f[arm]["gpu_ns"][1:]) / 1e6)
                at = f["frame"] - r.get("first", 0)
                for arm in ARMS:
                    spent = overlay_ns(r.get("nodes", {}).get(arm, {}))
                    line[f"2D in flight {arm}"] = spent[at] / 1e3 if at < len(spent) and spent[at] else None
                out.append(line)
        lines += [f"{height}p, by frame, in ms: what a rule could go by, and what each executor took (in brackets: the slowest lap)", rate.table(out), ""]
    for what in ("left_out", "failed"):
        if report[what]:
            lines += [f"{what.replace('_', ' ')}: " + "; ".join(report[what]), ""]
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("output", type=Path, help="a directory for the results; its own names must be free")
    parser.add_argument("--minutes", type=float, default=38, help="nothing begins that would end past them")
    parser.add_argument("--films", nargs="*", choices=list(FILMS), default=list(FILMS))
    parser.add_argument("--stills", nargs="*", help="shots whose pictures alone are drawn (default: the flat ones; none with --films)")
    parser.add_argument("--size", type=int, action="append", choices=list(SIZES), help="lines of the picture (default: 1080 and 2160)")
    parser.add_argument("--frames", type=int, help="at most so many of a film: a check, not a rate")
    parser.add_argument("--no-encode", action="store_true", help="no finished files")
    parser.add_argument("--packages", type=Path, help="built ones: NAME.pldn and NAME.json there are taken as they are, and others are put there")
    parser.add_argument("--pipelines", type=Path, help="a directory where another run or pld-source-warm left the pipelines it made")
    parser.add_argument("--build-only", action="store_true", help="the packages alone, into --packages")
    parser.add_argument("--cpu", action="store_true", help="on lavapipe: a check of the program")
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    if any((out / n).exists() for n in ("steps.json", "steps.txt")):
        parser.error(f"{out} holds results")
    stills = pictures_only()
    if args.stills is not None:
        stills = {n: stills[n] for n in args.stills}
    elif len(args.films) < len(FILMS):
        stills = {}
    signal.signal(signal.SIGTERM, lambda *_: sys.exit("stopped"))  # what there is has been written
    sizes = args.size or list(SIZES)
    report = dict(commit=commit(), awake=keep_awake(), cpus=os.cpu_count(), pool=pool(), platform=sys.platform, limit_minutes=args.minutes, whole=args.frames is None, packages={},
                  sizes={h: {} for h in sizes}, left_out=[], failed=[])

    def save():
        for name, text in (("steps.json", lambda: json.dumps(report) + "\n"), ("steps.txt", lambda: tables(report))):
            fresh = out / f".{name}"
            fresh.write_text(text())
            fresh.replace(out / name)

    with tempfile.TemporaryDirectory(prefix="n5-steps-") as scratch:
        runs = Runs(Path(scratch), args)
        kept = args.packages.resolve() if args.packages else Path(scratch)
        kept.mkdir(parents=True, exist_ok=True)
        packages, wanted = {}, {n: FILMS[n] for n in args.films} | stills

        def package(name):
            note = kept / f"{name}.json"
            if note.exists():
                return dict(json.loads(note.read_text()), path=kept / f"{name}.pldn")
            made = build(name, wanted[name], kept)
            note.write_text(json.dumps({k: v for k, v in made.items() if k != "path"}) + "\n")
            return made

        with ThreadPoolExecutor(max(1, (os.cpu_count() or 4) // 3)) as makers:
            asked = {n: makers.submit(package, n) for n in wanted}
            for name, one in asked.items():
                try:
                    packages[name] = one.result()
                    report["packages"][name] = {k: v for k, v in packages[name].items() if k != "path"}
                except (ValueError, OSError, subprocess.SubprocessError) as e:
                    report["failed"].append(f"{name}: {str(e)[-600:]}")
                    print("no package:", report["failed"][-1], flush=True)
        print(f"{len(packages)} packages, {time.monotonic() - runs.began:.0f} s", flush=True)
        save()
        if args.build_only:
            sys.exit(len(packages) < len(wanted) // 2)  # a few that a scene's script refuses are named again by the run

        def cell(name, height, what):
            row = report["sizes"][height].setdefault(name, {})
            began = time.monotonic()
            try:
                what(row)
            except Late:
                report["left_out"].append(f"{name} at {height}p" + (" (in part)" if row else ""))
            except Exception as e:  # one film's trouble costs no other its place
                report["failed"].append(f"{name} at {height}p: {type(e).__name__}: {str(e)[-1000:]}")
                print("failed:", report["failed"][-1], flush=True)
            row.update(seconds=round(time.monotonic() - began, 1), load=round(os.getloadavg()[0], 1), heat=heat(), start_s=round(runs.start, 1))
            save()
            print(f"{height} {name}: {row['seconds']} s, {runs.left() / 60:.1f} min left", flush=True)

        for i, (height, name) in enumerate((h, n) for h in sizes for n in args.films if n in packages):
            cell(name, height, lambda row: film(runs, row, name, packages[name], height, i))
        for height, name in ((h, n) for h in sizes for n in stills if n in packages):
            def still(row):
                n, laps = STILLS
                row["frames"] = pictures(runs, name, packages[name], height, spread(0, packages[name]["frames"], n), laps, 6)["frames"]
                row["pictures"] = differences(row["frames"])
            cell(name, height, still)
    print((out / "steps.txt").read_text())
    print(f"complete, {(time.monotonic() - runs.began) / 60:.1f} min", flush=True)
    wrong = [f"{n} at {h}p" for h, rows in report["sizes"].items() for n, r in rows.items()
             for p in (r.get("pictures", {}), r.get("pictures", {}).get("more", {})) if p and (p["solid_different"] or p["past_one"] or p["unsteady"])]
    if wrong:
        print("pictures further apart than promised:", ", ".join(dict.fromkeys(wrong)), flush=True)
    sys.exit(bool(report["failed"] or wrong))


if __name__ == "__main__":
    main()
