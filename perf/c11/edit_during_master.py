"""How long an edit's picture takes while the same daemon makes a master, and what the master loses. See edit-during-master.md.

    tools/env tools/measure --quiet-gpu python3 -u -B -m perf.c11.edit_during_master NEW_DIRECTORY [--films ...] [--renderers ...]

An editor is `edit_preview`'s: it saves a fresh edit, runs `palladion preview scene.py --at T --no-sheet`, looks at the picture for
a while, and edits again. First with the daemon to itself, then while masters of one film are made one after another. The
clock of an edit starts before the file is written and ends when the command says the picture is there. A master that is
still at work when the editors stop shows with the time it had them beside it, a lower bound."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import random
import shutil
import statistics
import subprocess
import tempfile
import threading
import time

from . import edit_preview, film, renderer_quality, suite
from .evidence import require

RECORD = Path(__file__).with_name("edit-during-master.json")
PALLADION = suite.BIN/"palladion"
FILMS = ("projectile", "raindrop", "film")  # a short shot, the library's heaviest flat one, and film.py's eleven shots
EDITORS = (("vertex_form",), ("illustration",), ("classroom",), ("vertex_form", "classroom"))  # the last: two at once
LOOK = (1.5, 4.5)  # seconds an author looks at a picture before the next edit is saved, between these and never the same: a steady
#                    look beside masters of its own length meets each at one point (raindrop's took 3 s, as the look then did)


def packages(directory, names):
    for name in names:
        if name == "film":
            with film.Built(film.SHOTS, alone=False) as built:
                shutil.copyfile(built.film, directory/"film.pldn")
        else:
            renderer_quality.package(name, directory)
        yield name, directory/f"{name}.pldn"


class Editor:
    """One author at one scene. No edit's text comes twice."""
    def __init__(self, scene, root, env):
        self.scene, self.env, self.count, self.looks = scene, env, 0, random.Random(f"c11-look-v1/{scene}")
        root.mkdir(parents=True, exist_ok=True)
        self.script, self.text = edit_preview.stage(scene, root)

    def edit(self):
        _, at, old, new = edit_preview.SCENES[self.scene]
        self.count += 1
        command = [PALLADION, "preview", self.script, "--at", at, "--out", self.script.parent/"o", "--no-sheet"]
        start = time.monotonic()
        row = edit_preview.run(command, self.script, self.text.replace(old, new.format(self.count + 16)), self.env)
        return dict(scene=self.scene, start=start, **row)

    def work(self, enough):
        """Edits until `enough` of them, whatever it means by that."""
        rows = []
        while not enough(rows):
            time.sleep(self.looks.uniform(*LOOK))
            rows.append(self.edit())
        return rows


def master(package, preset, env, directory):
    start = time.monotonic()
    out = directory/"master.mp4"
    done = subprocess.run([PALLADION, "master", package, "--preset", preset, "--no-cache", "--json", "--out", out], env=env, capture_output=True, text=True)
    end = time.monotonic()
    require(done.returncode == 0, f"the master of {package.name} failed: {done.stderr[-2000:]}")
    drew = json.loads(done.stdout)["encode"]["renderer"]
    require(drew == ("present" if env["PALLADION_FRAME_PATH"] == "present" else "loop"), f"{package.name} was drawn by {drew}")
    return dict(start=start, end=end)


def beside(package, preset, env, directory, editors, most):
    """The editors at work while masters are made, until one of these masters had them from its start to its end
    and there are eight edits, or for `most` seconds."""
    masters, edits, over = [], [], threading.Event()

    def film_after_film():
        while not over.is_set():
            masters.append(master(package, preset, env, directory))

    begun = time.monotonic()
    def enough(rows):
        return time.monotonic() - begun > most or (len(rows) >= 8 and len(masters) >= 2)

    with ThreadPoolExecutor(1 + len(editors)) as pool:
        films = pool.submit(film_after_film)
        time.sleep(1)
        try:
            for rows in pool.map(lambda e: e.work(enough), editors):
                edits += rows
        finally:
            over.set()
        films.result()
    last = max(e["start"] + e["picture"] for e in edits)
    for m in masters:
        m["edits"] = sum(m["start"] < e["start"] and e["start"] + e["picture"] < m["end"] for e in edits)
        m["whole"] = m["end"] <= last + LOOK[0]  # edited from its start to its end
    return masters, edits


def measure(directory, films, renderers, preset, most, tree, editors):
    directory.mkdir()
    record = dict(film.host(), tree=tree, preset=preset, look_s=LOOK, complete=False, cells=[])
    env = dict(os.environ, PALLADION_DAEMON_IDLE_EXIT="600")
    env.setdefault("PALLADION_DAEMON", str(suite.BIN/"palladiond"))  # another build's, to compare two
    made = dict(packages(directory, films))
    for renderer in renderers:
        for name, package in made.items():
            with tempfile.TemporaryDirectory(prefix="c11-during-", dir="/tmp") as root:
                env.update(PALLADION_RUNTIME_DIR=root, PALLADION_CACHE_DIR=f"{root}/cache", PALLADION_FRAME_PATH="present" if renderer == "present" else "")
                try:
                    master(package, preset, env, directory)
                    authors = {s: Editor(s, Path(root)/"projects", env) for s in dict.fromkeys(s for g in editors for s in g)}
                    for group in editors:
                        who = [authors[s] for s in group]
                        with ThreadPoolExecutor(len(who)) as pool:  # the first two start the spare and its keeper
                            idle = [r for rows in pool.map(lambda e: e.work(lambda g: len(g) == 7)[2:], who) for r in rows]
                        # The first after an author's pictures is slower, and is kept apart. Anew for each cell: so are a daemon's first minutes.
                        cold, *alone = [master(package, preset, env, directory) for _ in range(3)]
                        masters, during = beside(package, preset, env, directory, who, most)
                        record["cells"].append(dict(renderer=renderer, film=name, editors=group, cold=cold, alone=alone, idle=idle, during=during, masters=masters))
                        (directory/"record.json").write_text(json.dumps(record, indent=1) + "\n")
                        print(line(pack(now=record)["now"]["cells"][-1]), flush=True)
                finally:
                    subprocess.run([PALLADION, "daemon", "stop", "--wait", "30"], env=env, capture_output=True)
                    for _ in range(200):  # the spare's keeper sees its daemon go, and goes
                        if not list(Path(root).glob("spare-*.sock")):
                            break
                        time.sleep(.02)
    record["complete"] = True
    (directory/"record.json").write_text(json.dumps(record, indent=1) + "\n")


def pack(**records):
    """{which daemon: measure()'s record}, with what the tables need of it."""
    seconds = lambda rows: [round(r["end"] - r["start"], 3) for r in rows]
    def masters(c):
        last = max(e["start"] + e["picture"] for e in c["during"])  # from then on a master has the daemon to itself
        return [dict(seconds=s, edits=m["edits"], whole=m["whole"], beside=round(min(m["end"], last) - m["start"], 3))
                for s, m in zip(seconds(c["masters"]), c["masters"])]
    return {which: dict({k: r[k] for k in ("tree", "commit", "gpu", "cpus", "preset", "look_s")}, cells=[
        dict(renderer=c["renderer"], film=c["film"], editors=c["editors"], alone=seconds(c["alone"]), masters=masters(c),
             **{state: [round(e["picture"], 3) for e in c[state]] for state in ("idle", "during")})
        for c in r["cells"]]) for which, r in records.items()}


def summary(cell):
    """Seconds. `master`: with nobody beside it, among them those that ended between two edits. `lost`: what a master took over
    that for each edit made in it, on average, and `most` in the master where it was most. `beside`: of the masters that were
    edited beside from start to end; `starved` says that none was, and it is how long the longest was."""
    whole = [m for m in cell["masters"] if m["whole"] and m["edits"]]
    alone = statistics.median(cell["alone"] + [m["seconds"] for m in cell["masters"] if m["whole"] and not m["edits"]])
    beside = [m["seconds"] for m in whole]
    edited = [m["beside"] for m in cell["masters"] if m["edits"]]
    return dict(idle=statistics.median(cell["idle"]), during=statistics.median(cell["during"]), worst=max(cell["during"]),
                edits=len(cell["during"]), master=alone, beside=statistics.median(beside) if whole else max(edited, default=None), starved=not whole and bool(edited),
                lost=(sum(beside) - alone*len(whole))/sum(m["edits"] for m in whole) if whole else None,
                most=max((m["seconds"] - alone)/m["edits"] for m in whole) if whole else None)


def line(cell):
    s = summary(cell)
    return (f"{cell['renderer']} | {cell['film']} | {' and '.join(cell['editors'])} | "
            + " | ".join("—" if s[k] is None else f"{s[k]:.2f}" for k in ("idle", "during", "worst", "master", "beside", "lost", "most")) + f" | {s['edits']}")


def table(record):
    """Seconds: the picture with the daemon to itself, then while a master is made, before and now; and the master alone and
    beside the edits, before and now."""
    now, before = ({(c["renderer"], c["film"], tuple(c["editors"])): summary(c) for c in record[which]["cells"]} for which in ("now", "before"))
    form = lambda v: "–" if v is None else f"{v:.0f}" if v >= 20 else f"{v:.1f}" if v >= 2 else f"{v:.2f}"
    took = lambda s: f"{form(s['master'])} → {'>'*s['starved']}{form(s['beside'])}"
    for key, n in now.items():
        b = before[key]
        yield (f"| {key[1]} | {' and '.join(f'`{e}`' for e in key[2])} | {form(n['idle'])} | {form(b['during'])} ({form(b['worst'])}) | "
               f"{form(n['during'])} ({form(n['worst'])}) | {took(b)} | {took(n)} | {form(n['lost'])} ({form(n['most'])}) |")


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("directory", type=Path, nargs="?", help="where the measurement goes; without it, the tables from the record")
    parser.add_argument("--pack", nargs="+", type=Path, metavar="DIRECTORY", help="write the record anew: the measurement before, then those of now, a film each or all in one")
    parser.add_argument("--films", nargs="+", choices=FILMS, default=FILMS)
    parser.add_argument("--renderers", nargs="+", choices=("loop", "present"), default=("loop",))
    parser.add_argument("--preset", default="master-1080p")
    parser.add_argument("--tree", help="the commit PALLADION_DAEMON was built from, if it names another checkout's; default: this one")
    parser.add_argument("--editors", nargs="+", type=lambda s: tuple(s.split("+")), default=EDITORS, help="as vertex_form, or vertex_form+classroom for two at once")
    parser.add_argument("--most", type=float, default=150, help="seconds at most of editing beside one film")
    options = parser.parse_args()
    if options.directory:
        require(options.tree or "PALLADION_DAEMON" not in os.environ, "PALLADION_DAEMON names a daemon: say its --tree")
        return measure(options.directory, options.films, options.renderers, options.preset, options.most, options.tree or film.host()["commit"], options.editors)
    if options.pack:
        before, now, *more = (json.loads((d/"record.json").read_text()) for d in options.pack)
        host = lambda r: {k: v for k, v in r.items() if k != "cells"}
        require(all(host(r) == host(now) for r in more), "not one tree's measurements")
        now["cells"] += [c for r in more for c in r["cells"]]
        RECORD.write_text(json.dumps(pack(before=before, now=now), indent=None, separators=(",", ":")) + "\n")
    print("\n".join(table(json.loads(RECORD.read_text()))))


if __name__ == "__main__":
    main()
