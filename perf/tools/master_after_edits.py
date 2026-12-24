"""What a master loses beside an author, right after one, and after pictures drawn with no video running.

    tools/env tools/measure --quiet-gpu python3 -u -B -m perf.tools.master_after_edits NEW_DIRECTORY [--film raindrop] [--rounds 7]

One daemon, C11's authors and films (perf/c11/edit_during_master.py). Masters alone are timed before the first edit, once in
every round and again at the end, each after an untimed one, so that nothing an edit left is in them. A round:
  idle     the first master after pictures that were drawn while no video was made
  beside   a master with every author editing from before its start until its end
  after    the next one, with nothing beside it
  alone    one after an untimed one
The authors look at each picture for a time of their own between 1 and 5 seconds, so an edit meets a master anywhere.
Seconds are the command's, from its start to its end."""
import argparse
import json
import os
from pathlib import Path
import random
import statistics
import subprocess
import tempfile
import threading
import time

from perf.c11 import edit_during_master as c11, film


def summary(rows):
    """Per arm its median, its range, and what it takes more than a master alone in the same round's daemon."""
    base = statistics.median(r["seconds"] for r in rows if r["arm"].startswith("alone"))
    for arm in ("alone, before", "alone", "alone, at the end", "idle", "beside", "after"):
        s = [r["seconds"] for r in rows if r["arm"] == arm]
        if s:
            yield f"{arm:18} {statistics.median(s):6.2f} s ({min(s):.2f} to {max(s):.2f}, {len(s)} of them)  {100 * (statistics.median(s) / base - 1):+4.0f}%"
    pictures = [r["pictures"] for r in rows if r["arm"] == "beside"]
    if pictures:
        yield f"pictures drawn beside a master: {min(pictures)} to {max(pictures)}"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--film", choices=c11.FILMS, default="raindrop")
    parser.add_argument("--authors", nargs="+", default=["vertex_form", "classroom"], help="the scenes edited, one author each")
    parser.add_argument("--preset", default="master-1080p")
    parser.add_argument("--rounds", type=int, default=7)
    o = parser.parse_args()
    o.directory.mkdir()
    package = dict(c11.packages(o.directory, [o.film]))[o.film]
    rows = []
    with tempfile.TemporaryDirectory(prefix="master-after-", dir="/tmp") as root:
        env = dict(os.environ, PALLADION_DAEMON_IDLE_EXIT="600", PALLADION_RUNTIME_DIR=root, PALLADION_CACHE_DIR=f"{root}/cache", PALLADION_FRAME_PATH="")
        env.setdefault("PALLADION_DAEMON", str(c11.suite.BIN/"palladiond"))

        def master(arm=None, **more):
            load = os.getloadavg()[0]
            m = c11.master(package, o.preset, env, o.directory)
            if arm:
                rows.append(dict(arm=arm, seconds=m["end"] - m["start"], load=load, **more))
                (o.directory/"record.json").write_text(json.dumps(dict(film.host(), film=o.film, preset=o.preset, authors=o.authors, rows=rows), indent=1) + "\n")
            return m

        try:
            for _ in range(2):  # pipelines, the encoder's sessions, the meshes
                master()
            for _ in range(3):
                master("alone, before")
            authors = [c11.Editor(s, Path(root)/"projects", env) for s in o.authors]
            looks = [random.Random(k) for k in range(len(authors))]
            for _ in range(o.rounds):
                time.sleep(6)  # on a Mac a picture asked for within 5 s of a video is the loop's; on Linux each is
                for a in authors:
                    a.edit(), a.edit()
                master("idle")

                master()
                over, drawn = threading.Event(), []

                def work(author, look):
                    while not over.is_set():
                        drawn.append(author.edit())
                        over.wait(look.uniform(1, 5))
                threads = [threading.Thread(target=work, args=x) for x in zip(authors, looks)]
                for t in threads:
                    t.start()
                m = master("beside")
                over.set()
                for t in threads:
                    t.join()
                rows[-1]["pictures"] = sum(m["start"] < e["start"] + e["picture"] < m["end"] for e in drawn)
                master("after")

                master()
                master("alone")
            master()
            for _ in range(3):
                master("alone, at the end")
        finally:
            subprocess.run([c11.PALLADION, "daemon", "stop", "--wait", "30"], env=env, capture_output=True)
            for log in Path(root).glob("*.log"):
                (o.directory/log.name).write_bytes(log.read_bytes())
    print("\n".join(summary(rows)))


if __name__ == "__main__":
    main()
