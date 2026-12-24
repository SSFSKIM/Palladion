"""A five-minute film, finished again after an edit: when each part of the author's one command is over. See film-edit.md.

    tools/env tools/measure --quiet-gpu python3 -u -B -m perf.c11.film_edit NEW_DIRECTORY [--size 3840x2160] [--command python]"""
import argparse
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

from . import film, suite
from .evidence import require

# The first six of film.py's shots, in its order: 9,280 frames at 30 fps, 5 minutes 9 seconds.
SHOTS = film.SHOTS[:6]
COMMANDS = dict(python=([sys.executable], ()), preview=([suite.BIN/"palladion", "preview"], ("--no-sheet",)))
# Each a shot after the other. Only two shots have room for the long line, so there the words change three times.
EDITS = dict(picture=SHOTS, longer=SHOTS, words=("worked", "impulse", "worked"))
FIRST = re.compile(r"'(s\d+)', (AREA|SEAMS)\)")
FILM = '''"""Six shots of the library, each in a file of its own, as an author keeps them."""
import palladion as P

if __name__ == "__main__":
    P.run(P.Film({}))
'''
SHOT = '''"""{name}, with what is said over it."""
import palladion as P

from lesson import AREA, SEAMS, told


def scene():
    return told("{name}", "{script}", frames={frames}, held=0, said=[
{said}    ])


if __name__ == "__main__":
    P.run(scene())
'''


def stage(root, names=SHOTS):
    """The film as an author's project: film.py, a file for each shot, what they share, and each shot's lock."""
    takes = {name: json.loads(path.read_text()) for name, path in film.TAKES.items()}
    data = suite.catalog(list(names))
    require(not data["gaps"] and all(s["fps"] == film.FPS for s in data["shots"]), "a shot is missing or at another rate")
    voices, spoken = [], []
    for name, take in takes.items():
        spec = dict(take["request"]["spec"])
        spoken.append(f"{name.upper()} = {spec.pop('seed')}, {spec.pop('text')!r}")
        voices.append(spec)
    require(voices[0] == voices[1], "one voice speaks the film")
    text = Path(__file__).with_name("film").joinpath("lesson.py").read_text()
    (root/"lesson.py").write_text(text.replace("@SPOKEN@", "\n".join([f"VOICE = {voices[0]!r}", *spoken])))
    said, start, project = film.speech(data["shots"], {k: t["media"]["duration_flicks"]/film.FLICKS for k, t in takes.items()}), 0, "palladion-c11-film-edit"
    for shot in data["shots"]:
        name, lines = shot["name"], ""
        suite.stage(shot, root)
        for n in said:
            if start <= n["frame"] < start + shot["frames"]:
                lines += f"        ({n['frame'] - start}, {n['id']!r}, {n['take'].upper()}),\n"
                bind(root, name, n["id"], n["take"], project)
        (root/f"{name}.py").write_text(SHOT.format(name=name, script=shot["script"], frames=shot["frames"], said=lines))
        start += shot["frames"]
    (root/"palladion.json").write_text(json.dumps(dict(format="palladion.project/1", project=project)))
    (root/"film.py").write_text(FILM.format(", ".join(f'P.Shot("{n}.py")' for n in names)))
    return root/"film.py"


def bind(root, name, line, take, project="palladion-c11-film-edit"):
    """The take of a line in its shot's lock, as the materializer leaves it once the words are spoken."""
    lock = root/f"{name}.lock/assets/narr"/f"{line}.json"
    lock.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(film.TAKES[take], lock)
    (lock.parents[2]/"lock.json").write_text(json.dumps(dict(format="palladion.lock/1", project=project, scene=name)))


def edit(root, name, kind):
    """What an author changes in one shot, on top of whatever was changed before: its registered revision, a second more, or the
    words of its first line, spoken already: the long line for the short one, or back."""
    script = root/f"{name}.py"
    if kind == "picture":
        shot, = suite.catalog([name])["shots"]
        return suite.edit(shot, root/shot["script"])
    old = script.read_text()
    if kind == "longer":
        require(old.count("held=0") == 1, "made longer already")
        return script.write_text(old.replace("held=0", "held=1"))
    line, take = FIRST.search(old).groups()
    other = dict(SEAMS="AREA", AREA="SEAMS")[take]
    bind(root, name, line, other.lower())
    script.write_text(FIRST.sub(lambda m: m[0].replace(take, other), old, count=1))


def run(which, script, out, env, size, change=lambda: None):
    """The command from the edit on, and when what it leaves was there: seconds after the edit was saved."""
    command, flags = COMMANDS[which]
    began = time.time_ns()
    change()
    done = subprocess.run([*command, script, "--encode", "--preset", film.PRESETS[size], "--size", size, "--out", out, *flags],
                          env=env, cwd=script.parent, capture_output=True, text=True, timeout=600)
    whole = (time.time_ns() - began)/1e9
    require(done.returncode == 0, f"{script.name}: {done.stderr[-2000:]}")
    report = json.loads((out/"report.json").read_text())
    after = lambda stamp: round((stamp - began)/1e9, 3)
    video, scenes = (out/"film.mp4").stat(), {}
    for s in report["shots"]:
        there, own = (out/s["report"]).stat(), json.loads((out/s["report"]).read_text())
        for part, name in (("expression_nodes", "nodes"), ("wire_writer", "writer")):  # Python's own are several times slower
            require(own[part][name] == "compiled", f"timed without the build's compiled {name}: {own[part].get('reason')}")
        build = next(j for j in own["jobs"] if j["job"] == "build")
        scenes[s["name"]] = dict(over=after(there.st_mtime_ns), compiled=own["builder_seconds"], build=build["job_seconds"])
    jobs = {j["job"]: j for j in report["jobs"]}
    return dict(whole=round(whole, 3), scenes=scenes, film_file=after((out/"film.film.json").stat().st_mtime_ns),
                video_written=after(video.st_mtime_ns), video_named=after(video.st_ctime_ns), ahead=report.get("ahead"),
                master=dict(plan=jobs["encode"]["plan_seconds"], job=jobs["encode"]["job_seconds"], join=jobs["master"]["join_seconds"],
                            sound=jobs["master"]["mix_seconds"], sound_kept=jobs["master"]["sound_kept"],
                            **{k: jobs["encode"][k] for k in ("frames", "rendered", "chunks", "chunks_made")}))


def gone(runtime, wait=15):
    """Waits for the ready process that `palladion preview` leaves for the next edit: it ends by itself once its daemon has."""
    def ours():
        for p in Path("/proc").glob("[0-9]*/environ"):
            try:
                if f"PALLADION_RUNTIME_DIR={runtime}".encode() in p.read_bytes().split(b"\0") and int(p.parent.name) != os.getpid():
                    yield p.parent.name
            except OSError:
                pass  # another user's, or over already
    until = time.monotonic() + wait
    while any(ours()) and time.monotonic() < until:
        time.sleep(.2)


def sitting(directory, size, commands):
    """For each command a project of its own, edited in place shot after shot, each time into the same output, as at a desk."""
    from . import executor
    record = dict(film.host(), size=size, shots=list(SHOTS), complete=False, rows=[])
    directory.mkdir()
    with tempfile.TemporaryDirectory(prefix="c11-edit-", dir="/tmp") as runtime:
        env = dict(os.environ, PALLADION_RUNTIME_DIR=runtime, PALLADION_CACHE_DIR=str(directory/"cache"),
                   PALLADION_DAEMON=str(suite.BIN/"palladiond"), PALLADION_DAEMON_IDLE_EXIT="600")
        try:
            for which in commands:
                root = directory/which
                root.mkdir()
                script, out = stage(root), root/"film.out"
                shutil.rmtree(directory/"cache", ignore_errors=True)  # each command makes its own chunks
                # From nothing, and twice unchanged: the daemon, the ready process and what the film keeps of its last run are there.
                turns = [(None, "nothing"), (None, "unchanged"), (None, "unchanged"),
                         *((n, k) for k, names in EDITS.items() for n in names), (None, "unchanged")]
                for name, kind in turns:
                    time.sleep(2)  # an author looks before the next edit; the next ready process loads
                    row = run(which, script, out, env, size, lambda: name and edit(root, name, kind))
                    record["rows"].append(dict(command=which, edited=name, kind=kind, **row))
                    (directory/"sitting.json").write_text(json.dumps(record, indent=1) + "\n")
                    print(which, kind, name, row["whole"], json.dumps(row["master"]), row["ahead"], flush=True)
        finally:
            executor.stop_private(suite.BIN/"palladion", env)
            gone(runtime)
    record["complete"] = True
    (directory/"sitting.json").write_text(json.dumps(record, indent=1) + "\n")


def told(sittings, command, kind):
    """Medians over an edit's shots, in seconds after it was saved: its own scene over, the last scene over, the video written and
    named, the command over."""
    rows = []
    for sitting in sittings:
        mine = [r for r in sitting["rows"] if (r["command"], r["kind"]) == (command, kind)]
        rows += mine[1:] if kind == "unchanged" else mine  # the first makes what the later ones go by
    take = lambda f: median(map(f, rows))
    return dict(edits=len(rows), own=take(lambda r: r["scenes"][r["edited"]]["over"]) if rows[0]["edited"] else None,
                scenes=take(lambda r: max(s["over"] for s in r["scenes"].values())), written=take(lambda r: r["video_written"]),
                named=take(lambda r: r["video_named"]), whole=take(lambda r: r["whole"]), slowest=max(r["whole"] for r in rows),
                sound=take(lambda r: r["master"]["sound"]), missed=sum(bool(r["ahead"]) and not r["ahead"]["used"] for r in rows))


# film-edit.json's sittings as film-edit.md shows them: {landing: {size: [sitting, ...]}}.
RECORD = Path(__file__).with_name("film-edit.json")
SAYS = dict(picture="one shot's picture", longer="one shot a second longer", words="one line in other words", unchanged="nothing")


def tables(record):
    """The page's, as lines."""
    out = []
    for size, title in zip(film.PRESETS, ("1080p", "4K"), strict=True):
        columns = [(landing, c) for landing in record if size in record[landing] for c in COMMANDS]
        out += ["", f"| Seconds, {title}, median (slowest) | " + " | ".join(f"{l}, `{'python3' if c == 'python' else 'palladion preview'}`" for l, c in columns) + " |",
                "|---"+"|---:"*len(columns)+"|"]
        for kind, label in SAYS.items():
            cells = [told(record[landing][size], c, kind) for landing, c in columns]
            out.append(f"| {label} | " + " | ".join(f"{t['whole']:.2f} ({t['slowest']:.2f})" for t in cells) + " |")
    last = list(record)[-1]
    kinds = list(SAYS)
    found = [told(record[last]["1920x1080"], "preview", k) for k in kinds]
    out += ["", f"| Seconds after the edit, {last}, 1080p, `palladion preview` | " + " | ".join(SAYS[k] for k in kinds) + " |", "|---"+"|---:"*len(kinds)+"|"]
    for key, label in dict(own="the edited shot is built", scenes="every shot is built", written="the new video is written", named="and has its name", whole="the command is over").items():
        out.append(f"| {label} | " + " | ".join("–" if t[key] is None else f"{t[key]:.2f}" for t in found) + " |")
    return out[1:]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("directory", type=Path, nargs="?", help="where a sitting goes; without it, the page's tables")
    parser.add_argument("--pack", nargs=2, action="append", metavar=("LANDING", "DIRECTORY"), help="write the record anew from these sittings")
    parser.add_argument("--add", nargs="+", metavar=("LANDING", "DIRECTORY"), help="a landing's sittings into the record as it is")
    parser.add_argument("--size", choices=film.PRESETS, default="1920x1080")
    parser.add_argument("--command", nargs="+", choices=COMMANDS, default=list(COMMANDS))
    args = parser.parse_args()
    if args.pack or args.add:
        record = json.loads(RECORD.read_text()) if args.add else {}
        for landing, directory in args.pack or [(args.add[0], d) for d in args.add[1:]]:
            taken = json.loads((Path(directory)/"sitting.json").read_text())
            require(taken["complete"], f"{directory} is not complete")
            record.setdefault(landing, {}).setdefault(taken["size"], []).append(taken)
        RECORD.write_text(json.dumps(record, separators=(",", ":")) + "\n")
    if args.directory:
        sitting(args.directory.resolve(), args.size, args.command)
    else:
        print("\n".join(tables(json.loads(RECORD.read_text()))))
