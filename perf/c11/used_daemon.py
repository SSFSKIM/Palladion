"""Whether a daemon slows down or grows with what it has made. See used-daemon.md.

    tools/env tools/measure --quiet-gpu python3 -u -B -m perf.c11.used_daemon NEW_DIRECTORY [--rounds 4]
    tools/env tools/measure --quiet-gpu python3 -u -B -m perf.c11.used_daemon NEW.json --packages DIRECTORY --videos kirchhoff*8 cats kirchhoff*3
    tools/env python3 -B -m perf.c11.used_daemon                 # the table, from the record

One daemon works through an author's day. In each round it takes edits of several scenes in turn, each `palladion preview
scene.py --at T` with its contact sheet, and makes the finished videos of other shots. Before the first round and after each, the
same few probes are timed: videos of two shots, and an edit's picture. What the daemon holds is read then too."""
import argparse
import json
import os
from pathlib import Path
import statistics
import subprocess
import tempfile
import time

from . import edit_preview, executor, film, renderer_quality, suite, unseen
from .edit_during_master import PALLADION, master
from .evidence import require

RECORD = Path(__file__).with_name("used-daemon.json")
PROBES = ("projectile", "raindrop")  # a light video, whose frames wait for whatever the daemon does between them, and a heavy one
EDITED = ("illustration", "live_tangent", "recap", "classroom", "expr_surface")
MADE = ("vertex_form", "illustration", "physics", "gears", "worked", "four_shapes", "volume", "cube_shell")


LOOK = 1.5  # seconds


class Scene:
    """A scene that is edited, with a text for each edit that never came before."""
    def __init__(self, name, root, env):
        self.name, self.env, self.count = name, env, 0
        self.script, self.text = edit_preview.stage(name, root)

    def edit(self, *flags):
        time.sleep(LOOK)  # at the picture before; the next builder loads meanwhile
        _, at, old, new = edit_preview.SCENES[self.name]
        self.count += 1
        return edit_preview.run([PALLADION, "preview", self.script, "--at", at, "--out", self.script.parent/"o", *flags],
                                self.script, self.text.replace(old, new.format(self.count + 16)), self.env)["picture"]


def held(root):
    """Megabytes of memory and of the GPU's that the private daemon holds."""
    pid, = [p.name for p in Path("/proc").iterdir() if p.name.isdigit() and serves(p, root)]
    memory, = [int(line.split()[1])/1024 for line in Path(f"/proc/{pid}/status").read_text().splitlines() if line.startswith("VmRSS:")]
    said = subprocess.run(["nvidia-smi", "--query-compute-apps=pid,used_memory", "--format=csv,noheader,nounits"], capture_output=True, text=True).stdout
    return dict(memory_mb=round(memory), gpu_mb=sum(int(line.split(",")[1]) for line in said.splitlines() if line.split(",")[0] == pid))


def serves(process, root):
    try:
        return "palladiond" in os.readlink(process/"exe") and root in (process/"cmdline").read_text()
    except OSError:
        return False


look = lambda: (time.monotonic(), *unseen.ticks())


def others(before, after):
    """Processors at work between two looks but for this build's: the edits' own Python, and whatever others run."""
    seconds = after[0]-before[0]
    busy = os.cpu_count() - (after[1]-before[1])/seconds
    return round(max(0, busy - unseen.worked([before[2], after[2]])[0]/seconds), 2)


def measure(directory, rounds, edits, made):
    directory.mkdir()
    for name in {*PROBES, *made}:
        renderer_quality.package(name, directory)
    record = dict(film.host(), probes=PROBES, edited=EDITED, made=made, complete=False, rows=[])
    with tempfile.TemporaryDirectory(prefix="c11-used-", dir="/tmp") as root:
        env = dict(os.environ, PALLADION_RUNTIME_DIR=root, PALLADION_CACHE_DIR=f"{root}/cache", PALLADION_FRAME_PATH="", PALLADION_DAEMON_IDLE_EXIT="600",
                   PALLADION_DAEMON=str(suite.BIN/"palladiond"))
        video = lambda name: (lambda m: round(m["end"]-m["start"], 3))(master(directory/f"{name}.pldn", "master-1080p", env, directory))
        try:
            projects = Path(root)/"projects"
            projects.mkdir()
            scenes = {n: Scene(n, projects, env) for n in EDITED + ("vertex_form",)}
            for name in PROBES:  # a daemon's first videos and pictures aren't what is asked
                video(name)
            for _ in range(3):
                scenes["vertex_form"].edit("--no-sheet")
            for n in range(rounds+1):
                if n:
                    for k in range(edits):
                        scenes[EDITED[k % len(EDITED)]].edit()
                    for name in made:
                        video(name)
                before = look()
                row = dict(edits=n*edits, videos=n*len(made), **{p: [video(p) for _ in range(4)][1:] for p in PROBES})  # the first opens its scene anew
                row["picture"] = [round(scenes["vertex_form"].edit("--no-sheet"), 3) for _ in range(5)]
                row["others"] = others(before, look())
                record["rows"].append(dict(row, **held(root)))
                (directory/"record.json").write_text(json.dumps(record, indent=1) + "\n")
                print(*table(record)[-1:], flush=True)
        finally:
            executor.stop_private(PALLADION, env)
            for _ in range(200):  # the spare builder's keeper sees its daemon go, and goes
                if not list(Path(root).glob("spare-*.sock")):
                    break
                time.sleep(.02)
    record["complete"] = True
    (directory/"record.json").write_text(json.dumps(record, indent=1) + "\n")


def in_turn(out, packages, plan):
    """Videos without blur in one daemon, in the order given (SHOT or SHOT*TIMES): [[shot, [seconds, ...], others' processors], ...]. DIRECTORY/SHOT is what `scene.py --build --out` made."""
    rows = []
    with tempfile.TemporaryDirectory(prefix="c11-used-", dir="/tmp") as root:
        env = dict(os.environ, PALLADION_RUNTIME_DIR=root, PALLADION_CACHE_DIR=f"{root}/cache", PALLADION_DAEMON=str(suite.BIN/"palladiond"), PALLADION_DAEMON_IDLE_EXIT="600")
        try:
            for name, _, times in (item.partition("*") for item in plan):
                package = next(p for p in (packages/name/"scene.film.json", packages/name/"scene.pldn") if p.exists())
                before = look()
                took = [unseen.video(package, Path(root)/"v.mp4", env, unseen.WHOLE[0], "--shutter-steps", "1")["seconds"] for _ in range(int(times or 1))]
                rows.append((name, took, others(before, look())))
                print(*rows[-1], flush=True)
        finally:
            executor.stop_private(PALLADION, env)
    out.write_text(json.dumps(rows) + "\n")


def table(record):
    """The page's: a row for each time the daemon was asked."""
    middle = lambda v: f"{statistics.median(v):.2f}"
    return [f"| Edits before | Videos before | {' | '.join(f'`{p}`, s' for p in record['probes'])} | An edit's picture, s | Memory, MB | GPU memory, MB | Other processors at work |",
            "|---:|---:|" + "---:|"*len(record["probes"]) + "---:|---:|---:|---:|",
            *(f"| {r['edits']} | {r['videos']} | {' | '.join(middle(r[p]) for p in record['probes'])} | {middle(r['picture'])} | {r['memory_mb']:,} | {r['gpu_mb']:,} | {r['others']:.1f} |"
              for r in record["rows"])]


def after_heavy(record):
    """The page's second table: a shot after a heavier one, in a daemon of its own and in one film. Rows beside a whole processor of others' work are left out."""
    def rows(runs, *names):
        """The videos of the last of the names wherever they come in this order."""
        return [run[i+len(names)-1][1] for run in runs for i in range(len(run)-len(names)+1)
                if [r[0] for r in run[i:i+len(names)]] == list(names) and run[i+len(names)-1][2] < 1]
    cells = lambda found: "; ".join(" ".join(f"{s:.1f}" for s in took) for took in found)
    return [f"  | {label} | {' | '.join(cells(rows(record['own_sizes'][k]['runs'], *names)) for k in ('before', 'after'))} |"
            for label, names in (("`kirchhoff` after `cats`, four videos in turn", ("cats", "kirchhoff")), ("a film of 60 frames of each of `cats`' shots and then `kirchhoff`", ("heavy_first",)),
                                 ("the same film with `kirchhoff` first", ("heavy_last",)))]


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("directory", type=Path, nargs="?", help="where the measurement goes; without it, the table from the record")
    parser.add_argument("--rounds", type=int, default=4)
    parser.add_argument("--edits", type=int, default=25, help="in each round")
    parser.add_argument("--packages", type=Path, help="the shots of --videos, built")
    parser.add_argument("--videos", nargs="+", metavar="SHOT[*TIMES]", help="only these videos, in this order")
    parser.add_argument("--only", choices=("edits", "videos"), help="which of the two makes it grow")
    parser.add_argument("--pack", type=Path, nargs=4, metavar=("DAY", "EDITS", "VIDEOS", "UNSEEN"), help="these become the record: a day, the memory of one of edits alone and one of videos alone, and a file of --videos")
    options = parser.parse_args()
    if options.videos:
        return in_turn(options.directory, options.packages, options.videos)
    if options.directory:
        return measure(options.directory.resolve(), options.rounds, 0 if options.only == "videos" else options.edits, () if options.only == "edits" else MADE)
    if options.pack:
        record, edits, videos = (json.loads((d/"record.json").read_text()) for d in options.pack[:3])
        require(all(r["complete"] and r["commit"] == record["commit"] for r in (record, edits, videos)), "one ended early, or two trees")
        record["alone"] = dict(edits=[(r["edits"], r["memory_mb"]) for r in edits["rows"]], videos=[(r["videos"], r["memory_mb"]) for r in videos["rows"]])
        record["unseen"] = json.loads(options.pack[3].read_text())
        RECORD.write_text(json.dumps(record, separators=(",", ":")) + "\n")
    print(*table(json.loads(RECORD.read_text())), sep="\n")


if __name__ == "__main__":
    main()
