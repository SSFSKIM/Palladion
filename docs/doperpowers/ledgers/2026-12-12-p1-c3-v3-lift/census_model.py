"""Lift census (V3, before any code): for each case the silent-remover census flagged (64 corpus,
the natives it flagged) and each case the older "never on screen" refusal stops, does the
scene-list model decide the scene (stage C's reach), and where it is a recorded case, does the
model's arm match the pinned Manim's record at every play boundary (listdiff), against the
default arm. Run from a checkout's root: python3 census_model.py <shapes.json> <out.json>"""
import collections, json, sys
import palladion.timeline.presence as PR
from palladion.timeline.tests import listdiff as LD, arms, base_outcomes as B
from palladion.timeline.tests.listcensus import natives as N

SEEN = {}
real = PR.PresenceMixin.presence
def spy(self):
    real(self)
    mv = self.model_verdicts
    SEEN["stop"] = "tree-only" if mv is None else (None if mv.stop is None else str(mv.stop)[:160])
PR.PresenceMixin.presence = spy

def compile_(make):
    SEEN.clear()
    try:
        make().to_wire(); out = "built"
    except Exception as e:
        out = f"refused:{type(e).__name__}:{str(e)[:120]}"
    return SEEN.get("stop", "no presence"), out

shapes = json.load(open(sys.argv[1]))
cases = LD.cases()
src = B.sources()
res = {"corpus": {}, "natives": {}, "never": {}}
for n, (shape, _) in shapes["corpus"].items():
    def mk(n=n):
        ns = {}; exec(compile(src[n]["source"], f"<{n}>", "exec"), ns); return ns["s"]
    stop, out = compile_(mk)
    row = {"shape": shape, "stop": stop, "default": out}
    if n in cases:
        row["ld_default"] = LD.reading(cases[n])
        row["ld_model"] = LD.reading(cases[n], arm=arms.MODEL)
    res["corpus"][n] = row
for key, (shape, _) in shapes["natives"].items():
    if not shape:
        continue
    name, kind = key.split(":")
    stop, out = compile_(lambda: N.native_scene(name, kind))
    res["natives"][key] = {"shape": shape, "stop": stop, "default": out}
# the older refusal: every source whose default compile raises "which is never on screen"
for n in src:
    def mk(n=n):
        ns = {}; exec(compile(src[n]["source"], f"<{n}>", "exec"), ns); return ns["s"]
    stop, out = compile_(mk)
    if "which is never on screen" in out:
        row = {"stop": stop, "default": out}
        if n in cases:
            row["ld_model"] = LD.reading(cases[n], arm=arms.MODEL)
        res["never"][n] = row
json.dump(res, open(sys.argv[2], "w"), indent=1, default=str)
for k in res:
    print(k, len(res[k]), collections.Counter("decided" if r["stop"] is None else "stop" for r in res[k].values()))
