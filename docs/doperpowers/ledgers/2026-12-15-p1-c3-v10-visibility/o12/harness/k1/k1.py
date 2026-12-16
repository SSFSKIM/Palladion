"""k1.py MODE CLOCK ...: P2's admit.py, or O12's detail.py / rawpair.py, with the SDK's frame clock set (K1 for C3 V10).

  k1.py admit  CLOCK JOBS.jsonl OUT.jsonl [CASES.jsonl ...]   admit.main over the jobs; extra case files are named
  k1.py detail CLOCK CASE RELEASE.json [CASES.jsonl]           detail.py
  k1.py rawpair CLOCK CASE RELEASE.json CASES.jsonl NAME       rawpair.py
  k1.py census CLOCK POP SHARD NSHARDS OUT.jsonl                 census.py

CLOCK is exact, manim or auto. An oracle case gets it through `adapter.set_clock` (auto: manim unless the case pins an
item); a scene built with no `frame_clock` (the grid's `release_grid.build_scene`) gets it as `Scene`'s default (auto
reads as manim there: a grid case pins nothing). Each admit record carries the clock its scene was built on."""
import json
import runpy
import sys
from pathlib import Path

H = Path(__file__).resolve().parent / "harness"
sys.path.insert(0, str(H))
mode, clock, *rest = sys.argv[1:]
sys.argv = sys.argv[:1]
import admit  # noqa: E402
import populations  # noqa: E402

o = populations._oracle()
o["adapter"].set_clock(clock)
from palladion.timeline import scene as TS  # noqa: E402

LAST: dict = {}
_init = TS.Scene.__init__


def _scene_init(self, *a, **k):
    if "frame_clock" not in k:
        k["frame_clock"] = "manim" if clock == "auto" else clock
    _init(self, *a, **k)
    LAST["clock"] = self.frame_clock


TS.Scene.__init__ = _scene_init

if mode == "admit":
    jobs, out, *extra = rest
    for f in extra:
        for line in Path(f).read_text().splitlines():
            if line.strip():
                c = json.loads(line)
                o["named"][c["id"]] = c
    _one = admit.one

    def one(job):
        LAST.clear()
        rec = _one(job)
        rec["clock"] = LAST.get("clock")
        return rec
    admit.one = one
    admit.main(jobs, out)
elif mode == "census":  # census.py POP SHARD NSHARDS OUT (each case's clock: auto resolves by grammar.has_pin)
    sys.argv = [str(H / "census.py"), *rest]
    runpy.run_path(str(H / "census.py"), run_name="__main__")
elif mode in ("detail", "rawpair"):
    sys.argv = [str(H / f"{mode}.py"), *rest]
    try:
        runpy.run_path(str(H / f"{mode}.py"), run_name="__main__")
    except SystemExit:
        pass
    print("clock", LAST.get("clock"))
else:
    raise SystemExit(f"mode {mode!r}")
