"""Measurement only. How long a second still takes: of the same scene, and of the scene before, after a rest.
books-still.py OUT REST SCENE_A SCENE_B: A A B A B A, each after REST seconds, wall time of `palladion render`."""
import os, sys, tempfile, time
from pathlib import Path
sys.path.insert(0, "tests/landing")
import first
from first import Bounded, Daemon, ROOT, SCENES, still
out, rest, names = Path(sys.argv[1]).resolve(), float(sys.argv[2]), sys.argv[3:5]
out.mkdir(parents=True, exist_ok=True)
work, runtime = Path(tempfile.mkdtemp(prefix="pld-first-")), Path(tempfile.mkdtemp(prefix="pld-fp-", dir="/tmp"))
maker, tree = (Bounded("first", ROOT, "", work, runtime / d) for d in ("p", "d"))
try:
    maker.scripts()
    made = {n: maker.package(n, {"script": SCENES[n][0], "args": SCENES[n][1]})[0] for n in names}
    daemon, (a, b) = Daemon(tree), names
    for n in (a, b, a, a, b, a, b, a, a, b, a):
        time.sleep(rest)
        t = time.monotonic()
        still(daemon, made[n], n, SCENES[n][2], SCENES[n][3], out)
        print(f"{n} {time.monotonic() - t:.3f}", flush=True)
finally:
    for side in (maker, tree):
        side.limit = 30
        side.stop()
