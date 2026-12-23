"""Shots nobody here has seen: the topics of the next set, and a set's reading. See unseen.md.

    python3 -B -m perf.c11.unseen draw TREE [--used TOPIC ...]
    tools/env tools/measure --quiet-gpu python3 -u -B -m perf.c11.unseen read SET NEW_DIRECTORY
    python3 -B -m perf.c11.unseen score READING.json

A set is unseen/SET/set.json, {"tree": ..., "shots": {NAME: {"family": ..., "topic": ...}}}, and for each name a directory with
scene.py as its writer left it and changed.py, the same after the change they were asked for."""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time

from . import suite
from .evidence import require
from .panel import masters

SETS = Path(__file__).with_name("unseen")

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
    start = time.monotonic()
    done = subprocess.run([suite.BIN/"palladion", "master", package, "--preset", film.PRESETS[size], "--no-cache", "--json", "--out", out, *flags],
                          env=env, capture_output=True, text=True, timeout=1800)
    wall = time.monotonic() - start
    require(done.returncode == 0, f"no video: {done.stderr[-1500:]}")
    said = json.loads(done.stdout)["encode"]
    return dict(seconds=round(wall, 3), fps=said["rate"][0]/said["rate"][1], **{k: said[k] for k in ("frames", "rendered", "renderer", "loop_refused")})


def shot(source, directory, env, size):
    """One shot's reading. What fails is its result, beside whatever came before it."""
    from . import film
    row, script = {}, directory/"scene.py"
    shutil.copytree(source, directory)
    whole = lambda r: {k: r[k] for k in ("wall_s", "plan_s", "draw_s", "join_s", "rendered", "kept")}
    try:
        row["nothing"] = whole(film.finish(script, directory/"out", env, size))
        package, = [p for p in (directory/"out/scene.film.json", directory/"out/scene.pldn") if p.exists()][:1]
        # That command made this very video in this daemon, so each of these is a later one.
        row["masters"] = [video(package, directory/"master.mp4", env, size) for _ in range(2)]
        row["eight_bits"] = video(package, directory/"master.mp4", env, size, "--bits", "8")
        shutil.copyfile(source/"changed.py", script)
        row["changed"] = whole(film.finish(script, directory/"out", env, size))
    except (ValueError, subprocess.SubprocessError, OSError) as e:
        row["failed"] = str(e)[-2000:]
    return row


def read(which, directory, sizes):
    from . import executor, film
    chosen = json.loads((SETS/which/"set.json").read_text())
    directory.mkdir()
    record = dict(film.host(), set=which, shots=chosen["shots"], complete=False, sizes={})
    for size in sizes:
        rows = record["sizes"][size] = {}
        with tempfile.TemporaryDirectory(prefix="c11-unseen-", dir="/tmp") as root:
            env = dict(os.environ, PALLADION_RUNTIME_DIR=root, PALLADION_CACHE_DIR=f"{root}/cache", PALLADION_DAEMON=str(suite.BIN/"palladiond"), PALLADION_DAEMON_IDLE_EXIT="600")
            try:
                (directory/size/"warm").mkdir(parents=True)
                film.finish(film.stage(directory/size/"warm", ("area_scale_native",))[0], directory/size/"warm-out", env, size, "--no-cache")
                for name in chosen["shots"]:
                    rows[name] = shot(SETS/which/name, directory/size/name, env, size)
                    (directory/"reading.json").write_text(json.dumps(record, indent=1) + "\n")
                    print(size, name, json.dumps(rows[name]), flush=True)
            finally:
                executor.stop_private(suite.BIN/"palladion", env)
    record["complete"] = True
    (directory/"reading.json").write_text(json.dumps(record, indent=1) + "\n")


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
    p = sub.add_parser("score", help="a reading's figures by family")
    p.add_argument("reading", type=Path)
    args = parser.parse_args()
    if args.command == "draw":
        for family, topics in draw(args.tree, args.used).items():
            print(family, *topics, sep="\n  ")
    elif args.command == "read":
        read(args.set, args.directory.resolve(), args.sizes)
    else:
        record = json.loads(args.reading.read_text())
        print(json.dumps({size: score(record, size) for size in record["sizes"]}, indent=1))
