"""Stage C's ratchet read before any code: every recorded case the list differential reads
(`listdiff.cases()`), on the default arm and on the model's arm (`arms.MODEL`), on the route this
checkout takes (solved where it has a pld-ir; `--windows` hides it). Counts the moves: a case
matching on the default and not on the model is what AD17's proof forbids. Also, per route and per
clock, which of the silent-remover census's 64 corpus cases the model decides.
Run from a checkout's root: python3 ratchet_arms.py <shapes.json> <out.json> [--windows]"""
import collections, json, sys
from palladion.timeline import solve
from palladion.timeline.tests import listdiff as LD, arms, base_outcomes as B
import palladion.timeline.presence as PR

if "--windows" in sys.argv:
    solve.tool = lambda: None
def kind(v):
    if v is None: return "match"
    for k in ("refused", "unsolved", "rejected"):
        if k in v: return k
    return "differs"
res = {"cases": {}, "decided": {}}
for n, case in LD.cases().items():
    d, m = LD.reading(case), LD.reading(case, arm=arms.MODEL)
    res["cases"][n] = [kind(d), kind(m), d, m]
SEEN = {}
real = PR.PresenceMixin.presence
def spy(self):
    real(self)
    mv = self.model_verdicts
    SEEN["stop"] = None if mv is not None and mv.stop is None else ("tree-only" if mv is None else str(mv.stop)[:100])
PR.PresenceMixin.presence = spy
shapes = json.load(open(sys.argv[1]))
src = B.sources()
for clock in ("exact", "manim"):
    for n in shapes["corpus"]:
        ns = {}
        SEEN.clear()
        try:
            exec(compile(src[n]["source"], f"<{n}>", "exec"), ns)
            if clock == "manim":
                ns["s"].frame_clock = "manim"
            ns["s"].to_wire()
        except Exception as e:
            SEEN.setdefault("refused", type(e).__name__)
        res["decided"][f"{n}:{clock}"] = SEEN.get("stop", "no presence"), SEEN.get("refused")
json.dump(res, open(sys.argv[2], "w"), indent=1, default=str)
print(collections.Counter((a, b) for a, b, *_ in res["cases"].values()))
for clock in ("exact", "manim"):
    print(clock, collections.Counter("decided" if v[0] is None else "stop" for k, v in res["decided"].items() if k.endswith(clock)))
