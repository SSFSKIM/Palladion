"""Shots nobody here has seen: the topics of the next set, and a set's reading. See unseen.md.

    python3 -B -m perf.c11.unseen draw TREE [--used TOPIC ...]
    tools/env tools/measure --quiet-gpu python3 -u -B -m perf.c11.unseen read SET NEW_DIRECTORY
    tools/env python3 -B -m perf.c11.unseen pictures DIRECTORY    # untimed, on any machine: that reading's flat pictures against the exact area
    python3 -B -m perf.c11.unseen pack SET DIRECTORY ...    # readings of one tree, a size each, into the set's record
    python3 -B -m perf.c11.unseen score DIRECTORY    # a reading's, or a set's
    python3 -B -m perf.c11.unseen landings SET BEFORE NOW SHARP    # the newest landing's page

A set is unseen/SET/set.json, {"tree": ..., "shots": {NAME: {"family": ..., "topic": ...}}}, and for each name a directory with
scene.py as its writer left it and changed.py, the same after the change they were asked for. From the second set on a shot has its
"maker" too, the model that wrote it, and its "level", the level of picture that it holds, and the tables say both."""
import argparse
from concurrent.futures import ProcessPoolExecutor
from contextlib import contextmanager
from hashlib import sha256
import json
from math import log10
import os
from pathlib import Path
import re
import shutil
from statistics import mean
import subprocess
import sys
import tempfile
from threading import Event, Thread
import time

from . import suite
from .evidence import require
from .panel import masters

SETS = Path(__file__).with_name("unseen")
WHOLE = ("1920x1080",)  # where the whole command is timed too, and the 8-bit video
# The below-package spec's aims by subject, seconds for 18,000 frames at 1080p, and the library's shots on the forty-seventh as it
# states them, with the pictures among those frames that are different (it gives them for these two).
AIMS = {"mathematics": dict(aim=6, library="7.5", different=10500), "science": dict(aim=10, library="10.3", different=13900),
        "3D with light": dict(aim="60 and 90", library="16 to 31, without light"), "illustrated film": dict(aim=30, library="28")}

SPACE = dict(
    mathematics=("a Möbius strip made from a rectangle", "the cone and the sections planes cut from it", "stereographic projection of a globe",
                 "the five regular solids and their duals", "a gradient path down a landscape", "why a saddle is not a peak"),
    object=("a mechanical watch", "a pin-tumbler lock and its key", "one cylinder of a four-stroke engine", "a bicycle's hub gear",
            "a camera lens and its aperture", "a music box"),
    interior=("a kitchen from dawn to noon", "a reading room at night", "a woodworking shop", "a railway carriage at dusk",
              "a greenhouse", "a small theatre before the play"),
    outdoors=("a lighthouse and its coast", "a village with a windmill", "a suspension bridge", "a container port",
              "a terraced hillside after rain", "an observatory on a ridge"))
FILMS = ("why we sleep", "how a vaccine teaches the body", "what would happen if the Moon were gone", "how a city gets its water",
         "the life of a star", "how ants find the shortest way", "why the deep sea glows", "how bread rises", "where a lost phone call goes",
         "why cats land on their feet")
FAMILIES = dict(mathematics=(("calcab", "linalg"), 4), science=(("ap1", "ap2", "apchem"), 4))


def draw(tree, used=()):
    """The topics for a frozen tree: ordered by a hash of its commit, so that nobody knows or chooses them before it is frozen.
    `used` names those of earlier sets."""
    require(re.fullmatch("[0-9a-f]{40}", tree), "a whole commit")
    taken = {s[1] for s in suite.SHOTS.values()} | set(used)

    def order(names):
        return [n for n in sorted(names, key=lambda n: sha256(f"c11-unseen-v1/{tree}/{n}".encode()).digest()) if n not in taken]

    out = {}
    for family, (series, count) in FAMILIES.items():
        chapters = order({r["project"] for r in masters.load() if r["project"].split("-")[0] in series})
        firsts = [next(c for c in chapters if c.startswith(s+"-")) for s in series]  # each series once, then whatever comes next
        out[family] = (firsts + [c for c in chapters if c not in firsts])[:count]
    out["3D with light"] = [order(topics)[0] for topics in SPACE.values()]
    out["illustrated film"] = order(FILMS)[:1]
    return out


def video(package, out, env, size, *flags):
    """`palladion master`, from the package to the closed file: seconds, and what it says of the pictures."""
    from . import film
    before = look()
    start = time.monotonic()
    done = subprocess.run([suite.BIN/"palladion", "master", package, "--preset", film.PRESETS[size], "--no-cache", "--json", "--out", out, *flags],
                          env=env, capture_output=True, text=True, timeout=1800)
    wall, beside = time.monotonic() - start, others(before, look())
    require(done.returncode == 0, f"no video: {done.stderr[-1500:]}")
    said = json.loads(done.stdout)["encode"]
    return dict(seconds=round(wall, 3), others=beside, bytes=Path(out).stat().st_size, fps=said["rate"][0]/said["rate"][1], **{k: said[k] for k in ("frames", "rendered", "renderer", "loop_refused")})


def look():
    return time.monotonic(), *ticks()


def others(before, after):
    """Processors at work between two looks but for this build's: what others run, and a script's own Python."""
    seconds = after[0]-before[0]
    busy = os.cpu_count() - (after[1]-before[1])/seconds
    return round(max(0, busy - worked([before[2], after[2]])[0]/seconds), 2)


GPU = dict(gpu="utilization.gpu", encoder="utilization.encoder", watts="power.draw.instant", mhz="clocks.sm")


def ticks():
    """Processor seconds since the machine started: idle ones, and those of each process of this build and each of its threads, {(process,): s, (process, thread): s}."""
    second, busy = os.sysconf("SC_CLK_TCK"), {}
    spent = lambda stat: sum(map(int, stat.read_text().rsplit(")", 1)[1].split()[11:13]))/second
    for process in Path("/proc").iterdir():
        try:
            if process.name.isdigit() and Path(os.readlink(process/"exe")).parent == suite.BIN:
                busy[process.name,] = spent(process/"stat")  # with its threads that ended
                busy.update({(process.name, thread.name): spent(thread/"stat") for thread in (process/"task").iterdir()})
        except OSError:  # it ended, or is another user's
            continue
    return sum(map(int, Path("/proc/stat").read_text().split("\n", 1)[0].split()[4:6]))/second, busy


def worked(looks):
    """Seconds that this build's processes worked from the first of the looks on, each to the last look it was in, and that the busiest of their threads did."""
    first, last = looks[0], {k: s for look in looks for k, s in look.items()}
    since = {k: s-first.get(k, 0) for k, s in last.items()}
    return sum(s for k, s in since.items() if len(k) == 1), max((s for k, s in since.items() if len(k) == 2), default=0)


@contextmanager
def load():
    """What the machine does meanwhile, filled in at the end: means of the GPU's own counters, how many processors this build keeps
    at work and how many all others do, and its busiest thread's share of the time. One near 1 is what everything else waits for."""
    found, looks, done = {}, [], Event()

    def watch():
        while True:
            looks.append(look())
            if done.is_set():
                return
            done.wait(.5)

    gpu = subprocess.Popen(["nvidia-smi", f"--query-gpu={','.join(GPU.values())}", "--format=csv,noheader,nounits", "--loop-ms=200"], stdout=subprocess.PIPE, text=True)
    watcher = Thread(target=watch)
    watcher.start()
    try:
        yield found
    finally:
        done.set()
        watcher.join()
        gpu.terminate()
        rows = [[float(v) for v in line.split(",")] for line in gpu.communicate()[0].splitlines() if line.count(",") == len(GPU)-1]
        wall = looks[-1][0] - looks[0][0]
        ours, thread = worked([b for _, _, b in looks])
        found.update({k: round(mean(v), 1) for k, v in zip(GPU, zip(*rows))}, looks=len(rows), processors=round(ours/wall, 2),
                     others=round(max(0, os.cpu_count() - (looks[-1][1]-looks[0][1])/wall - ours/wall), 2), thread=round(thread/wall, 2))


def shot(source, directory, env, size, watched=False, flags=(), lean=False, once=False):
    """One shot's reading. What fails is its result, beside whatever came before it. At 4K only the videos: a heavy film is hours.
    With `watched` one more video like the timed two is made while load() looks on, and `lean` leaves out the video of 8 bits. `flags` go to `palladion master`.
    `once`: only the first video, by a daemon that has made others, for a film whose every video takes many minutes.
    What is said over it nobody has recorded: `--rehearse` has silence of an estimated length for each sentence, and does nothing to a silent shot."""
    from . import film
    row, script = {}, directory/"scene.py"
    shutil.copytree(source, directory)
    whole = lambda r: {k: r[k] for k in ("wall_s", "plan_s", "draw_s", "join_s", "rendered", "kept")}
    try:
        if size in WHOLE and not once:
            row["nothing"] = whole(film.finish(script, directory/"out", env, size, "--rehearse"))
        else:
            done = subprocess.run([sys.executable, script, "--build", "--rehearse", "--out", directory/"out"], env=env, capture_output=True, text=True, timeout=1800)
            require(done.returncode == 0, f"no package: {done.stderr[-1500:]}")
        kept = directory/"written"  # the change is built into the same place
        shutil.copytree(directory/"out", kept, ignore=shutil.ignore_patterns("*.mp4"))
        package, = [p for p in (kept/"scene.film.json", kept/"scene.pldn") if p.exists()][:1]
        row["package"] = package.name
        if size not in WHOLE or flags or once:  # what the command made was made without them
            row["first"] = video(package, directory/"master.mp4", env, size, *flags)
            if once:
                return row
        # The command, or that one, made this very video in this daemon, so each of these is a later one.
        row["masters"] = [video(package, directory/"master.mp4", env, size, *flags) for _ in range(2)]
        if watched:
            with load() as row["load"]:
                extra = video(package, directory/"master.mp4", env, size, *flags)
            row["load"]["seconds"] = extra["seconds"]
        if size not in WHOLE:
            return row
        for _ in range(0 if lean else 2):  # the first opens its encoders anew
            row["eight_bits"] = video(package, directory/"eight_bits.mp4", env, size, "--bits", "8", *flags)
        if (source/"changed.py").exists():  # the wide set has none
            shutil.copyfile(source/"changed.py", script)
            row["changed"] = whole(film.finish(script, directory/"out", env, size, "--rehearse"))
    except (ValueError, subprocess.SubprocessError, OSError) as e:
        row["failed"] = str(e)[-2000:]
    return row


@contextmanager
def warm(directory, size, blobs):
    """The environment of a private daemon that has made one short film: its root is `TMPDIR` there. What stands in for the shots' speech
    is kept in `blobs`, which outlives the daemon, since another one masters the same packages. That film's speech was recorded, and is heard where the host's store has it.
    The GPU's programs that daemons have compiled are kept beside the readings, as a user's cache keeps them from one day to the next."""
    from . import executor, film
    compiled = blobs.parents[1]/"pipelines"
    with tempfile.TemporaryDirectory(prefix="c11-unseen-", dir="/tmp", ignore_cleanup_errors=True) as root:
        if compiled.exists():
            shutil.copytree(compiled, f"{root}/cache/pipelines")
        env = dict(os.environ, PALLADION_RUNTIME_DIR=root, PALLADION_CACHE_DIR=f"{root}/cache", PALLADION_DAEMON=str(suite.BIN/"palladiond"), PALLADION_DAEMON_IDLE_EXIT="600")
        try:
            (directory/"film").mkdir(parents=True)
            film.finish(film.stage(directory/"film", ("area_scale_native",))[0], directory/"out", env, size, "--no-cache", "--rehearse")
            yield dict(env, PALLADION_BLOB_ROOT=str(blobs), TMPDIR=root)
        finally:
            executor.stop_private(suite.BIN/"palladion", env)
            if (made := Path(root)/"cache/pipelines").exists():
                shutil.copytree(made, compiled, dirs_exist_ok=True)


def read(which, directory, sizes, names=None, watched=False, sharp=False, lean=False, edges=None, once=False):
    from . import film
    chosen = json.loads((SETS/which/"set.json").read_text())
    if names:
        chosen["shots"] = {n: chosen["shots"][n] for n in names}
    directory.mkdir()
    flags = (*(("--shutter-steps", "1") if sharp else ()), *(("--edges", edges) if edges else ()))
    record = dict(film.host(), set=which, flags=flags, shots=chosen["shots"], complete=False, sizes={})
    save = lambda: (directory/"reading.json").write_text(json.dumps(record, indent=1) + "\n")
    for size in sizes:
        rows, at = record["sizes"].setdefault(size, {}), directory/size
        again = lambda env, name: video(at/name/"written"/rows[name]["package"], at/name/"master.mp4", env, size, *flags)
        with warm(at/"warm", size, directory/"blobs") as env:
            for name in chosen["shots"]:
                own = Path(env["TMPDIR"])/"own"/name  # a script may keep its work in the system's temporary directory: its first run finds nothing there
                own.mkdir(parents=True)
                rows[name] = shot(SETS/which/name, at/name, dict(env, TMPDIR=str(own)), size, watched, flags, lean, once)
                save()
                print(size, name, json.dumps(rows[name]), flush=True)
            made = [n for n, row in rows.items() if size in WHOLE and len(row.get("masters", ())) == 2]
            for name in () if lean else made:  # once more, now that this daemon has made all the others
                again(env, name)  # the first opens its scene anew
                rows[name]["used"] = again(env, name)
                print(size, name, "after all the others", rows[name]["used"]["seconds"], flush=True)
        if made:  # what an author gets of a scene just written: a running daemon that has made others, and never this one
            with warm(at/"warm-again", size, directory/"blobs") as env:
                for name in made:
                    rows[name]["first"] = again(env, name)
                    print(size, name, "the first time", rows[name]["first"]["seconds"], flush=True)
        save()
    record["complete"] = True
    save()


def parts(kept, frames):
    """A shot's packages, the frames that each shows, and where the first of them stands in the video: [(package, first, end, start)]."""
    film, start, out = kept/"scene.film.json", 0, []
    if not film.exists():
        return [(kept/"scene.pldn", 0, frames, 0)]
    for s in json.loads(film.read_text())["shots"]:
        out.append((kept/s["package"], s["first"], s["end"], start))
        start += s["end"]-s["first"]
    return out


def against(task):
    """One moment of a flat shot against its exact area: both renderers' pictures, and the finished files."""
    from . import renderer_quality as quality
    directory, package, frame, at, fps, h = task
    movies = {n: quality.decoded(directory/f, at, fps, h*16//9, h, bits=b)
              for n, f, b in (("coverage2d", "master.mp4", 10), ("eight_bits", "eight_bits.mp4", 8)) if (directory/f).exists()}
    with tempfile.TemporaryDirectory(prefix="c11-unseen-") as tmp:
        try:
            return dict(frame=at, height=h, passes=quality.error(package, frame, h, Path(tmp), dict(os.environ), movies))
        except subprocess.CalledProcessError as e:  # 3D has no exact picture
            return dict(frame=at, height=h, refused=Path(e.cmd[0]).name)


def pictures(directory, jobs, names=None):
    """Six moments of each package at each size, drawn as renderer_quality.py draws them."""
    from . import renderer_quality as quality
    record, tasks = json.loads((directory/"reading.json").read_text()), []
    names = names or list(record["shots"])
    for size, rows in record["sizes"].items():
        for name, row in rows.items():
            if name in names and len(row.get("masters", ())) == 2:
                for i, (package, first, end, start) in enumerate(parts(directory/size/name/"written", row["masters"][0]["frames"])):
                    tasks += [(name, (directory/size/name, package, first+m, start+m, row["masters"][0]["fps"], int(size.split("x")[1])))
                              for m in quality.moments(f"{name}/{i}", end-first)]
    with ProcessPoolExecutor(jobs) as pool:
        done = list(zip((n for n, _ in tasks), pool.map(against, [t for _, t in tasks])))
    size = min(record["sizes"])
    rows = [dict(shot=n, rows=[r for m, r in done if m == n],
                 package_bytes=sum(p.stat().st_size for p in (directory/size/n/"written").rglob("*") if p.is_file())) for n in names]
    (directory/f"pictures-{names[0]}.json").write_text(json.dumps(rows, sort_keys=True) + "\n")


def accuracy(record, pictures, size):
    """{family: renderer_quality.py's figures over its flat shots, with the 8-bit file's beside the delivered one's}."""
    from . import renderer_quality as quality
    height, families = int(size.split("x")[1]), {n: about["family"] for n, about in record["shots"].items()}
    out = quality.score(pictures, height, families)
    for family, found in out.items():
        rows = [r["passes"]["eight_bits"]["file"][0] for s in pictures if families[s["shot"]] == family
                for r in s["rows"] if r["height"] == height and "eight_bits" in r.get("passes", ())]
        if rows:
            found["eight_bits"] = dict(luma=10*log10(255**2/mean(rows)))
    return out


def score(record, size):
    """{family: how many shots gave a video of the present renderer's, seconds for five minutes at 60 fps by the sum of their frames,
    the share of distinct pictures, the longest wait after a change; and which shots gave none}."""
    out = {}
    for name, about in record["shots"].items():
        out.setdefault(about["family"], []).append((name, record["sizes"][size][name]))
    for family, rows in out.items():
        good = [r for _, r in rows if len(r.get("masters", ())) == 2 and r["masters"][0]["renderer"] == "loop"]
        frames = sum(r["masters"][0]["frames"] for r in good)
        out[family] = dict(shots=len(good), missing=[n for n, r in rows if r not in good],
                           seconds=18000*sum(sum(m["seconds"] for m in r["masters"])/2 for r in good)/frames if frames else None,
                           distinct=sum(r["masters"][0]["rendered"] for r in good)/frames if frames else None,
                           changed=max((r["changed"]["wall_s"] for r in good if "changed" in r), default=None))
    return out


def settle(record, size, passes):
    """Where two passes over a shot are more than a tenth apart it is read twice more, and stands with the second quickest of the four.
    `passes` is every other reading of that size on the same host and tree; the record keeps the seconds of each. A first video during which
    others kept a processor or more busy is told apart as disturbed."""
    for name in record["shots"]:
        rows = sorted((r["sizes"][size][name] for r in passes+[record] if len(r["sizes"][size].get(name, {}).get("masters", ())) == 2), key=five_minutes)
        if rows:
            found = [round(five_minutes(r), 1) for r in rows]
            if max(found[0], found[-1]) > 1.1*min(found[0], found[-1]):
                require(len(found) == 4, f"{name}: {found} don't agree")
                record["sizes"][size][name] = rows[1]
            timed = [r["first"] for r in rows if "first" in r]
            quiet = [f for f in timed if f.get("others", 0) < 1] or timed  # it describes every frame twice, so a neighbour's work on the processors shows
            if timed and (len(timed) > 1 or quiet != timed):
                record["sizes"][size][name].update(firsts=sorted(f["seconds"] for f in quiet), disturbed=sorted(f["seconds"] for f in timed if f not in quiet))
            record.setdefault("passes", {})[name] = found


def pack(which, directories, name="reading"):
    """Readings of the same tree and host, a size or some of its shots each, as the set's record: NAME.json, and pictures.json, named alike."""
    require(name.startswith("reading"), "a name that starts with reading")
    found = [json.loads((d/"reading.json").read_text()) for d in directories]
    same = lambda r: {k: r.get(k) for k in ("set", "gpu", "flags")}
    require(all(r["complete"] and same(r) == same(found[0]) for r in found), "not one set's readings")
    read_ = {n: a for r in found for n, a in r["shots"].items()}
    record = dict(found[0], shots={n: a for n, a in json.loads((SETS/which/"set.json").read_text())["shots"].items() if n in read_}, sizes={}, commits={})
    del record["commit"]
    for r in found:
        for size, rows in r["sizes"].items():
            require(record["commits"].setdefault(size, r["commit"]) == r["commit"], f"{size}: two trees")
            packed = record["sizes"].setdefault(size, {})
            require(not packed.keys() & rows.keys(), f"{size}: read twice: {sorted(packed.keys() & rows.keys())}")
            packed.update(rows)
    settle(record, WHOLE[0], [json.loads(p.read_text()) for d in directories for p in sorted(d.glob("again-*.json"))])
    (SETS/which/f"{name}.json").write_text(json.dumps(record, indent=1) + "\n")
    seen = [json.loads(p.read_text()) for d in directories for p in sorted(d.glob("pictures-*.json"))]
    if seen:
        rows = [dict(shot=n, rows=[r for part in seen for s in part if s["shot"] == n for r in s["rows"]],
                     package_bytes=max((s["package_bytes"] for part in seen for s in part if s["shot"] == n), default=0)) for n in record["shots"]]
        (SETS/which/name.replace("reading", "pictures")).with_suffix(".json").write_text(json.dumps(rows, sort_keys=True, separators=(",", ":")) + "\n")


def five_minutes(row):
    """Seconds for 18,000 frames at the shot's own rate, or None without a video."""
    return 18000*mean(m["seconds"] for m in row["masters"])/row["masters"][0]["frames"] if len(row.get("masters", ())) == 2 else None


def newly(row):
    """Seconds of the first video of a scene, by a daemon that has made others: the mean of the passes. The first set's readings before the
    forty-ninth timed it inside the whole command only."""
    if "first" in row:
        return mean(row.get("firsts", (row["first"]["seconds"],)))
    return sum(row["nothing"][k] for k in ("plan_s", "draw_s", "join_s")) if "nothing" in row else None


def firsts(*records):
    """Five minutes of each family, the first time and again, in one reading after another. No first time where a shot's whole command
    is of another pass than its videos."""
    out = []
    for family in AIMS:
        cells = []
        for record in records:
            rows = [r for n, r in record["sizes"]["1920x1080"].items() if record["shots"][n]["family"] == family and five_minutes(r)]
            mixed = [n for n in record.get("waits_of_the_first_pass", ()) if record["shots"][n]["family"] == family]
            if rows:
                cells += ["–" if mixed else f"{18000*sum(map(newly, rows))/sum(r['masters'][0]['frames'] for r in rows):.0f}", f"{score(record, '1920x1080')[family]['seconds']:.0f}"]
        if cells:
            out.append(f"| {family} | " + " | ".join(cells) + " |")
    return out


def families(record):
    """The page's first table: each family beside its aim and the library."""
    small, large = (score(record, s) for s in ("1920x1080", "3840x2160"))
    out = ["| Seconds for five minutes | Aim | The library | **Unseen** | 4K | for 1,000 different pictures: the library | unseen |", "|---|---:|---:|---:|---:|---:|---:|"]
    for family, about in ((f, a) for f, a in AIMS.items() if f in small):
        s = small[family]
        thousand = f"{float(about['library'])*1000/about['different']:.2f}" if "different" in about else "–"
        held = ", ".join(dict.fromkeys(a["level"] for a in record["shots"].values() if a["family"] == family and "level" in a))
        out.append(f"| {family}{held and f', *{held}*'} | {about['aim']} | {about['library']} | **{s['seconds']:.1f}** | {large[family]['seconds']:.0f} | {thousand} | {s['seconds']/18/s['distinct']:.2f} |")
    return out


def spread(record, size="1920x1080"):
    """confidence.md's: how far a family's figure hangs on which shots are in it, by first videos."""
    out = ["| Seconds for five minutes | All its shots | Its quickest shot | Its slowest | Without any one of them |", "|---|---:|---:|---:|---:|"]
    five = lambda rows: 18000*sum(map(newly, rows))/sum(r["masters"][0]["frames"] for r in rows)
    for family in AIMS:
        rows = [r for n, r in record["sizes"][size].items() if record["shots"][n]["family"] == family and five_minutes(r)]
        if len(rows) > 1:
            each, less = sorted(five([r]) for r in rows), sorted(five([r for r in rows if r is not one]) for one in rows)
            out.append(f"| {family}, {len(rows)} shots | {five(rows):.0f} | {each[0]:.0f} | {each[-1]:.0f} | {less[0]:.0f} to {less[-1]:.0f} |")
    return out


def held(record, family):
    """What a family's unseen shots would take at 1080p with as many repeated pictures as the library's, if a repeated one cost nothing."""
    s = score(record, "1920x1080")[family]
    return s["seconds"]*AIMS[family]["different"]/18000/s["distinct"]


def table(record):
    """The page's row for each shot, by family."""
    small, large = (record["sizes"][s] for s in ("1920x1080", "3840x2160"))
    out = ["| Shot | Length, s | Different pictures | Five minutes of it, 1080p | 4K | Whole command, from nothing | of it script and package | After the change | of it script and package |",
           "|---|---:|---:|---:|---:|---:|---:|---:|---:|"]
    cell = lambda v, form: "–" if v is None else format(v, form)
    for family in dict.fromkeys(a["family"] for a in record["shots"].values()):
        out.append(f"| *{family}* | | | | | | | | |")
        for name in (n for n, a in record["shots"].items() if a["family"] == family):
            row = small[name]
            first = row["masters"][0] if row.get("masters") else None
            waits = [f(row.get(k)) for k in ("nothing", "changed") for f in (lambda r: r and r["wall_s"], script)]
            by = "".join(f", {record['shots'][name][k]}" for k in ("maker", "level") if k in record["shots"][name])
            out.append(f"| `{name}`{by} | {cell(first and first['frames']/first['fps'], '.0f')} | {cell(first and first['rendered']/first['frames'], '.0%')} | "
                       f"{cell(five_minutes(row), '.1f')} | {cell(five_minutes(large[name]), '.1f')} | " + " | ".join(cell(w, '.1f') for w in waits) + " |")
    return out


def again(judged, later, sharp):
    """A later landing's page: five minutes of each family, then a video of each shot, as `judged` had them, as a user of the `later`
    one gets them, and without the blur that it gives 3D. Shots without 3D are the same `sharp`."""
    small, large = WHOLE[0], "3840x2160"
    bare = {n: dict(r, masters=r["masters"][-1:]*2) for n, r in sharp["sizes"][small].items()}  # the first of the two made its pipelines too
    without = dict(later, sizes={small: {**later["sizes"][small], **bare}})
    out = ["| Seconds for five minutes | Aim | the forty-seventh | **the forty-eighth** | without blur | 4K, the forty-seventh | 4K |", "|---|---:|---:|---:|---:|---:|---:|"]
    old, new, still, wide, wider = score(judged, small), score(later, small), score(without, small), score(judged, large), score(later, large)
    blurred = {later["shots"][n]["family"] for n in sharp["shots"] if n != "orbits"}
    for family, about in AIMS.items():
        out.append(f"| {family} | {about['aim']} | {old[family]['seconds']:.1f} | **{new[family]['seconds']:.1f}** | {format(still[family]['seconds'], '.1f') if family in blurred else 'has none'} | "
                   f"{wide[family]['seconds']:.0f} | {wider[family]['seconds']:.0f} |")
    took = lambda r: mean(m["seconds"] for m in r["masters"]) if len(r.get("masters", ())) == 2 else None
    cell = lambda v: "–" if v is None else f"{v:.1f}"
    out += ["", "| Seconds a video | the forty-seventh | **the forty-eighth** | without blur | blur costs | 4K, the forty-seventh | 4K |", "|---|---:|---:|---:|---:|---:|---:|"]
    for name, row in later["sizes"][small].items():
        one = took(bare[name]) if name in bare and name != "orbits" else None
        out.append(f"| `{name}` | {cell(took(judged['sizes'][small][name]))} | **{cell(took(row))}** | {cell(one)} | {f'{took(row)/one:.1f} times' if one else '–'} | "
                   f"{cell(took(judged['sizes'][large][name]))} | {cell(took(later['sizes'][large][name]))} |")
    return out + ["", *waits(judged, later)]


def waits(before, now):
    """What an author waits for: the whole command of each shot, one landing's value and then the next one's."""
    small, cell = WHOLE[0], lambda v: "–" if v is None else f"{v:.1f}"
    out = ["| Whole command, s | from nothing | of it script and package | after the change | of it script and package |", "|---|---:|---:|---:|---:|"]
    for name, row in now["sizes"][small].items():
        pairs = [[f(r["sizes"][small][name].get(k)) for r in (before, now)] for k in ("nothing", "changed") for f in (lambda r: r and r["wall_s"], script)]
        out.append(f"| `{name}` | " + " | ".join(f"{cell(a)} → {cell(b)}" for a, b in pairs) + " |")
    return out


def landings(before, now, sharp):
    """The newest landing's page: five minutes of each family and a video of each shot, the first time, as a user gets them, beside the landing
    `before`; then again, without the blur that 3D has, and at 4K. `sharp` holds the shots that have blur."""
    small, large = WHOLE[0], "3840x2160"
    frames = lambda rows: sum(r["masters"][0]["frames"] for r in rows)
    cell = lambda v: "–" if v is None else f"{v:.0f}" if v >= 100 else f"{v:.1f}"
    rows = lambda record, size, names: [r for n in names if (r := record["sizes"].get(size, {}).get(n)) and len(r.get("masters", ())) == 2]
    of = lambda record, size, names, seconds: (18000*sum(v)/frames(found) if len(found := rows(record, size, names)) == len(names) > 0 and None not in (v := [seconds(r) for r in found]) else None)
    bare = dict(sizes={small: {**now["sizes"][small], **{n: {k: v for k, v in r.items() if k != "nothing"} for n, r in sharp["sizes"][small].items()}}})  # its whole command has the blur
    later = lambda r: mean(m["seconds"] for m in r["masters"])
    out = ["| Seconds for five minutes | Aim | the landing before | **the first time** | again | the first time without blur | 4K, the first time | again |", "|---|---:|---:|---:|---:|---:|---:|---:|"]
    line = lambda label, names, five: out.append(f"| {label} | {cell(five(before, small, names, newly))} | **{cell(five(now, small, names, newly))}** | {cell(five(now, small, names, later))} | "
        f"{cell(five(bare, small, names, newly)) if set(names) & sharp['shots'].keys() else 'has none'} | "
        f"{cell(five(now, large, names, newly))} | {cell(five(now, large, names, later))} |")
    for family, about in AIMS.items():
        line(f"{family} | {about['aim']}", [n for n, a in now["shots"].items() if a["family"] == family], of)
    out += ["", "| Seconds a video | the landing before | **the first time** | again | the first time without blur | 4K, the first time | again |", "|---|---:|---:|---:|---:|---:|---:|"]
    one = lambda record, size, names, seconds: seconds(found[0]) if (found := rows(record, size, names)) else None
    for name in now["shots"]:
        line(f"`{name}`", [name], one)
    return out


def script(whole):
    """Seconds of a whole command before the renderer is asked for a picture."""
    return whole and whole["wall_s"]-whole["plan_s"]-whole["draw_s"]-whole["join_s"]


def slowed(record):
    """{shot: seconds of its videos, and of the one after all the other shots} where the two are more than a tenth apart: the
    daemon keeps something of what it made before, and the reading depends on its order."""
    pairs = {n: (mean(m["seconds"] for m in r["masters"]), r["used"]["seconds"]) for n, r in record["sizes"].get(WHOLE[0], {}).items() if "used" in r}
    return {n: (round(a, 2), b) for n, (a, b) in pairs.items() if max(a, b) > 1.1*min(a, b)}


def loads(record):
    """What each shot leaves idle, where a reading watched it."""
    rows = [(size, n, r["load"]) for size, shots in record["sizes"].items() for n, r in shots.items() if "load" in r]
    return ["| Shot | A video, s | GPU | Encoder | Power, W | Clock, MHz | Processors at work | of others | Busiest thread |", "|---|---:|---:|---:|---:|---:|---:|---:|---:|",
            *(f"| `{n}`, {size.split('x')[1]}p | {r['seconds']:.1f} | {r['gpu']:.0f}% | {r['encoder']:.0f}% | {r['watts']:.0f} | {r['mhz']:.0f} | {r['processors']:.1f} | {r['others']:.1f} | {r['thread']:.0%} |" for size, n, r in rows)] if rows else []


def compared(record, seen):
    """The page's table of flat pictures against their exact area. Shots with 3D in them have none."""
    out = ["| Against the exact area | Shots, pictures | the 2D pass before | **2D pass** | pixels more than 8 codes off, in a million | finished file, luma | the same with 8 bits |",
           "|---|---:|---:|---:|---:|---:|---:|"]
    for size, label in (("1920x1080", "1080p"), ("3840x2160", "4K")):
        for family, q in accuracy(record, seen, size).items():
            new = q["coverage2d"]
            eight = f"{q['eight_bits']['luma']:.1f} dB" if "eight_bits" in q else "–"
            out.append(f"| {family}, {label} | {q['shots']}, {q['moments']} | {q['tier0']['psnr']:.1f} dB | **{new['psnr']:.1f} dB** | {q['tier0']['over_ppm']:.0f} → {new['over_ppm']:.0f} | "
                       f"{new['luma']:.1f} dB | {eight} |")
    return out


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    p = sub.add_parser("draw", help="the topics that a frozen tree's commit gives")
    p.add_argument("tree", help="the whole commit")
    p.add_argument("--used", nargs="*", default=(), help="topics of earlier sets")
    p = sub.add_parser("read", help="on a booked device under tools/measure")
    p.add_argument("set")
    p.add_argument("directory", type=Path)
    p.add_argument("--sizes", nargs="+", default=["1920x1080", "3840x2160"])
    p.add_argument("--shots", nargs="+", help="only these: before and after a change, once the set is read")
    p.add_argument("--load", action="store_true", help="one more video of each, untimed, while the GPU, its encoder and the processors are watched")
    p.add_argument("--sharp", action="store_true", help="without the motion blur that a finished video's 3D has from the forty-eighth on: beside readings from before it")
    p.add_argument("--edges", choices=("samples", "areas", "every"), help="how sharp frames have the edges of solids, from the fifty-second on; a video's default is samples")
    p.add_argument("--lean", action="store_true", help="without the video of 8 bits and the one after all the other shots: half the time")
    p.add_argument("--once", action="store_true", help="only the first video of each, by a daemon that has made others: for films of many minutes")
    p = sub.add_parser("pictures", help="untimed: a reading's flat pictures against the exact area")
    p.add_argument("directory", type=Path)
    p.add_argument("--jobs", type=int, default=6)
    p.add_argument("--shots", nargs="+", help="only these, where a reading's files are on two machines")
    p = sub.add_parser("pack", help="readings of one tree as the set's record")
    p.add_argument("set")
    p.add_argument("directories", type=Path, nargs="+")
    p.add_argument("--name", default="reading", help="another reading of the set, beside the one it was judged by")
    p = sub.add_parser("again", help="a later landing's tables beside the reading that a set was judged by")
    p.add_argument("set")
    p.add_argument("names", nargs=2, metavar="NAME", help="the records: as delivered, and without blur")
    p = sub.add_parser("landings", help="the newest landing's tables, by first videos")
    p.add_argument("set")
    p.add_argument("names", nargs=3, metavar="NAME", help="the records: of the landing before, of this one, and of this one without blur")
    p = sub.add_parser("score", help="a reading's figures by family")
    p.add_argument("directory", type=Path)
    args = parser.parse_args()
    if args.command == "draw":
        for family, topics in draw(args.tree, args.used).items():
            print(family, *topics, sep="\n  ")
    elif args.command == "read":
        read(args.set, args.directory.resolve(), args.sizes, args.shots, args.load, args.sharp, args.lean, args.edges, args.once)
    elif args.command == "pictures":
        pictures(args.directory.resolve(), args.jobs, args.shots)
    elif args.command == "pack":
        pack(args.set, args.directories, args.name)
    elif args.command == "again":
        judged, later, sharp = (json.loads((SETS/args.set/f"{n}.json").read_text()) for n in ("reading", *args.names))
        print(*again(judged, later, sharp), "", *loads(later), sep="\n")
    elif args.command == "landings":
        before, now, sharp = (json.loads((SETS/args.set/f"{n}.json").read_text()) for n in args.names)
        print(*landings(before, now, sharp), "", *waits(before, now), "", *loads(now), sep="\n")
    else:
        record, seen = json.loads((args.directory/"reading.json").read_text()), args.directory/"pictures.json"
        if len(record["sizes"]) == 2:
            print(*families(record), "", *table(record), "", *(compared(record, json.loads(seen.read_text())) if seen.exists() else ()), sep="\n")
        if WHOLE[0] in record["sizes"]:
            print("Five minutes at 1080p, the first time and again:", *firsts(record), "", sep="\n")
        print(*loads(record), "", sep="\n")
        print("After all the other shots a tenth slower or quicker:", slowed(record) or "none", "\n")
        print(json.dumps({size: dict(speed=score(record, size), **(dict(pictures=accuracy(record, json.loads(seen.read_text()), size)) if seen.exists() else {}))
                          for size in record["sizes"]}, indent=1))
