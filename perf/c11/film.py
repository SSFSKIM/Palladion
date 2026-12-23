"""One long narrated video made of eleven of the library's shots, and what a frame costs to describe in it. See film.md."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
import json
import os
from pathlib import Path
import re
import shutil
from statistics import median
import subprocess
import sys
import tempfile
import time

import numpy as np

from . import chunk_edits, suite
from .evidence import require

# Eleven source projects, all at 30 fps on the default canvas. The order is the library's, ordinary lessons and
# clock-reading ones mixed.
SHOTS = ("recap_native", "worked", "physics", "four_shapes", "area_scale_native", "impulse", "squeeze",
         "standing_wave_native", "mvt_native", "tangent_native", "projectile_native")
MIXED = ("recap_native", "volume", "worked")  # a 3D shot with an overlay between two flat ones
CLOCK = ("physics", "impulse", "squeeze")  # an expression of theirs reads the scene's clock
TAKES = dict(seams=suite.ROOT/"examples/foundation_seams/scene.lock/assets/narr/seams.json",
             area=suite.ROOT/"examples/circle_area/scene.lock/assets/narr/area.json")
FLICKS, FPS = 705_600_000, 30
SCRIPTS = dict(scene=Path(__file__).with_name("film")/"scene.py", list=Path(__file__).with_name("film")/"film.py")
TOOL = suite.BIN/"pld-scene"


def speech(shots, seconds):
    """The repository's two locked takes over and over: from half a second into each shot, the longest that still
    ends inside it, 0.35 s apart."""
    out, start = [], 0
    for shot in shots:
        at, end = start + FPS//2, start + shot["frames"]
        while fits := [(s, take) for take, s in seconds.items() if at + s*FPS <= end]:
            length, take = max(fits)
            out.append(dict(id=f"s{len(out):02d}", take=take, frame=at))
            at += int(np.ceil((length + .35)*FPS))
        start = end
    return out


def stage(root, names=SHOTS, *, edit=None, longer=0, words=False, clock="scene", form="scene"):
    """An author's project: the film's script, the shots' own scripts, and the narration's lock. `edit` names a shot to
    revise; `longer` holds the first shot's last picture that many frames more, so that everything after it moves;
    `clock="own"` gives each shot a clock of its own, driven by an animation, in place of the scene's. `form="list"` writes
    the same lesson as a list of shots, each a scene of its own with what is said over it. `words` has the shorter take
    spoken in place of the longer one, once, in the middle of the film; no other line moves."""
    require(form == "scene" or clock == "scene", "a shot of a list has a clock of its own already")
    takes = {name: json.loads(path.read_text()) for name, path in TAKES.items()}
    data = suite.catalog(list(names))
    require(not data["gaps"] and all(s["fps"] == FPS for s in data["shots"]), "a shot is missing or at another rate")
    for shot in data["shots"]:
        script = suite.stage(shot, root)
        if shot["name"] == edit:
            suite.edit(shot, script)
    require(edit is None or edit in names, "the edited shot is not in the film")
    shots = [dict(name=s["name"], script=s["script"], frames=s["frames"], held=0) for s in data["shots"]]
    shots[0].update(frames=shots[0]["frames"] + longer, held=longer)
    said = speech(shots, {k: t["media"]["duration_flicks"]/FLICKS for k, t in takes.items()})
    require(said, "no shot is long enough for a take")
    if words:
        short, long = sorted(takes, key=lambda k: takes[k]["media"]["duration_flicks"])
        near = [n for n in said if n["take"] == long]
        near[len(near)//2]["take"] = short
    project, starts = "palladion-c11-film", np.cumsum([0, *(s["frames"] for s in shots)]).tolist()
    for n in said:
        spec = dict(takes[n["take"]]["request"]["spec"])
        at = int(np.searchsorted(starts, n["frame"], "right")) - 1
        n.update(text=spec.pop("text"), voice=spec, shot=shots[at]["name"], in_shot=n["frame"] - starts[at])
        scene = "scene" if form == "scene" else f"film.{n['shot']}"
        lock = root/f"{scene}.lock/assets/narr"/f"{n['id']}.json"
        lock.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(TAKES[n["take"]], lock)
        (lock.parents[2]/"lock.json").write_text(json.dumps(dict(format="palladion.lock/1", project=project, scene=scene)))
    (root/"palladion.json").write_text(json.dumps(dict(format="palladion.project/1", project=project)))
    (root/"film.json").write_text(json.dumps(dict(shots=shots, narration=said, clock=clock)))
    shutil.copyfile(SCRIPTS[form], root/SCRIPTS[form].name)
    return root/SCRIPTS[form].name, shots


class Built:
    """The film and each of its shots alone, built by one private daemon."""
    def __init__(self, names, *, alone=True, **film):
        self.names, self.alone, self.options = names, alone, film

    def __enter__(self):
        shot, = suite.catalog([self.names[0]])["shots"]
        self.context = suite.private_build(shot)
        root, _, env = self.context.__enter__()
        try:
            self.root, self.env, self.report = root, env, {}
            (root/"film").mkdir()
            script, self.shots = stage(root/"film", self.names, **self.options)
            self.film = self._build("film", script)
            if self.alone:
                for s in suite.catalog(list(self.names))["shots"]:
                    self._build(s["name"], suite.stage(s, root/"alone"))
            return self
        except BaseException:
            self.context.__exit__(None, None, None)
            raise

    def __exit__(self, *exc):
        return self.context.__exit__(*exc)

    def _build(self, name, script):
        out = self.root/"out"/name
        start = time.monotonic()
        proc = subprocess.run([sys.executable, script, "--build", "--no-cache", "--out", out], env=self.env,
                              cwd=suite.ROOT, capture_output=True, text=True, timeout=300)
        wall = time.monotonic() - start
        require(proc.returncode == 0, f"{name} did not build: {proc.stderr[-2000:]}")
        if script.name == "film.py":
            self.report[name] = dict(wall_s=wall)
            return out/"film.film.json"
        report = json.loads((out/"report.json").read_text())
        job, = report["jobs"]
        self.report[name] = dict(wall_s=wall, script_s=report["builder_seconds"], job_s=job["job_seconds"], frames=job["frames"])
        return out/"scene.pldn"

    def package(self, name):
        return self.root/"out"/name/"scene.pldn"

    def placed(self, name):
        """The package of a shot in a film that is a list."""
        shot, = [s for s in json.loads(self.film.read_text())["shots"] if s["name"] == name]
        return self.film.parent/shot["package"]

    def spans(self):
        at = 0
        for s in self.shots:
            yield s["name"], at, s["frames"]
            at += s["frames"]


def picture(package, frame, env, size="960x540"):
    """The frame as today's CPU raster draws it over its background."""
    w, h = map(int, size.split("x"))
    with tempfile.TemporaryDirectory(dir="/tmp") as tmp:
        pdl, port = Path(tmp)/"f.pdl", Path(tmp)/"port"
        subprocess.run([suite.BIN/"pld-overlay-pdl", package, "--frame", str(frame), "--size", size, "--out", pdl],
                       env=env, check=True, capture_output=True)
        subprocess.run([suite.BIN/"pld-tier0", "render", pdl, "--mode", "hybrid64", "--out", port, "--frames", "0",
                        "--threads", "1"], env=env, check=True, stdout=subprocess.DEVNULL)
        rgba = np.fromfile(f"{port}_f0_s1.f32", dtype="<f4").reshape(h, w, 4)
        require(np.isfinite(rgba).all(), "nonfinite display value")
        return (np.clip(rgba[:, :, :3].astype(np.float64), 0, 1)*255 + .5).astype(np.uint8)


def keys(package, frames, jobs):
    """Every frame's key by today's evaluator, a stretch to a process."""
    edges = [frames*i//(4*jobs) for i in range(4*jobs + 1)]
    def stretch(at):
        out = subprocess.run([suite.IR, "keys", package, "--steps", "1", "--frames", f"{at[0]}:{at[1]}"],
                             capture_output=True, text=True, check=True).stdout
        return [json.loads(line) for line in out.splitlines()]
    with ThreadPoolExecutor(jobs) as pool:
        rows = [r for part in pool.map(stretch, zip(edges, edges[1:])) for r in part]
    require([r["frame"] for r in rows] == list(range(frames)), "not every frame has a key")
    return [r["frame_key"] for r in rows]


def unlike(built, jobs):
    """{shot: its frames whose key in the film isn't its own alone}. A frame's key covers all it shows and none of its
    scene's names or times."""
    whole = keys(built.film, sum(s["frames"] for s in built.shots), jobs)
    return {name: [i for i, k in enumerate(keys(built.package(name), frames, jobs)) if k != whole[start + i]]
            for name, start, frames in built.spans()}


def check(built, jobs):
    """{shot: [frame, pixels that differ, largest difference] for each frame of `unlike`}. Flat shots only."""
    start = {name: at for name, at, _ in built.spans()}
    def look(at):
        name, f = at
        a, b = (picture(p, i, built.env) for p, i in ((built.package(name), f), (built.film, start[name] + f)))
        gap = np.abs(a.astype(np.int16) - b).max(axis=2)
        return [f, int(np.count_nonzero(gap)), int(gap.max())]
    with ThreadPoolExecutor(jobs) as pool:
        return {name: list(pool.map(look, [(name, f) for f in frames])) for name, frames in unlike(built, jobs).items()}


def describe(package, first, count):
    """Milliseconds a frame on one thread, by today's evaluator with its key and by the new core's, over the same frames."""
    out = subprocess.run([TOOL, "cost", package, "--frames", f"{first}:{first + count}"], capture_output=True, text=True, check=True).stdout
    got = {}
    for line in out.splitlines():
        if line.startswith("{"):
            got.update(json.loads(line))
    require(got["complete"] and got["frames"] == count, "a frame was refused")
    return dict(today=got["ms_per_frame"]["snapshot_and_frame_key"], new=got["ms_per_frame"]["n1_describe"],
                draws=got["n1_frame_split_ms"]["draws"], steps=got["n1_frame_split_ms"]["steps_run"])


def cost(built, count=200):
    """The middle `count` frames of each shot, alone and in the film. One process at a time."""
    rows = {}
    for name, start, frames in built.spans():
        first = max(0, frames//2 - count//2)
        n = min(count, frames)
        rows[name] = dict(frames=frames, alone=describe(built.package(name), first, n), film=describe(built.film, start + first, n))
        require(rows[name]["alone"]["draws"] == rows[name]["film"]["draws"], f"{name} does not draw the same in the film")
    return rows


def total(rows, side, renderer):
    """Seconds of one thread for the whole length."""
    return sum(r["frames"]*r[side][renderer] for r in rows.values())/1000


def finish(script, out, env, size, *flags):
    """What an author runs, and what it says of itself. The clock is the whole command's."""
    start = time.monotonic()
    done = subprocess.run([sys.executable, script, "--encode", "--preset", PRESETS[size], "--size", size, "--out", out, *flags],
                          env=env, cwd=suite.ROOT, capture_output=True, text=True, timeout=1800)
    wall = time.monotonic() - start
    out.with_suffix(".log").write_text(done.stdout + done.stderr)
    require(done.returncode == 0, f"{out.name} failed: {done.stderr[-2000:]}")
    report = json.loads((out/"report.json").read_text())
    # A film that is a list has a report for each shot; they are built side by side, so their seconds don't add up to a wait.
    scenes = [json.loads((out/s["report"]).read_text()) for s in report["shots"]] if "shots" in report else [report]
    for scene in scenes:
        for part, name in (("expression_nodes", "nodes"), ("wire_writer", "writer")):  # Python's own are several times slower
            require(scene[part][name] == "compiled", f"timed without the build's compiled {name}: {scene[part].get('reason')}")
    jobs = {j["job"]: j for j in report["jobs"]}
    builds, encode = [next(j for j in scene["jobs"] if j["job"] == "build") for scene in scenes], jobs["encode"]
    # A silent scene has no master job: its one job is the picture, joined, and its seconds are the whole command's.
    master = jobs.get("master") or dict(mix_seconds=0, join_seconds=encode["join_seconds"], sound_kept=None)
    return dict(wall_s=wall, script_s=sum(s["builder_seconds"] for s in scenes), build_s=sum(b["job_seconds"] for b in builds),
                built_s=max((s["seconds"] for s in report.get("shots", ())), default=None), frames=sum(b["frames"] for b in builds),
                package=[b["package_hash"] for b in builds] if "shots" in report else builds[0]["package_hash"], plan_s=encode["plan_seconds"], picture_s=encode["seconds"],
                draw_s=encode["job_seconds"] - encode["plan_seconds"], sound_s=master["mix_seconds"], join_s=master["join_seconds"],
                sound_kept=master["sound_kept"], **{k: encode[k] for k in ("chunks", "chunks_made", "rendered", "reused", "cached", "kept")})


PRESETS = {"1920x1080": "master-1080p", "3840x2160": "master-4k"}


def as_video(names, out):
    """cpp/render/source/tests/video.py's build_packages, for the one video "film"."""
    require(list(names) == ["film"], "only --shots film")
    with Built(SHOTS, alone=False) as built:
        path = out/"film.pldn"
        shutil.copyfile(built.film, path)
        info = json.loads(subprocess.check_output([suite.IR, "verify", path], env=built.env))
        found = keys(path, sum(s["frames"] for s in built.shots), os.cpu_count() or 4)
    print("film", len(found), "frames,", 1 + sum(a != b for a, b in zip(found, found[1:])), "runs", flush=True)
    return dict(film=dict(path=path, keys=found, hash=info["package_hash"], fps=FPS))


def hold(longer=10, jobs=8, clock="scene"):
    """What C7's chunk cuts encode again once the first shot's end is held longer, and the frames of each shot that are new."""
    videos = []
    for more in (0, longer):
        with Built(SHOTS, alone=False, longer=more, clock=clock) as built:
            spans = list(built.spans())
            videos.append(dict(keys=chunk_edits.shown(built.film, sum(n for *_, n in spans), jobs), beats=chunk_edits._beats(built.film), fps=FPS))
    before, after = videos
    old = set(before["keys"])
    return dict({rule.__name__: chunk_edits.cost(before, after, rule) for rule in (chunk_edits.shipped, chunk_edits.fixed)},
                new={name: sum(k not in old for k in after["keys"][at:at + n]) for name, at, n in spans})


def host():
    pin = suite.ROOT/".pld-sync-commit"  # tools/on's; a checkout has its own commit
    commit = pin.read_text().strip() if pin.exists() else subprocess.check_output(
        ["git", "describe", "--always", "--dirty", "--abbrev=40"], cwd=suite.ROOT, text=True).strip()
    require(re.fullmatch("[0-9a-f]{40}", commit), f"not an exact commit: {commit}")
    ask = ["nvidia-smi", "--query-gpu=name,driver_version,clocks.applications.graphics", "--format=csv,noheader"]
    gpu = subprocess.run(ask, capture_output=True, text=True).stdout.strip() if shutil.which("nvidia-smi") else None
    return dict(cpus=os.cpu_count(), gpu=gpu, commit=commit)


@contextmanager
def takes(directory, size, names, form="scene"):
    """`take(name, script, *flags)` times a finished file and keeps its row as it ends. One warm daemon: a short film of
    the same settings goes first and isn't recorded."""
    from . import executor
    record = dict(host(), size=size, form=form, shots=list(names), complete=False, rows={})
    directory.mkdir()
    env = dict(os.environ, PALLADION_CACHE_DIR=str(directory/"cache"), PALLADION_DAEMON=str(suite.BIN/"palladiond"),
               PALLADION_DAEMON_IDLE_EXIT="600")
    def save():
        (directory/"sitting.json").write_text(json.dumps(record, indent=1) + "\n")
    def take(name, script, *flags):
        record["rows"][name] = finish(script, directory/name, env, size, *flags)
        save()
        print(size, name, json.dumps(record["rows"][name]), flush=True)
    with tempfile.TemporaryDirectory(prefix="c11-film-", dir="/tmp") as runtime:
        env["PALLADION_RUNTIME_DIR"] = runtime
        try:
            (directory/"projects/warm").mkdir(parents=True)
            script, _ = stage(directory/"projects/warm", ("area_scale_native",))
            finish(script, directory/"warm", env, size, "--no-cache")
            yield take
        finally:
            executor.stop_private(suite.BIN/"palladion", env)
    record["complete"] = True
    save()


def sitting(directory, size, names=SHOTS, edits=SHOTS, form="scene"):
    """The film from nothing, again unchanged, after one edit in each shot, and an edited film from nothing."""
    with takes(directory, size, names, form) as take:
        projects = {}
        # Eleven edits leave every line where it is. A shot a second longer moves the lines after it, and another line's words
        # change one: then the film's sound is made again.
        for name in (None, *edits, "longer", "words"):
            projects[name] = directory/"projects"/(name or "original")
            projects[name].mkdir()
            how = dict(longer=FPS) if name == "longer" else dict(words=True) if name == "words" else dict(edit=name)
            projects[name], _ = stage(projects[name], names, form=form, **how)
        original = projects[None]
        take("first", original)
        take("again", original)
        for name in edits:
            take(f"edit-{name}", projects[name])
        for name in ("longer", "words"):
            take(name, projects[name])
        take("again-last", original)
        take("whole", projects[edits[0]], "--no-cache")


def alone(directory, size, names=SHOTS):
    """The same shots as scenes of their own, silent, each from nothing and after its edit: what they take apart."""
    with takes(directory, size, names) as take:
        for shot in suite.catalog(list(names))["shots"]:
            script = suite.stage(shot, directory/"projects"/shot["name"])
            take(f"first-{shot['name']}", script)
            suite.edit(shot, script)
            take(f"edit-{shot['name']}", script)


# film-files.json's sittings, as film.md shows them: the landing it was timed on, and how the film was written.
RECORD = Path(__file__).with_name("film-files.json")
COLUMNS = {"old renderer, one scene": ("old", "film"), "46th landing": ("46th", "film"), "47th": ("47th", "film"), "47th, a list of shots": ("47th", "list")}


def seconds(rows, *names):
    """What an edit of each kind took, in the page's order."""
    edits = [rows[f"edit-{s}"]["wall_s"] for s in SHOTS]
    found = dict(first=rows["first"]["wall_s"], median=median(edits), quickest=min(edits), slowest=max(edits),
                 **{k: rows[k]["wall_s"] for k in ("longer", "words", "again") if k in rows})
    return [found.get(n) for n in names]


def parts(rows, name=None):
    """Where a command's seconds went, by the reports of its jobs: one row's, or the median over the eleven edits, each part
    for itself. Shots that are built side by side count as the longest of them."""
    of = [rows[name]] if name else [rows[f"edit-{s}"] for s in SHOTS]
    split = [dict(script=r["built_s"] if r.get("built_s") else r["script_s"] + r["build_s"], plan=r["plan_s"], draw=r["draw_s"],
                  sound=r["sound_s"], join=r["join_s"]) for r in of]
    for r, s in zip(of, split):
        s["rest"] = r["wall_s"] - sum(s.values())
    return {k: median(s[k] for s in split) for k in split[0]}


def tables(record):
    """The page's, as lines."""
    def line(label, cells, digits=1):
        return f"| {label} | " + " | ".join("–" if c is None else f"{c:.{digits}f}" for c in cells) + " |"

    out = []
    for size, title in zip(PRESETS, ("1080p", "4K"), strict=True):
        at = {c: record[landing][kind][size]["rows"] for c, (landing, kind) in COLUMNS.items()}
        out += ["", f"| Seconds, {title} | " + " | ".join(COLUMNS) + " |", "|---"+"|---:"*len(COLUMNS)+"|"]
        for name, label in dict(first="from nothing", median="one shot's picture edited, median of the eleven", quickest="the quickest of them",
                                slowest="the slowest", longer="one shot a second longer", words="one line spoken in other words",
                                again="nothing changed").items():
            out.append(line(label, [seconds(rows, name)[0] for rows in at.values()]))
    at = {c: parts(record[landing][kind]["1920x1080"]["rows"]) for c, (landing, kind) in COLUMNS.items()}
    out += ["", "| Seconds of an edit, 1080p | " + " | ".join(COLUMNS) + " |", "|---"+"|---:"*len(COLUMNS)+"|"]
    for name, label in dict(script="the scripts, compiled and built", plan="chunk plan", draw="draw and encode", join="join",
                            rest="Python's start and exit, and what no job reports").items():
        out.append(line(label, [p[name] for p in at.values()]))
    return out[1:]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    p = sub.add_parser("stage", help="write the film's project into a new directory")
    p.add_argument("directory", type=Path)
    p.add_argument("--edit", choices=SHOTS, help="with this shot's registered edit")
    p = sub.add_parser("check", help="compare each shot's pictures in the film with its own alone")
    p = sub.add_parser("cost", help="what a frame costs to describe, alone and in films of growing length")
    p.add_argument("out", type=Path)
    sub.add_parser("files", help="the page's tables of finished files, from their record")
    sub.add_parser("hold", help="frames, not times: what a longer hold in the first shot encodes again")
    for name, text in dict(sitting="the film to a finished file, and again after edits",
                           alone="each shot as a scene of its own, to a finished file, and after its edit").items():
        p = sub.add_parser(name, help=f"on a booked device under tools/measure: {text}")
        p.add_argument("directory", type=Path)
        p.add_argument("--size", choices=PRESETS, default="1920x1080")
    p = sub.choices["sitting"]
    p.add_argument("--shots", nargs="+", choices=(*SHOTS, "volume"), default=list(SHOTS), help="another film")
    p.add_argument("--edits", nargs="+", choices=(*SHOTS, "volume"), help="default: every shot's")
    for name in ("stage", "sitting"):
        sub.choices[name].add_argument("--form", choices=SCRIPTS, default="scene", help="one scene, or a list of shots")
    for name in ("check", "cost", "hold"):
        sub.choices[name].add_argument("--clock", choices=("scene", "own"), default="scene")
    p = sub.add_parser("encoded", help="cpp/render/source/tests/encoded.py on the film: today's renderer and the new one to a closed file")
    p.add_argument("arguments", nargs=argparse.REMAINDER, help="encoded.py's, its fresh directory first")
    args = parser.parse_args()
    if args.command == "stage":
        args.directory.mkdir()
        print(stage(args.directory, edit=args.edit, form=args.form)[0])
    elif args.command == "check":
        with Built(SHOTS, clock=args.clock) as built:
            for name, rows in check(built, os.cpu_count() or 4).items():
                print(name, len(rows), "frames have another key,", sum(r[1] > 0 for r in rows), "of them another picture:", rows)
    elif args.command == "hold":
        print(json.dumps(hold(clock=args.clock), indent=1))
    elif args.command == "files":
        print("\n".join(tables(json.loads(RECORD.read_text()))))
    elif args.command == "encoded":
        tests = suite.ROOT/"cpp/render/source/tests"
        require((tests/"encoded.py").exists(), "this checkout has no encoded.py: it comes with C12's encoder sink (#711)")
        sys.path.insert(0, str(tests))
        import encoded
        encoded.video.build_packages = as_video
        sys.argv = ["encoded.py", *args.arguments, "--shots", "film"]
        encoded.main()
    elif args.command == "sitting":
        sitting(args.directory.resolve(), args.size, args.shots, args.edits or args.shots, args.form)
    elif args.command == "alone":
        alone(args.directory.resolve(), args.size)
    else:
        record = dict(host(), frames_a_shot=200, clock=args.clock, films={})
        plain = tuple(n for n in SHOTS if n not in CLOCK)
        films = dict(two=SHOTS[:2], four=SHOTS[:4], no_clock=plain, all=SHOTS) if args.clock == "scene" else dict(all=SHOTS)
        for label, names in films.items():
            with Built(names, clock=args.clock) as built:
                rows = cost(built)
                record["films"][label] = dict(shots=list(names), builds=built.report, rows=rows,
                                     package_bytes=built.film.stat().st_size)
            print(label, {f"{r}_{s}": round(total(rows, s, r), 2) for r in ("today", "new") for s in ("alone", "film")},
                  {k: round(v, 2) for k, v in record["films"][label]["builds"]["film"].items()}, flush=True)
        with args.out.open("x") as f:
            json.dump(record, f, indent=1)
