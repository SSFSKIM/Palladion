"""Whole films by two landings, one after the other on one quiet card: whether a landing made anybody's film slower. See landed.md.

    python3 -B -m perf.c11.landed BEFORE NOW OUT [--films SET/SHOT ... | --lot TEXT] [--explained SET/SHOT="why" ...]

BEFORE and NOW are checkouts with their programs in build/release. Each draws the same films as finished 1080p videos by a palladiond
of its own, from its own copy of the script (a landing that renames a word writes the scripts anew) or, where it has none, from this one's, and OUT/landed.json has what each took. It ends with 1 where a film takes more than MOST times as long as
before and nobody says why. Needs the card and the processors for itself (tools/measure --quiet-gpu); ten to fifteen minutes."""
import argparse
from contextlib import contextmanager
from hashlib import sha256
import json
import os
from pathlib import Path
import shutil
from statistics import mean, median
import subprocess
import sys
import tempfile
import time

from .evidence import require

HERE = Path(__file__).resolve().parent
MOST = 1.2
ALWAYS = "wide/1/buildings_and_cities"  # six times as long with the fifty-second, by a wait that no pass and no frame showed
WARM = "wide/1/history"  # what each daemon draws first: the shortest film with lamps, not compared
# Films of the recorded sets by authors outside this work that took 7 to 45 seconds on the fifty-first (3D under lamps) and 1 to 10 (flat), made from
# tracked files alone: wide/1/astronomy opens pictures and a face that its make/ builds, which are in no commit.
LIT = ("wide/1/language_and_letters", "wide/1/mathematics_in_space", "wide/1/life_and_the_body", "wide/1/food", "wide/1/animals_and_people", "wide/1/music", "wide/1/drawn_and_strange",
       "wide/1/medicine", "unseen/2/lens_aperture", "unseen/2/life_star", "unseen/1/saddle", "unseen/1/hub_gear", "unseen/1/reading_room", "unseen/1/container_port")
FLAT = ("unseen/2/riemann_sums", "unseen/2/graphs", "unseen/2/computing_limits", "unseen/2/asymptotes", "unseen/2/1d_motion", "unseen/2/atom_spectra", "unseen/2/molarity_representations", "unseen/2/properties_k",
        "unseen/1/accumulation", "unseen/1/fourier", "unseen/1/orbits", "unseen/1/kirchhoff")
METER = ("frame_ms", "gpu_ms", "gpu_busy", "units", "loop_describe_ms", "driver_allocations", "driver_frees", "gpu_frames_mb", "gpu_products_mb")


def lot(of):
    """A landing's films: the one of ALWAYS, two more with 3D and a flat one, by a hash of `of`, so that no four films become what everybody works for."""
    first = lambda names: sorted(names, key=lambda n: sha256(f"{of}:{n}".encode()).hexdigest())
    return (ALWAYS, *first(LIT)[:2], first(FLAT)[0])


def commit_of(tree):
    pin = tree/".pld-sync-commit"  # tools/on's; a checkout has its own commit
    return pin.read_text().strip() if pin.exists() else subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=tree, text=True).strip()


def running(programs):
    """The processes whose program lies in this directory."""
    found = []
    for process in Path("/proc").glob("[0-9]*"):
        try:
            if Path(os.readlink(process/"exe")).parent == programs:
                found.append(int(process.name))
        except OSError:  # it ended, or is another user's
            continue
    return found


@contextmanager
def busy():
    """How busy the card is meanwhile, in percent, and the most of its memory in use, filled in at the end."""
    found = {}
    ask = subprocess.Popen(["nvidia-smi", "--query-gpu=utilization.gpu,memory.used", "--format=csv,noheader,nounits", "--loop-ms=200"], stdout=subprocess.PIPE, text=True)
    try:
        yield found
    finally:
        ask.terminate()
        rows = [[float(v) for v in line.split(",")] for line in ask.communicate()[0].splitlines() if line.count(",") == 1]
        if rows:
            found.update(card=round(mean(r[0] for r in rows)), card_mb=round(max(r[1] for r in rows)))


class Tree:
    """A checkout with its programs and a daemon of its own, whose compiled pipelines outlive it in `pipelines`."""

    def __init__(self, root, scratch, pipelines):
        self.root, self.scratch, self.kept = root, scratch, pipelines/commit_of(root)[:12]
        self.bin = root/"build/release/bin"
        require((self.bin/"palladiond").exists(), f"{root}: no palladiond in build/release")
        self.env = dict(os.environ, PALLADION_RUNTIME_DIR=str(scratch/"run"), PALLADION_CACHE_DIR=str(scratch/"cache"), PALLADION_DAEMON=str(self.bin/"palladiond"),
                        PALLADION_DAEMON_IDLE_EXIT="600", PYTHONPATH=str(root/"python"))

    def __enter__(self):
        (self.scratch/"run").mkdir(parents=True, mode=0o700)
        if self.kept.exists():
            shutil.copytree(self.kept, self.scratch/"cache/pipelines")
        return self

    def __exit__(self, *_):
        subprocess.run([self.bin/"palladion", "daemon", "stop", "--wait", "60"], env=self.env, capture_output=True)
        for _ in range(100):  # its shader compilers see that it is gone a moment later, and tools/measure asks for them as soon as this ends
            if not running(self.bin):
                break
            time.sleep(.1)
        if (made := self.scratch/"cache/pipelines").exists():
            shutil.copytree(made, self.kept, dirs_exist_ok=True)

    def run(self, *command, **more):
        done = subprocess.run([self.root/"tools/env", *map(str, command)], env=self.env, capture_output=True, text=True, timeout=1800, **more)
        require(done.returncode == 0, f"{' '.join(map(str, command[:3]))}: {done.stderr[-1500:]}")
        return done.stdout

    def package(self, film):
        """The film's package, built by this tree's own Python."""
        at, own = self.scratch/film, self.root/"perf/c11"/film
        shutil.copytree(own if own.exists() else HERE/film, at)
        self.run("python3", "-B", "scene.py", "--build", "--rehearse", "--out", at/"out", cwd=at)
        return next(p for p in (at/"out/scene.film.json", at/"out/scene.pldn") if p.exists())

    def video(self, package):
        with busy() as row:
            start = time.monotonic()
            said = json.loads(self.run(self.bin/"palladion", "master", package, "--preset", "master-1080p", "--no-cache", "--json", "--out", self.scratch/"film.mp4"))["encode"]
            seconds = time.monotonic()-start
        return dict(row, seconds=round(seconds, 2), frames=said["frames"])

    def meter(self, package):
        """What a second of the film in its middle asks of the loop and of the driver, where the tree has the loop's meter: it shows why, not whether."""
        tool = self.bin/"pld-frame-stages"
        if not tool.exists() or package.suffix != ".pldn":
            return None
        try:
            said = json.loads(self.run(tool, "rate", package, 60, 60, 1920, 1080, "film").strip().splitlines()[-1])
        except (ValueError, subprocess.SubprocessError) as e:
            return dict(failed=str(e)[-300:])
        return {k: round(said[k], 3) for k in METER if k in said}


def read(root, films, pipelines, videos=2):
    """What each film takes by one tree: `first` by a daemon that has made another film, with whatever it has still to compile, and `later`."""
    rows = {}
    with tempfile.TemporaryDirectory(prefix="c11-landed-", dir="/tmp", ignore_cleanup_errors=True) as at, Tree(root, Path(at), pipelines) as tree:
        tree.video(tree.package(WARM))
        for film in films:
            try:
                package = tree.package(film)
                made = [tree.video(package) for _ in range(videos)]
                rows[film] = dict(first=made[0], later=made[1:], meter=tree.meter(package))
            except (ValueError, subprocess.SubprocessError, OSError) as e:
                rows[film] = dict(failed=str(e)[-1500:])
            print(root.name, film, json.dumps(rows[film]), flush=True)
    return rows


def later(row):
    return median(v["seconds"] for v in row["later"])


def slower(before, now, explained=()):
    """{film: what is wrong with it}: it takes more than MOST times as long as before, or isn't made any more, or neither makes it, and `explained` has no word on it."""
    wrong = {}
    for film, row in now.items():
        was = before[film]
        if film in explained or "failed" in was and "failed" not in row:
            continue
        if "failed" in was:
            wrong[film] = f"made by neither, so nothing was compared: {row['failed'][-300:]}"
        elif "failed" in row:
            wrong[film] = f"isn't made: {row['failed'][-300:]}"
        elif later(row) > MOST*later(was):
            wrong[film] = f"{later(row)/later(was):.1f} times as long: {later(was):.1f} s before, {later(row):.1f} s now"
    return wrong


def table(record):
    cell = lambda row, what: "not made" if "failed" in row else what(row)
    card = lambda row: f"{mean(v['card'] for v in row['later'] if 'card' in v):.0f}%" if any("card" in v for v in row["later"]) else "–"
    calls = lambda row: f"{(row['meter']['driver_allocations'] + row['meter']['driver_frees'])/60:.1f}" if "driver_frees" in (row.get("meter") or {}) else "–"
    out = ["| Film | Before, s | Now, s | Card busy, before and now | Driver's calls for memory a frame | |", "|---|---:|---:|---:|---:|---|"]
    for film, now in record["now"].items():
        was = record["before"][film]
        out.append(f"| {film} | {cell(was, lambda r: f'{later(r):.1f}')} | {cell(now, lambda r: f'{later(r):.1f}')} | {cell(was, card)}, {cell(now, card)} | {cell(was, calls)}, {cell(now, calls)} | {record['explained'].get(film, record['slower'].get(film, ''))} |")
    return "\n".join(out)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("before", type=Path)
    p.add_argument("now", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--films", nargs="+", help="these, and not the lot's")
    p.add_argument("--lot", metavar="TEXT", help="what the films are drawn by; BEFORE's commit if not given, so that all heads of one landing have the same")
    p.add_argument("--explained", action="append", default=[], metavar="FILM=WHY", help="a film that may take longer, and what the landing gives for it; one that isn't drawn is passed over")
    a = p.parse_args()
    explained = dict(e.split("=", 1) for e in a.explained)
    trees = {"before": a.before.resolve(), "now": a.now.resolve()}
    commits = {k: commit_of(t) for k, t in trees.items()}
    drawn = a.lot or commits["before"]
    films = tuple(a.films or lot(drawn))
    if beside := sorted(explained.keys() - set(films)):
        print(f"explained, but not among this landing's films: {', '.join(beside)}", flush=True)
    a.out.mkdir(parents=True, exist_ok=True)
    gpu = subprocess.run(["nvidia-smi", "--query-gpu=name,driver_version", "--format=csv,noheader"], capture_output=True, text=True).stdout.strip()
    record = dict(gpu=gpu, cpus=os.cpu_count(), commits=commits, lot=None if a.films else drawn, explained=explained)
    for name, tree in trees.items():
        record[name] = read(tree, films, a.out.resolve().parent/"pipelines")
    record["slower"] = slower(record["before"], record["now"], explained)
    (a.out/"landed.json").write_text(json.dumps(record, indent=1) + "\n")
    print(table(record), flush=True)
    return 1 if record["slower"] else 0


if __name__ == "__main__":
    sys.exit(main())
