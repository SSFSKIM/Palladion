"""Under `Scene(frame_clock="manim")`: every recorded case the ratchet reads, on the tree's arm
and on the default (the model's), each wire built by the engine. Counts the moves; a case
matching on the tree and not on the default is AD17's forbidden move.
Run from a checkout's root under tools/env: python3 option_ratchet.py OUT.json [WIDTH]"""
import collections, json, os, subprocess, sys, tempfile
from multiprocessing import Pool
from pathlib import Path

EXE = os.environ["PALLADION_PLD_IR"]


def kind(v):
    if v is None:
        return "match"
    for k in ("refused", "unsolved", "rejected"):
        if k in v:
            return k
    return "differs"


def job(name):
    from palladion.timeline.listpresence import TREE
    from palladion.timeline.tests import listdiff as LD

    real = LD.scene_of

    def scene_of(case):
        s = real(case)
        s.frame_clock = "manim"
        return s

    LD.scene_of = scene_of
    tmp = Path(tempfile.mkdtemp(prefix="v3opt"))

    def build(wire):
        (tmp / "s.wire").write_bytes(wire)
        return subprocess.run([EXE, "build", str(tmp / "s.wire"), "-o", str(tmp / "s.pldn")],
                              capture_output=True).returncode == 0

    try:
        case = LD.cases()[name]
        t, m = LD.reading(case, build, TREE), LD.reading(case, build)
        return name, [kind(t), kind(m), t, m]
    finally:
        subprocess.run(["rm", "-rf", str(tmp)])


if __name__ == "__main__":
    from palladion.timeline.tests import listdiff as LD

    width = int(sys.argv[2]) if len(sys.argv) > 2 else 4
    with Pool(width) as p:
        res = dict(p.imap_unordered(job, sorted(LD.cases()), chunksize=4))
    json.dump(res, open(sys.argv[1], "w"), indent=1, default=str)
    print(collections.Counter((a, b) for a, b, *_ in res.values()))
